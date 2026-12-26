#include "NightscoutClient.h"

#include <ArduinoJson.h>
#include <time.h>

#if defined(ESP32)
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha1.h>
#else
#include <ESP8266HTTPClient.h>
#include <Hash.h>
#include <StackThunk.h>
#include <WiFiClientSecureBearSSL.h>
#endif

#include "CrashLog.h"
#include "NightscoutParse.h"
#include "RootCAs.h"
#include "TlsRoom.h"

namespace nightscout {
namespace {

Diag diag;

// "https://abc.ns.gluroo.com/" -> "https://abc.ns.gluroo.com".
String baseUrl(const Settings& s) {
    String u = s.nsUrl;
    u.trim();
    const int q = u.indexOf('?');
    if (q >= 0) u = u.substring(0, q);
    while (u.endsWith("/")) u.remove(u.length() - 1);
    if (!u.startsWith("http://") && !u.startsWith("https://")) u = String("https://") + u;
    return u;
}

String tokenParam(const Settings& s) {
    String t = s.nsToken;
    t.trim();
    return t;
}

#if defined(ESP32)
// Nightscout's api-secret header: the SHA-1 of the token, in lower-case hex.
String sha1(const String& text) {
    uint8_t d[20];
    mbedtls_sha1_ret(reinterpret_cast<const uint8_t*>(text.c_str()), text.length(), d);
    char hex[41];
    for (int i = 0; i < 20; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
    return String(hex);
}
#endif

// One GET in flight. Kept together so the TLS client outlives the HTTP client that reads through it.
struct Request {
#if defined(ESP32)
    WiFiClientSecure secure;
#else
    BearSSL::X509List* anchors = nullptr;  // freed with the request, so it holds no heap between fetches
    BearSSL::WiFiClientSecure secure;
#endif
    WiFiClient plain;
    HTTPClient http;
    ~Request() {
        http.end();
        secure.stop();
#if !defined(ESP32)
        delete anchors;
#endif
    }
};

// Sends the GET for `path`. On Ok the JSON body is ready to read from req.http.getStream().
Result open(const Settings& s, const char* step, const String& path, Request& req) {
    diag = Diag();
    diag.step = step;
    crashlog::setActivity(step);
    const String token = tokenParam(s);
    const bool bearer = tokenIsNocturne(token.c_str());
    String url = baseUrl(s) + path;
    if (token.length() && !bearer) url += String(path.indexOf('?') >= 0 ? "&" : "?") + "token=" + token;

    // https for Gluroo and hosted sites; plain http for a Nightscout on the home network.
    const bool tls = url.startsWith("https://");
    diag.heapBefore = ESP.getFreeHeap();
#if defined(ESP32)
    diag.maxBlockBefore = ESP.getMaxAllocHeap();
#else
    diag.maxBlockBefore = ESP.getMaxFreeBlockSize();
#endif
    if (tls) {
        // Only the roots this host needs: each one held costs heap the connection needs.
        String host = url.substring(8);
        const int slash = host.indexOf('/');
        if (slash >= 0) host = host.substring(0, slash);
        const int colon = host.indexOf(':');
        if (colon >= 0) host = host.substring(0, colon);
        host.toLowerCase();
        const bool gluroo = host.endsWith(".gluroo.com") || host == "gluroo.com";
#if defined(ESP32)
        // The ESP32 has the memory for full 16 KB TLS records; mbedTLS sizes its own buffers.
        req.secure.setCACert(gluroo ? AMAZON_ROOT_CA_1 : NIGHTSCOUT_ROOT_CAS);
        req.secure.setHandshakeTimeout(15);
        diag.tlsBuffer = 16384;
#else
        req.anchors = new BearSSL::X509List(gluroo ? AMAZON_ROOT_CA_1 : NIGHTSCOUT_ROOT_CAS);
        req.secure.setTrustAnchors(req.anchors);
        // Gluroo's servers (AWS) send records of up to 16 KB and do not shorten them on request (no MFLN),
        // so they need the full receive buffer; a 6 KB one fails with BR_ERR_TOO_LARGE. Smaller servers
        // get by with 6 KB. Use the full one whenever everything else TLS needs still fits beside it;
        // when not even the small one fits, skip this fetch rather than let BearSSL abort.
        const uint32_t full = 16384 + 325, small = 6144 + 325;
        diag.tlsBuffer = tlsroom::fits(full, 512) ? full : tlsroom::fits(small, 512) ? small : 0;
        if (diag.tlsBuffer == 0) {
            diag.lowMemory = true;
            return Result::NetworkError;
        }
        req.secure.setBufferSizes(diag.tlsBuffer, 512);
        stack_thunk_repaint();  // so a crash report shows this connection's frames, not an older one's
        req.secure.setTimeout(15);
#endif
    }

    HTTPClient& http = req.http;
    http.setTimeout(15000);
    http.setReuse(false);
    http.useHTTP10(true);  // no chunked encoding, so the stream is plain JSON
    if (!(tls ? http.begin(req.secure, url) : http.begin(req.plain, url))) return Result::NetworkError;
    http.addHeader("Accept", "application/json");
    http.addHeader("User-Agent", "GlucoCube/" GLUCOCUBE_VERSION);
    if (bearer) {
        http.addHeader("Authorization", String("Bearer ") + token);  // Nocturne
    } else if (token.length()) {
        http.addHeader("api-secret", sha1(token));  // Nightscout's API_SECRET style
    }
    const int status = http.GET();
    diag.heapDuring = ESP.getFreeHeap();  // with the TLS session open: the real headroom
    diag.httpStatus = status;
#if defined(ESP32)
    diag.sslError = tls ? req.secure.lastError(nullptr, 0) : 0;
#else
    diag.sslError = tls ? req.secure.getLastSSLError() : 0;
#endif
    if (status <= 0) return Result::NetworkError;
    if (status == 401 || status == 403) return Result::BadCredentials;
    if (status != 200) return Result::ServerError;
    return Result::Ok;
}

// GETs `path` and parses the whole JSON answer straight from the connection through `filter`.
Result getJson(const Settings& s, const char* step, const String& path, JsonDocument& filter, JsonDocument& doc) {
    Request req;
    const Result r = open(s, step, path, req);
    if (r != Result::Ok) return r;
    return deserializeJson(doc, req.http.getStream(), DeserializationOption::Filter(filter)) ? Result::ServerError
                                                                                              : Result::Ok;
}

// Reads a JSON array from `in` one element at a time, through `filter` (the filter for one element),
// and hands each to `take`. Memory use does not grow with the length of the list. Returns how many
// elements were read, or -1 when the answer is not a well-formed array.
template <typename F>
int forEachElement(Stream& in, const JsonVariantConst filter, F take) {
    if (!in.find("[")) return -1;
    JsonDocument item;
    int items = 0;
    for (;;) {
        int c;
        while ((c = in.peek()) == ' ' || c == '\n' || c == '\r' || c == '\t') in.read();
        if (c == ']') break;  // an empty list is "[]"
        if (deserializeJson(item, in, DeserializationOption::Filter(filter))) return -1;
        take(item.as<JsonObject>());
        items++;
        if (!in.findUntil(",", "]")) break;
    }
    return items;
}

String isoTime(int64_t epoch) {
    char out[24];
    time_t t = (time_t)epoch;
    struct tm g;
    gmtime_r(&t, &g);
    strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &g);
    return String(out);
}

}  // namespace

Result fetchEntries(const Settings& s, int count, ReadingBuffer& out, char* device, size_t deviceLen) {
    Request req;
    const Result r = open(s, "entries", String(F("/api/v1/entries/sgv.json?count=")) + count, req);
    if (r != Result::Ok) return r;
    JsonDocument filter;
    entriesFilter(filter);
    int64_t newestMs = 0;
    const int64_t t = (int64_t)time(nullptr);
    const int64_t now = t > 1700000000 ? t : 0;  // 0 until NTP has set the clock
    diag.items = forEachElement(req.http.getStream(), filter[0], [&](JsonObject e) {
        if (!readEntry(e, out, now)) return;
        const int64_t ms = e["date"] | (int64_t)0;
        if (ms > newestMs) {
            newestMs = ms;
            entryDevice(e, device, deviceLen);
        }
    });
    return diag.items < 0 ? Result::ServerError : Result::Ok;
}

Result fetchTreatments(const Settings& s, int64_t sinceEpoch, TreatmentBuffer& out, BasalBuffer& basals) {
    Request req;
    const Result r = open(s, "treatments",
                          String(F("/api/v1/treatments.json?count=400&find[created_at][$gte]=")) + isoTime(sinceEpoch), req);
    if (r != Result::Ok) return r;
    // Gluroo sends a Temp Basal every 5-30 minutes, so 8 hours is a long list: read it one object at a
    // time, so memory use does not grow with it. Straight into the live buffers (nothing is drawn during
    // a fetch, and RAM is short): the source is the record, so a deleted treatment disappears here too.
    // If the answer breaks off, what was read is kept (the newest come first) and the fetch counts as
    // failed, so it is tried again soon.
    out.clear();
    basals.clear();
    JsonDocument filter;
    treatmentsFilter(filter);
    diag.items = forEachElement(req.http.getStream(), filter[0], [&](JsonObject j) {
        if (!readTreatment(j, out)) readBasal(j, basals);
    });
    return diag.items < 0 ? Result::ServerError : Result::Ok;
}

Result fetchDeviceIob(const Settings& s, int& iobCenti, int64_t& epoch, bool& found) {
    JsonDocument filter;
    deviceStatusFilter(filter);
    JsonDocument doc;
    const Result r = getJson(s, "devicestatus", F("/api/v1/devicestatus.json?count=1"), filter, doc);
    if (r != Result::Ok) return r;
    found = readDeviceIob(doc, iobCenti, epoch);
    return Result::Ok;
}

const char* describe(Result r) {
    switch (r) {
        case Result::Ok:
            return "connected";
        case Result::BadCredentials:
            return "token rejected";
        case Result::NetworkError:
            return "cannot reach Nightscout";
        default:
            return "unexpected Nightscout response";
    }
}

const Diag& lastDiag() { return diag; }

}  // namespace nightscout
