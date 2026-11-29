#include "podcast.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha1.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "config.h"
#include "radio.h"
#include "screen_app.h"
#include "secrets.h"
#include "text_match.h"

#ifndef PODCAST_INDEX_KEY
#define PODCAST_INDEX_KEY ""
#endif
#ifndef PODCAST_INDEX_SECRET
#define PODCAST_INDEX_SECRET ""
#endif

namespace {

struct Candidate {
    char url[512];
    char title[256];
    char show[96];
    char date[32];       // ISO-8601 UTC; lexicographic order == chronological
    uint32_t durationMs;
};

Candidate sCandidates[PODCAST_MAX_RESULTS];
size_t sCount = 0;
size_t sIndex = 0;
bool sHasSelection = false;

void copyField(char* dst, size_t cap, const char* src) {
    if (cap == 0) {
        return;
    }
    if (src == nullptr || src[0] == '\0') {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

String urlEncode(const String& value) {
    static const char* hex = "0123456789ABCDEF";
    String out;
    out.reserve(value.length() * 3);
    for (size_t i = 0; i < value.length(); ++i) {
        const unsigned char c = (unsigned char)value[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

void epochToIso(int64_t epoch, char* out, size_t cap) {
    const time_t t = (time_t)epoch;
    struct tm utc = {};
    if (gmtime_r(&t, &utc) != nullptr &&
        strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &utc) > 0) {
        return;
    }
    copyField(out, cap, "");
}

// Copies every field immediately, so callers may pass pointers owned by a
// JsonDocument for the duration of this call only.
bool addCandidate(const char* url, const char* title, const char* show,
                  const char* date, uint32_t durationMs) {
    if (sCount >= PODCAST_MAX_RESULTS || url == nullptr || url[0] == '\0' ||
        strlen(url) >= sizeof(sCandidates[0].url) || durationMs == 0 ||
        durationMs > PODCAST_MAX_DURATION_MS) {
        return false;
    }
    for (size_t i = 0; i < sCount; ++i) {
        if (strcmp(sCandidates[i].url, url) == 0) {
            return false;
        }
    }

    Candidate& c = sCandidates[sCount++];
    copyField(c.url, sizeof(c.url), url);
    copyField(c.title, sizeof(c.title), title);
    copyField(c.show, sizeof(c.show), show);
    copyField(c.date, sizeof(c.date), date);
    c.durationMs = durationMs;
    return true;
}

bool searchItunes(const String& query) {
    WiFiClientSecure client;
    client.setInsecure();

    const String path =
        "/search?media=podcast&entity=podcastEpisode&country=VN&limit=" +
        String((unsigned)PODCAST_MAX_RESULTS) + "&term=" + urlEncode(query);

    HTTPClient http;
    http.setTimeout(15000);
    if (!http.begin(client, "itunes.apple.com", 443, path, true)) {
        return false;
    }
    http.setUserAgent("ESP32-Gemini-Assistant/1.0");

    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    JsonDocument filter;
    JsonObject result = filter["results"][0].to<JsonObject>();
    result["collectionName"] = true;
    result["trackName"] = true;
    result["episodeUrl"] = true;
    result["trackTimeMillis"] = true;
    result["releaseDate"] = true;

    // Stream-parse the response: iTunes can return a large body and an
    // internal-RAM String could fragment or exhaust the heap.
    JsonDocument doc;
    const DeserializationError err = deserializeJson(
        doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    if (err) {
        return false;
    }

    sCount = 0;
    for (JsonObject item : doc["results"].as<JsonArray>()) {
        const char* url = item["episodeUrl"] | "";
        const char* title = item["trackName"] | "";
        const char* show = item["collectionName"] | "";
        const char* date = item["releaseDate"] | "";
        const uint32_t durationMs = item["trackTimeMillis"] | 0UL;
        addCandidate(url, title, show, date, durationMs);
    }
    return sCount > 0;
}

bool podcastIndexGet(const String& path, const char* key, const char* secret,
                     JsonDocument& doc, const JsonDocument& filter) {
    const time_t now = time(nullptr);
    if (now < (time_t)NTP_VALID_EPOCH) {
        return false;
    }

    const String date = String((unsigned long)now);
    const String toHash = String(key) + String(secret) + date;
    uint8_t digest[20];
    mbedtls_sha1((const unsigned char*)toHash.c_str(), toHash.length(), digest);
    char auth[41];
    for (size_t i = 0; i < sizeof(digest); ++i) {
        snprintf(auth + i * 2, 3, "%02x", digest[i]);
    }

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setTimeout(15000);
    if (!http.begin(client, "api.podcastindex.org", 443, path, true)) {
        return false;
    }
    http.setUserAgent("ESP32-Gemini-Assistant/1.0");
    http.addHeader("X-Auth-Key", key);
    http.addHeader("X-Auth-Date", date);
    http.addHeader("Authorization", auth);

    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }
    const DeserializationError err = deserializeJson(
        doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    return !err;
}

bool searchPodcastIndex(const String& query) {
    const char* key = PODCAST_INDEX_KEY;
    const char* secret = PODCAST_INDEX_SECRET;
    if (key == nullptr || secret == nullptr || key[0] == '\0' ||
        secret[0] == '\0') {
        return false;
    }

    JsonDocument feedFilter;
    JsonObject feedSchema = feedFilter["feeds"][0].to<JsonObject>();
    feedSchema["id"] = true;
    feedSchema["title"] = true;
    feedSchema["language"] = true;

    JsonDocument feedsDoc;
    const String feedPath =
        "/api/1.0/search/byterm?q=" + urlEncode(query) + "&max=5&clean";
    if (!podcastIndexGet(feedPath, key, secret, feedsDoc, feedFilter)) {
        return false;
    }

    sCount = 0;
    int checkedFeeds = 0;
    for (JsonObject feed : feedsDoc["feeds"].as<JsonArray>()) {
        if (checkedFeeds >= 3 || sCount > 0) {
            break;
        }
        const char* language = feed["language"] | "";
        if (strncmp(language, "vi", 2) != 0) {
            continue;
        }
        const long feedId = feed["id"] | 0L;
        if (feedId <= 0) {
            continue;
        }
        ++checkedFeeds;

        JsonDocument episodeFilter;
        JsonObject episodeSchema = episodeFilter["items"][0].to<JsonObject>();
        episodeSchema["title"] = true;
        episodeSchema["enclosureUrl"] = true;
        episodeSchema["enclosureType"] = true;
        episodeSchema["duration"] = true;
        episodeSchema["datePublished"] = true;

        JsonDocument episodesDoc;
        const String episodePath =
            "/api/1.0/episodes/byfeedid?id=" + String(feedId) + "&max=20";
        if (!podcastIndexGet(episodePath, key, secret, episodesDoc,
                             episodeFilter)) {
            continue;
        }

        const char* show = feed["title"] | "";
        for (JsonObject episode : episodesDoc["items"].as<JsonArray>()) {
            const char* url = episode["enclosureUrl"] | "";
            const char* title = episode["title"] | "";
            const uint32_t seconds = episode["duration"] | 0UL;
            const int64_t published = episode["datePublished"] | 0LL;
            if (seconds == 0 || published <= 0) {
                continue;
            }
            char date[32];
            epochToIso(published, date, sizeof(date));
            addCandidate(url, title, show, date,
                         (uint32_t)seconds * 1000UL);
        }
    }
    return sCount > 0;
}

bool playIndex(size_t index, char* result, size_t resultLen) {
    if (index >= sCount) {
        snprintf(result, resultLen, "Không có tập podcast phù hợp.");
        return false;
    }
    const Candidate& c = sCandidates[index];
    if (!radioPlayUrl(c.url, "Podcast", PODCAST_PREAMP, true)) {
        snprintf(result, resultLen, "Không mở được podcast.");
        return false;
    }
    sIndex = index;
    sHasSelection = true;
    snprintf(result, resultLen, "Đang mở podcast: %s - %s", c.show, c.title);
    return true;
}

bool isStopWord(const char* word, size_t len) {
    static const char* const kStopWords[] = {
        "mo",   "moi",  "nghe", "podcast", "ve",   "cai",  "chiec",
        "tap",  "so",   "thu",  "cho",     "toi",  "minh", "ban",
        "giup", "lay",  "bat",  "mot",     "cua",  "va",   "la",
    };
    for (const char* stop : kStopWords) {
        if (strlen(stop) == len && strncmp(stop, word, len) == 0) {
            return true;
        }
    }
    return false;
}

bool containsToken(const char* hay, const char* token, size_t len) {
    for (const char* p = strstr(hay, token); p != nullptr;
         p = strstr(p + 1, token)) {
        const bool leftOk = p == hay || p[-1] == ' ';
        const bool rightOk = p[len] == '\0' || p[len] == ' ';
        if (leftOk && rightOk) {
            return true;
        }
    }
    return false;
}

int nameScore(const char* query, const char* hay) {
    if (query == nullptr || query[0] == '\0' || hay == nullptr ||
        hay[0] == '\0') {
        return 0;
    }

    const size_t queryLen = strlen(query);
    const size_t hayLen = strlen(hay);
    if (strcmp(query, hay) == 0) {
        return 400;
    }
    if (strstr(hay, query) != nullptr) {
        return 200 + (int)queryLen;
    }
    // The user may include a command prefix ("mở cà phê công nghệ") that the
    // model did not strip.
    if (hayLen >= 4 && strstr(query, hay) != nullptr) {
        return 180 + (int)hayLen;
    }

    int total = 0;
    int matched = 0;
    for (const char* p = query; *p != '\0';) {
        while (*p == ' ') {
            ++p;
        }
        const char* start = p;
        while (*p != '\0' && *p != ' ') {
            ++p;
        }
        const size_t len = (size_t)(p - start);
        if (len == 0 || isStopWord(start, len)) {
            continue;
        }
        ++total;
        if (containsToken(hay, start, len)) {
            ++matched;
        }
    }
    if (total == 0 || matched == 0) {
        return 0;
    }
    return (matched * 100) / total + matched * 10;
}

int parseOrdinalName(const char* spokenName) {
    char norm[64];
    textNormalize(spokenName, norm, sizeof(norm));

    const char* p = norm;
    bool hadPrefix = false;
    auto strip = [&p](const char* prefix) {
        const size_t len = strlen(prefix);
        if (strncmp(p, prefix, len) == 0) {
            p += len;
            while (*p == ' ') {
                ++p;
            }
            return true;
        }
        return false;
    };

    if (strip("ket qua ")) {
        hadPrefix = true;
    }
    if (strip("so thu ")) {
        hadPrefix = true;
    } else if (strip("so ")) {
        hadPrefix = true;
    }
    if (strip("cai ")) {
        hadPrefix = true;
    }
    if (strip("thu ")) {
        hadPrefix = true;
    }
    if (*p == '\0') {
        return 0;
    }

    if (*p >= '0' && *p <= '9') {
        int value = 0;
        for (; *p >= '0' && *p <= '9'; ++p) {
            value = value * 10 + (*p - '0');
        }
        return *p == '\0' ? value : 0;
    }

    if (!hadPrefix) {
        return 0;
    }
    if (strcmp(p, "dau tien") == 0) {
        return 1;
    }
    static const char* const kNumbers[] = {
        "",     "mot", "hai", "ba",  "bon", "nam",
        "sau",  "bay", "tam", "chin", "muoi",
    };
    for (int i = 1; i <= 10; ++i) {
        if (strcmp(p, kNumbers[i]) == 0) {
            return i;
        }
    }
    return 0;
}

size_t findCandidateByName(const char* spokenName) {
    char query[192];
    textNormalize(spokenName, query, sizeof(query));
    if (query[0] == '\0') {
        return sCount;
    }

    size_t bestIndex = sCount;
    int bestScore = 0;
    for (size_t i = 0; i < sCount; ++i) {
        char show[96];
        char title[256];
        char combined[352];
        textNormalize(sCandidates[i].show, show, sizeof(show));
        textNormalize(sCandidates[i].title, title, sizeof(title));
        snprintf(combined, sizeof(combined), "%s %s", show, title);

        int score = nameScore(query, show);
        const int titleScore = nameScore(query, title);
        if (titleScore > score) {
            score = titleScore;
        }
        const int combinedScore = nameScore(query, combined);
        if (combinedScore > score) {
            score = combinedScore;
        }
        // Strictly greater keeps the earlier, more relevant result on a tie.
        if (score > bestScore) {
            bestScore = score;
            bestIndex = i;
        }
    }
    return bestScore >= 50 ? bestIndex : sCount;
}

void showListOnScreen() {
    char lines[PODCAST_MAX_RESULTS][PODCAST_LIST_ITEM_BYTES];
    const char* linePtrs[PODCAST_MAX_RESULTS];
    for (size_t i = 0; i < sCount; ++i) {
        const Candidate& c = sCandidates[i];
        const char* title = c.title[0] != '\0' ? c.title : c.show;
        snprintf(lines[i], sizeof(lines[i]), "%u. %s", (unsigned)(i + 1),
                 title);
        linePtrs[i] = lines[i];
    }
    screenShowPodcastList(linePtrs, sCount, PODCAST_LIST_HOLD_MS);
}

}  // namespace

bool podcastSearchFromTool(JsonVariantConst args, char* result,
                           size_t resultLen) {
    String query = args["query"] | "";
    query.trim();
    if (query.length() == 0) {
        snprintf(result, resultLen,
                 "Thiếu chủ đề podcast. Ví dụ: mở podcast về công nghệ.");
        return false;
    }

    sCount = 0;
    sHasSelection = false;
    if (!searchItunes(query)) {
        searchPodcastIndex(query);
    }
    if (sCount == 0) {
        // Do not leave a stale list from an earlier search on screen.
        screenAppDismiss();
        snprintf(result, resultLen,
                 "Không tìm thấy podcast tiếng Việt phù hợp hoặc tập quá dài.");
        return false;
    }

    showListOnScreen();
    snprintf(result, resultLen,
             "Đã tìm thấy %u kết quả và hiển thị trên màn hình. Hãy hỏi người "
             "dùng muốn nghe kết quả nào; khi họ nói tên hoặc số thứ tự, gọi "
             "select_podcast.",
             (unsigned)sCount);
    return true;
}

bool podcastSelectFromTool(JsonVariantConst args, char* result,
                           size_t resultLen) {
    if (sCount == 0) {
        snprintf(result, resultLen,
                 "Chưa có danh sách podcast. Hãy tìm chủ đề trước.");
        return false;
    }

    const int index = args["index"] | 0;
    if (index >= 1 && (size_t)index <= sCount) {
        return playIndex((size_t)index - 1, result, resultLen);
    }

    const char* name = args["name"] | "";
    if (name[0] == '\0') {
        snprintf(result, resultLen,
                 "Hãy cho biết tên hoặc số thứ tự của kết quả muốn nghe.");
        return false;
    }

    const int ordinal = parseOrdinalName(name);
    if (ordinal >= 1 && (size_t)ordinal <= sCount) {
        return playIndex((size_t)ordinal - 1, result, resultLen);
    }

    const size_t found = findCandidateByName(name);
    if (found >= sCount) {
        snprintf(result, resultLen,
                 "Không tìm thấy kết quả khớp với '%s'. Hãy nói lại tên hoặc "
                 "số thứ tự.",
                 name);
        return false;
    }
    return playIndex(found, result, resultLen);
}

bool podcastNextFromTool(char* result, size_t resultLen) {
    if (sCount == 0) {
        snprintf(result, resultLen, "Chưa có danh sách podcast.");
        return false;
    }
    if (!sHasSelection) {
        // Nothing has played from this search yet: start at the top result.
        return playIndex(0, result, resultLen);
    }
    if (sIndex + 1 >= sCount) {
        snprintf(result, resultLen, "Đã hết danh sách podcast.");
        return false;
    }
    return playIndex(sIndex + 1, result, resultLen);
}

bool podcastPreviousFromTool(char* result, size_t resultLen) {
    if (sCount == 0) {
        snprintf(result, resultLen, "Chưa có danh sách podcast.");
        return false;
    }
    if (!sHasSelection || sIndex == 0) {
        snprintf(result, resultLen, "Đây là kết quả podcast đầu tiên.");
        return false;
    }
    return playIndex(sIndex - 1, result, resultLen);
}
