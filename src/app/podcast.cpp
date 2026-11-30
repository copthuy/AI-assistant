#include "podcast.h"

#include <HTTPClient.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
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

Candidate* sCandidates = nullptr;  // PSRAM
size_t sCapacity = 0;
size_t sCount = 0;
size_t sIndex = 0;
size_t sPageStart = 0;
bool sHasSelection = false;
bool sListShown = false;

// Diagnostics for get_status: why a result set is smaller than requested.
uint16_t sLastRawResults = 0;
uint16_t sLastLimit = 0;
uint16_t sRejectedUrl = 0;

// ---- Search-result cache file ----
constexpr const char* kCachePath = "/podcast.cache";
constexpr uint32_t kCacheMagic = 0x31434450;  // "PDC1" little-endian
constexpr uint16_t kCacheVersion = 1;

struct CacheHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    char query[96];
};

bool sSpiffsChecked = false;
bool sSpiffsReady = false;

// Parse the large iTunes response in PSRAM so 100 results do not exhaust the
// internal heap used by TLS/WebSocket.
struct PsramJsonAllocator : ArduinoJson::Allocator {
    void* allocate(size_t size) override {
        void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
        if (p == nullptr) {
            p = heap_caps_malloc(size, MALLOC_CAP_8BIT);
        }
        return p;
    }
    void deallocate(void* ptr) override {
        heap_caps_free(ptr);
    }
    void* reallocate(void* ptr, size_t size) override {
        void* p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM);
        if (p == nullptr) {
            p = heap_caps_realloc(ptr, size, MALLOC_CAP_8BIT);
        }
        return p;
    }
};
PsramJsonAllocator sJsonAllocator;

// ---- Last-played episode (NVS) ----
constexpr const char* kNvsNamespace = "podcast";
constexpr const char* kNvsUrl = "url";
constexpr const char* kNvsTitle = "title";
constexpr const char* kNvsShow = "show";
constexpr const char* kNvsPos = "pos";
constexpr const char* kNvsDur = "dur";
constexpr const char* kNvsDone = "done";

struct SavedPodcast {
    char url[512];
    char title[256];
    char show[96];
    uint32_t positionSec;
    uint32_t durationSec;
    bool finished;
    bool valid;
};

SavedPodcast sSaved = {};

bool ensureSpiffs() {
    if (sSpiffsChecked) {
        return sSpiffsReady;
    }
    sSpiffsChecked = true;
    sSpiffsReady = SPIFFS.begin(true);
#if NET_DEBUG
    if (!sSpiffsReady) {
        Serial.println("[podcast] SPIFFS mount failed; cache disabled");
    }
#endif
    return sSpiffsReady;
}

bool ensureCandidateCapacity() {
    if (sCandidates != nullptr) {
        return true;
    }
    // Keep the pool in PSRAM. Fall back to smaller pools, then internal RAM,
    // if PSRAM is fragmented so a search can still work.
    const size_t caps[] = {PODCAST_MAX_RESULTS, 30, PODCAST_PAGE_SIZE};
    for (size_t cap : caps) {
        Candidate* p = (Candidate*)heap_caps_malloc(
            cap * sizeof(Candidate), MALLOC_CAP_SPIRAM);
        if (p == nullptr) {
            p = (Candidate*)heap_caps_malloc(cap * sizeof(Candidate),
                                             MALLOC_CAP_8BIT);
        }
        if (p != nullptr) {
            sCandidates = p;
            sCapacity = cap;
#if NET_DEBUG
            Serial.printf("[podcast] candidate pool=%u (%u bytes)\n",
                          (unsigned)sCapacity,
                          (unsigned)(sCapacity * sizeof(Candidate)));
#endif
            return true;
        }
    }
#if NET_DEBUG
    Serial.printf("[podcast] candidate pool allocation failed\n");
#endif
    return false;
}

void deleteCacheFile() {
    if (ensureSpiffs()) {
        SPIFFS.remove(kCachePath);
    }
}

bool saveCacheFile(const char* query) {
    if (!ensureSpiffs() || sCandidates == nullptr || sCount == 0) {
        return false;
    }
    File f = SPIFFS.open(kCachePath, FILE_WRITE);
    if (!f) {
        return false;
    }
    CacheHeader hdr = {};
    hdr.magic = kCacheMagic;
    hdr.version = kCacheVersion;
    hdr.count = (uint16_t)sCount;
    strncpy(hdr.query, query != nullptr ? query : "", sizeof(hdr.query) - 1);
    hdr.query[sizeof(hdr.query) - 1] = '\0';
    bool ok = f.write((const uint8_t*)&hdr, sizeof(hdr)) == sizeof(hdr);
    if (ok) {
        const size_t bytes = sCount * sizeof(Candidate);
        ok = f.write((const uint8_t*)sCandidates, bytes) == bytes;
    }
    f.close();
    if (!ok) {
        SPIFFS.remove(kCachePath);
    }
    return ok;
}

bool loadCacheFile() {
    if (!ensureSpiffs() || !ensureCandidateCapacity()) {
        return false;
    }
    File f = SPIFFS.open(kCachePath, FILE_READ);
    if (!f) {
        return false;
    }
    CacheHeader hdr = {};
    bool ok = f.read((uint8_t*)&hdr, sizeof(hdr)) == sizeof(hdr) &&
              hdr.magic == kCacheMagic && hdr.version == kCacheVersion &&
              hdr.count > 0;
    if (ok) {
        size_t count = hdr.count;
        if (count > sCapacity) {
            count = sCapacity;
        }
        const size_t bytes = count * sizeof(Candidate);
        ok = f.read((uint8_t*)sCandidates, bytes) == bytes;
        if (ok) {
            sCount = count;
        }
    }
    f.close();
    if (!ok) {
        SPIFFS.remove(kCachePath);
        sCount = 0;
    }
    return ok;
}

// Ensure a previous list is available after a reboot or after the screen was
// dismissed. New searches delete the file, so stale results never mix.
bool ensureCacheLoaded() {
    if (sCount > 0) {
        return true;
    }
    if (!loadCacheFile()) {
        return false;
    }
    sIndex = 0;
    sPageStart = 0;
    sHasSelection = false;
    sListShown = false;
    return true;
}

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

void saveSavedPodcast() {
    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, false)) {
        return;
    }
    prefs.putString(kNvsUrl, sSaved.url);
    prefs.putString(kNvsTitle, sSaved.title);
    prefs.putString(kNvsShow, sSaved.show);
    prefs.putUInt(kNvsPos, sSaved.positionSec);
    prefs.putUInt(kNvsDur, sSaved.durationSec);
    prefs.putBool(kNvsDone, sSaved.finished);
    prefs.end();
}

void saveSavedPosition() {
    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, false)) {
        return;
    }
    prefs.putUInt(kNvsPos, sSaved.positionSec);
    prefs.putUInt(kNvsDur, sSaved.durationSec);
    prefs.putBool(kNvsDone, sSaved.finished);
    prefs.end();
}

void loadSavedPodcast() {
    Preferences prefs;
    if (!prefs.begin(kNvsNamespace, true)) {
        return;
    }
    const String url = prefs.getString(kNvsUrl, "");
    if (url.length() > 0) {
        copyField(sSaved.url, sizeof(sSaved.url), url.c_str());
        const String title = prefs.getString(kNvsTitle, "");
        const String show = prefs.getString(kNvsShow, "");
        copyField(sSaved.title, sizeof(sSaved.title), title.c_str());
        copyField(sSaved.show, sizeof(sSaved.show), show.c_str());
        sSaved.positionSec = prefs.getUInt(kNvsPos, 0);
        sSaved.durationSec = prefs.getUInt(kNvsDur, 0);
        sSaved.finished = prefs.getBool(kNvsDone, false);
        sSaved.valid = true;
    }
    prefs.end();
}

void rememberStarted(const Candidate& c, uint32_t positionSec) {
    copyField(sSaved.url, sizeof(sSaved.url), c.url);
    copyField(sSaved.title, sizeof(sSaved.title), c.title);
    copyField(sSaved.show, sizeof(sSaved.show), c.show);
    sSaved.positionSec = positionSec;
    sSaved.durationSec = c.durationMs / 1000UL;
    sSaved.finished = false;
    sSaved.valid = true;
    saveSavedPodcast();
}

bool urlLooksUnseekable(const char* url) {
    if (url == nullptr) {
        return true;
    }
    const char* end = strchr(url, '?');
    if (end == nullptr) {
        end = url + strlen(url);
    }
    const char* dot = end;
    while (dot > url && dot[-1] != '/') {
        --dot;
    }
    const size_t len = (size_t)(end - dot);
    if (len >= 4) {
        char ext[5] = {};
        for (size_t i = 0; i < 4; ++i) {
            char c = dot[len - 4 + i];
            if (c >= 'A' && c <= 'Z') {
                c = (char)(c + ('a' - 'A'));
            }
            ext[i] = c;
        }
        if (strcmp(ext, ".m4a") == 0 || strcmp(ext, ".mp4") == 0) {
            return true;
        }
    }
    return false;
}

void formatClock(char* out, size_t cap, uint32_t seconds) {
    snprintf(out, cap, "%u:%02u", (unsigned)(seconds / 60),
             (unsigned)(seconds % 60));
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
    if (url == nullptr || url[0] == '\0' ||
        (sCandidates != nullptr &&
         strlen(url) >= sizeof(sCandidates[0].url))) {
        ++sRejectedUrl;
        return false;
    }
    if (sCandidates == nullptr || sCount >= sCapacity) {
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

bool searchItunes(const String& query, size_t limit) {
    if (!ensureCandidateCapacity()) {
        return false;
    }
    WiFiClientSecure client;
    client.setInsecure();

    const String path =
        "/search?media=podcast&entity=podcastEpisode&country=VN&limit=" +
        String((unsigned)limit) + "&term=" + urlEncode(query);

    HTTPClient http;
    http.setTimeout(30000);
    if (!http.begin(client, "itunes.apple.com", 443, path, true)) {
        return false;
    }
    // iTunes switches to "Transfer-Encoding: chunked" for large result sets
    // (limit >= 20). getStream() returns the raw socket without removing the
    // chunk framing, which breaks the JSON parse. HTTP/1.0 makes the server
    // delimit the body by connection close instead, so the stream stays plain
    // JSON and the full 100-result response can be parsed.
    http.useHTTP10(true);
    http.setUserAgent("ESP32-Gemini-Assistant/1.0");

    const int code = http.GET();
#if NET_DEBUG
    Serial.printf("[podcast] iTunes limit=%u code=%d\n", (unsigned)limit,
                  code);
#endif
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
    // internal-RAM String could fragment or exhaust the heap. The filtered
    // result document itself lives in PSRAM for the 100-result case.
    JsonDocument doc(&sJsonAllocator);
    const DeserializationError err = deserializeJson(
        doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    if (err) {
#if NET_DEBUG
        Serial.printf("[podcast] iTunes parse error: %s\n", err.c_str());
#endif
        return false;
    }

    sCount = 0;
    sLastRawResults = (uint16_t)doc["results"].size();
    sLastLimit = (uint16_t)limit;
    sRejectedUrl = 0;
    for (JsonObject item : doc["results"].as<JsonArray>()) {
        const char* url = item["episodeUrl"] | "";
        const char* title = item["trackName"] | "";
        const char* show = item["collectionName"] | "";
        const char* date = item["releaseDate"] | "";
        const uint32_t durationMs = item["trackTimeMillis"] | 0UL;
        addCandidate(url, title, show, date, durationMs);
    }
#if NET_DEBUG
    Serial.printf("[podcast] iTunes parsed=%u valid=%u capacity=%u\n",
                  (unsigned)doc["results"].size(), (unsigned)sCount,
                  (unsigned)sCapacity);
#endif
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
    // Same chunked-transfer issue as iTunes: parse the raw stream only when
    // the body is delimited by connection close rather than chunk framing.
    http.useHTTP10(true);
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
        secret[0] == '\0' || !ensureCandidateCapacity()) {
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
    if (!radioPlayUrl(c.url, "Podcast", PODCAST_PREAMP, true, 0)) {
        snprintf(result, resultLen, "Không mở được podcast.");
        return false;
    }
    sIndex = index;
    sHasSelection = true;
    rememberStarted(c, 0);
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

void showListOnScreen(size_t start) {
    if (start >= sCount) {
        return;
    }
    const size_t end = sCount < start + PODCAST_PAGE_SIZE
                           ? sCount
                           : start + PODCAST_PAGE_SIZE;
    char lines[PODCAST_PAGE_SIZE][PODCAST_LIST_ITEM_BYTES];
    const char* linePtrs[PODCAST_PAGE_SIZE];
    size_t shown = 0;
    for (size_t i = start; i < end; ++i) {
        const Candidate& c = sCandidates[i];
        const char* title = c.title[0] != '\0' ? c.title : c.show;
        snprintf(lines[shown], sizeof(lines[shown]), "%u. %s",
                 (unsigned)(i + 1), title);
        linePtrs[shown] = lines[shown];
        ++shown;
    }
    screenShowPodcastList(linePtrs, shown, PODCAST_LIST_HOLD_MS);
    sListShown = true;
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

    if (!ensureCandidateCapacity()) {
        snprintf(result, resultLen,
                 "Không đủ bộ nhớ để tìm podcast. Hãy thử lại.");
        return false;
    }

    // A new topic invalidates the previous saved result list.
    deleteCacheFile();
    sCount = 0;
    sIndex = 0;
    sPageStart = 0;
    sHasSelection = false;

    // iTunes has no offset. Request the full 100-result relevance pool, then
    // step down only if the large transfer fails so search still works on a
    // slow link.
    if (!searchItunes(query, PODCAST_MAX_RESULTS) && sCount == 0) {
        if (!searchItunes(query, 30)) {
            searchItunes(query, 10);
        }
    }
    if (sCount == 0) {
        searchPodcastIndex(query);
    }
    if (sCount == 0) {
        // Do not leave a stale list from an earlier search on screen.
        screenAppDismiss();
        snprintf(result, resultLen,
                 "Không tìm thấy podcast tiếng Việt phù hợp hoặc tập quá dài.");
        return false;
    }

    const bool saved = saveCacheFile(query.c_str());
    showListOnScreen(0);
    const size_t shown =
        sCount < PODCAST_PAGE_SIZE ? sCount : PODCAST_PAGE_SIZE;
    snprintf(result, resultLen,
             "%s %u kết quả, đang hiện kết quả 1-%u trên màn hình. Hãy hỏi "
             "người dùng muốn nghe kết quả nào; khi họ nói tên hoặc số thứ tự, "
             "gọi select_podcast. Nếu họ muốn xem thêm, gọi more_podcasts.",
             saved ? "Đã lưu" : "Đã tìm thấy", (unsigned)sCount,
             (unsigned)shown);
    return true;
}

bool podcastMoreFromTool(char* result, size_t resultLen) {
    if (!ensureCacheLoaded()) {
        snprintf(result, resultLen,
                 "Chưa có danh sách podcast. Hãy tìm chủ đề trước.");
        return false;
    }
    if (!sListShown) {
        // Restored from /podcast.cache after a reboot or dismissed screen:
        // show the current page first instead of skipping it.
        showListOnScreen(sPageStart);
        const size_t shown =
            sCount < PODCAST_PAGE_SIZE ? sCount : PODCAST_PAGE_SIZE;
        snprintf(result, resultLen,
                 "Đang hiện kết quả 1-%u trong tổng %u. Hỏi người dùng muốn "
                 "nghe kết quả nào; khi họ nói tên hoặc số thứ tự, gọi "
                 "select_podcast.",
                 (unsigned)shown, (unsigned)sCount);
        return true;
    }
    if (sPageStart + PODCAST_PAGE_SIZE >= sCount) {
        snprintf(result, resultLen, "Đã hết danh sách (%u kết quả).",
                 (unsigned)sCount);
        return false;
    }

    sPageStart += PODCAST_PAGE_SIZE;
    showListOnScreen(sPageStart);
    const size_t end = sCount < sPageStart + PODCAST_PAGE_SIZE
                           ? sCount
                           : sPageStart + PODCAST_PAGE_SIZE;
    snprintf(result, resultLen,
             "Đang hiện kết quả %u-%u trong tổng %u. Hỏi người dùng muốn nghe "
             "kết quả nào; khi họ nói tên hoặc số thứ tự, gọi select_podcast. "
             "Nếu họ muốn xem thêm, gọi more_podcasts.",
             (unsigned)(sPageStart + 1), (unsigned)end, (unsigned)sCount);
    return true;
}

bool podcastSelectFromTool(JsonVariantConst args, char* result,
                           size_t resultLen) {
    if (!ensureCacheLoaded()) {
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
    if (!ensureCacheLoaded()) {
        snprintf(result, resultLen, "Chưa có danh sách podcast.");
        return false;
    }
    if (!sHasSelection) {
        // Nothing has played from this search yet: start at the first result
        // on the page currently shown.
        return playIndex(sPageStart, result, resultLen);
    }
    if (sIndex + 1 >= sCount) {
        snprintf(result, resultLen, "Đã hết danh sách podcast.");
        return false;
    }
    return playIndex(sIndex + 1, result, resultLen);
}

bool podcastPreviousFromTool(char* result, size_t resultLen) {
    if (!ensureCacheLoaded()) {
        snprintf(result, resultLen, "Chưa có danh sách podcast.");
        return false;
    }
    if (!sHasSelection || sIndex == 0) {
        snprintf(result, resultLen, "Đây là kết quả podcast đầu tiên.");
        return false;
    }
    return playIndex(sIndex - 1, result, resultLen);
}

void podcastBegin() {
    // Allocate the result pool early, before the PCM/WebSocket/audio buffers
    // fragment PSRAM. This guarantees the full 100-result capacity.
    ensureCandidateCapacity();
    loadSavedPodcast();
}

bool podcastResumeFromTool(char* result, size_t resultLen) {
    if (!sSaved.valid || sSaved.url[0] == '\0') {
        snprintf(result, resultLen,
                 "Chưa có podcast nào được nghe trước đó.");
        return false;
    }

    const bool wasFinished = sSaved.finished;
    const bool hadPosition = sSaved.positionSec > 0;
    uint32_t start = wasFinished ? 0 : sSaved.positionSec;
    const bool cannotSeek = urlLooksUnseekable(sSaved.url);
    if (cannotSeek) {
        start = 0;
    }
    if (sSaved.durationSec > 0 && start >= sSaved.durationSec) {
        start = 0;
    }

    if (!radioPlayUrl(sSaved.url, "Podcast", PODCAST_PREAMP, true, start)) {
        snprintf(result, resultLen, "Không mở lại được podcast.");
        return false;
    }

    sSaved.positionSec = start;
    sSaved.finished = false;
    saveSavedPodcast();

    char position[16];
    formatClock(position, sizeof(position), start);
    if (start > 0) {
        snprintf(result, resultLen,
                 "Đang mở lại podcast: %s - %s, tiếp tục từ %s.",
                 sSaved.show, sSaved.title, position);
    } else if (cannotSeek && hadPosition && !wasFinished) {
        snprintf(result, resultLen,
                 "Tập này không hỗ trợ tua, đang mở lại từ đầu: %s - %s.",
                 sSaved.show, sSaved.title);
    } else {
        snprintf(result, resultLen, "Đang mở lại podcast: %s - %s.",
                 sSaved.show, sSaved.title);
    }
    return true;
}

void podcastSaveProgress(uint32_t positionSec) {
    if (!sSaved.valid) {
        return;
    }
    if (sSaved.durationSec > 0 && positionSec >= sSaved.durationSec) {
        positionSec = sSaved.durationSec - 1;
    }
    if (positionSec == sSaved.positionSec && !sSaved.finished) {
        return;
    }
    sSaved.positionSec = positionSec;
    sSaved.finished = false;
    saveSavedPosition();
}

void podcastMarkFinished() {
    if (!sSaved.valid) {
        return;
    }
    sSaved.positionSec = 0;
    sSaved.finished = true;
    saveSavedPosition();
}

void podcastDiagnostics(char* out, size_t len) {
    snprintf(out, len,
             "Podcast limit %u raw %u cached %u/%u, rejected url %u.",
             (unsigned)sLastLimit, (unsigned)sLastRawResults,
             (unsigned)sCount, (unsigned)sCapacity,
             (unsigned)sRejectedUrl);
}
