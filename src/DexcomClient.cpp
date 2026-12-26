#include "DexcomClient.h"

#include <ArduinoJson.h>

#if defined(ESP32)
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#else
#include <ESP8266HTTPClient.h>
#include <StackThunk.h>
#include <WiFiClientSecureBearSSL.h>
#endif

#include "CrashLog.h"
#include "DexcomParse.h"
#include "RootCAs.h"
#include "TlsRoom.h"

namespace dexcom {
namespace {

// The public application ID used by Dexcom's own Share apps and by open-source Share clients.
constexpr const char* APPLICATION_ID = "d89443d2-327c-4a6f-89e5-496bbb0317db";

char sessionId[40] = "";
Diag diag;

const char* host(DexcomRegion r) { return r == DexcomRegion::US ? "share2.dexcom.com" : "shareous1.dexcom.com"; }

struct Response {
    int status = -1;
    String body;
};

// POSTs to https://<host>/ShareWebServices/Services/<path>, verifying the server against the
// Google Trust Services roots that Dexcom's certificates chain to.
Response post(const Settings& s, const char* step, const String& path, const String& json) {
    Response res;
    diag = Diag();
    diag.step = step;
    crashlog::setActivity(step);
    const String url = String(F("https://")) + host(s.region) + F("/ShareWebServices/Services/") + path;
#if defined(ESP32)
    WiFiClientSecure client;
    client.setCACert(DEXCOM_ROOT_CAS);
    client.setHandshakeTimeout(15);
    diag.heapBefore = ESP.getFreeHeap();
    diag.maxBlockBefore = ESP.getMaxAllocHeap();
    diag.tlsBuffer = 16384;
#else
    BearSSL::WiFiClientSecure client;
    static BearSSL::X509List* anchors = nullptr;
    if (anchors == nullptr) anchors = new BearSSL::X509List(DEXCOM_ROOT_CAS);
    client.setTrustAnchors(anchors);
    // Dexcom sits behind Cloudflare, which ignores the max-fragment-length extension and sends the
    // certificate chain as one ~4 KB record (measured 3,990 bytes in Nov 2026). BearSSL needs 325
    // bytes on top of the largest record. Use the full 16 KB buffer when the heap allows it, else
    // 6 KB, which covers the handshake and the small records Cloudflare uses for short responses.
    const uint32_t full = 16384 + 325, small = 6144 + 325;
    diag.heapBefore = ESP.getFreeHeap();
    diag.maxBlockBefore = ESP.getMaxFreeBlockSize();
#if defined(MMU_IRAM_HEAP)
    const bool roomy = true;  // the buffers go in the IRAM heap; tlsroom::fits checks both heaps
#else
    const bool roomy = diag.maxBlockBefore > full + 2048 && diag.heapBefore > full + 14000;
#endif
    // As for Nightscout: never start a connection BearSSL would abort for lack of memory.
    diag.tlsBuffer = roomy && tlsroom::fits(full, 1024) ? full : tlsroom::fits(small, 1024) ? small : 0;
    if (diag.tlsBuffer == 0) return res;  // status 0: a network error, tried again later
    client.setBufferSizes(diag.tlsBuffer, 1024);
    stack_thunk_repaint();  // so a crash report shows this connection's frames, not an older one's
    client.setTimeout(15);
#endif
    HTTPClient http;
    http.setTimeout(15000);
    http.setReuse(false);
    if (!http.begin(client, url)) return res;
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Accept", "application/json");
    http.addHeader("User-Agent", "GlucoCube/" GLUCOCUBE_VERSION);
    res.status = http.POST(json);
    if (res.status > 0) res.body = http.getString();
    diag.httpStatus = res.status;
    diag.bodyBytes = res.body.length();
#if defined(ESP32)
    diag.sslError = client.lastError(nullptr, 0);
#else
    diag.sslError = client.getLastSSLError();
#endif
    http.end();
    return res;
}

String quoted(const String& s) {
    JsonDocument doc;
    doc.set(s);
    String out;
    serializeJson(doc, out);
    return out;
}

Result classify(const Response& r) {
    if (r.status <= 0) return Result::NetworkError;
    const ErrorKind e = parseError(r.body.c_str());
    if (e == ErrorKind::BadCredentials) return Result::BadCredentials;
    return Result::ServerError;
}

// Two steps, as in Dexcom's own apps: account name -> account ID, then account ID -> session ID.
Result login(const Settings& s) {
    sessionId[0] = '\0';
    char accountId[40];
    Response r = post(s, "auth", F("General/AuthenticatePublisherAccount"),
                      String("{\"accountName\":") + quoted(s.dexcomUsername) + ",\"password\":" +
                          quoted(s.dexcomPassword) + ",\"applicationId\":\"" + APPLICATION_ID + "\"}");
    if (r.status != 200) return classify(r);
    if (!parseId(r.body.c_str(), accountId, sizeof accountId)) return Result::BadCredentials;

    r = post(s, "login", F("General/LoginPublisherAccountById"),
             String("{\"accountId\":\"") + accountId + "\",\"password\":" + quoted(s.dexcomPassword) +
                 ",\"applicationId\":\"" + APPLICATION_ID + "\"}");
    if (r.status != 200) return classify(r);
    if (!parseId(r.body.c_str(), sessionId, sizeof sessionId)) return Result::BadCredentials;
    return Result::Ok;
}

Result read(const Settings& s, int minutes, int maxCount, ReadingBuffer& out, bool& sessionExpired) {
    sessionExpired = false;
    const String path = String(F("Publisher/ReadPublisherLatestGlucoseValues?sessionId=")) + sessionId +
                        "&minutes=" + minutes + "&maxCount=" + maxCount;
    Response r = post(s, "read", path, "");
    if (r.status == 200) {
        const int64_t t = (int64_t)time(nullptr);
        return parseReadings(r.body.c_str(), out, t > 1700000000 ? t : 0) >= 0 ? Result::Ok : Result::ServerError;
    }
    if (r.status > 0 && parseError(r.body.c_str()) == ErrorKind::SessionExpired) {
        sessionExpired = true;
        return Result::ServerError;
    }
    return classify(r);
}

}  // namespace

Result fetch(const Settings& s, int minutes, int maxCount, ReadingBuffer& out) {
    if (!s.hasDexcom()) return Result::BadCredentials;
    if (sessionId[0] == '\0') {
        const Result l = login(s);
        if (l != Result::Ok) return l;
    }
    bool expired = false;
    Result r = read(s, minutes, maxCount, out, expired);
    if (expired) {
        // Sessions last a few hours; log in again once and retry.
        const Result l = login(s);
        if (l != Result::Ok) return l;
        r = read(s, minutes, maxCount, out, expired);
    }
    return r;
}

void reset() { sessionId[0] = '\0'; }

const Diag& lastDiag() { return diag; }

const char* describe(Result r) {
    switch (r) {
        case Result::Ok:
            return "connected";
        case Result::BadCredentials:
            return "login failed";
        case Result::NetworkError:
            return "cannot reach Dexcom";
        default:
            return "unexpected Dexcom response";
    }
}

}  // namespace dexcom
