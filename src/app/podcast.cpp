#include "podcast.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha1.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "config.h"
#include "radio.h"
#include "secrets.h"

#ifndef PODCAST_INDEX_KEY
#define PODCAST_INDEX_KEY ""
#endif
#ifndef PODCAST_INDEX_SECRET
#define PODCAST_INDEX_SECRET ""
#endif

namespace {

struct Candidate {
    char url[512];
    char title[160];
    char show[96];
    char date[32];       // ISO-8601 UTC; lexicographic order == chronological
    uint32_t durationMs;
};

Candidate sCandidates[PODCAST_MAX_RESULTS];
size_t sCount = 0;
size_t sIndex = 0;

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

    const String term = query + " tiếng Việt";
    const String path =
        "/search?media=podcast&entity=podcastEpisode&country=VN&limit=5"
        "&term=" +
        urlEncode(term);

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

size_t selectInitialIndex() {
    if (sCount == 0) {
        return 0;
    }
    size_t window = sCount < PODCAST_RELEVANCE_WINDOW
                        ? sCount
                        : PODCAST_RELEVANCE_WINDOW;
    size_t best = 0;
    for (size_t i = 1; i < window; ++i) {
        if (strcmp(sCandidates[i].date, sCandidates[best].date) > 0) {
            best = i;
        }
    }
    return best;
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
    snprintf(result, resultLen, "Đang mở podcast: %s - %s", c.show, c.title);
    return true;
}

}  // namespace

bool podcastPlayFromTool(JsonVariantConst args, char* result, size_t resultLen) {
    const char* query = args["query"] | "";
    if (query[0] == '\0') {
        snprintf(result, resultLen,
                 "Thiếu chủ đề podcast. Ví dụ: mở podcast về công nghệ.");
        return false;
    }

    sCount = 0;
    if (!searchItunes(query)) {
        searchPodcastIndex(query);
    }
    if (sCount == 0) {
        snprintf(result, resultLen,
                 "Không tìm thấy podcast tiếng Việt phù hợp hoặc tập quá dài.");
        return false;
    }

    const size_t index = selectInitialIndex();
    return playIndex(index, result, resultLen);
}

bool podcastNextFromTool(char* result, size_t resultLen) {
    if (sCount == 0) {
        snprintf(result, resultLen, "Chưa có danh sách podcast.");
        return false;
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
    if (sIndex == 0) {
        snprintf(result, resultLen, "Đây là tập podcast đầu tiên.");
        return false;
    }
    return playIndex(sIndex - 1, result, resultLen);
}
