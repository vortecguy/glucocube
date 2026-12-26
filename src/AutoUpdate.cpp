#include "AutoUpdate.h"

namespace autoupdate {

const char* describe(Outcome o) {
    switch (o) {
        case Outcome::UpToDate: return "up to date";
        case Outcome::Installed: return "installed";
        case Outcome::Skipped: return "skipped";
        default: return "failed";
    }
}

}  // namespace autoupdate

#if defined(GTV_AUTO_UPDATE)

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>
#include <time.h>

#include "FirmwareFile.h"
#include "RootCAs.h"

namespace autoupdate {
namespace {

constexpr const char* ATTEMPT_FILE = "/autoupdate.json";  // the last version tried, and when
constexpr int64_t RETRY_AFTER = 24 * 3600;
constexpr uint32_t STALL_MS = 20000;  // no data for this long: give up

// One GET to the project site, kept together so the TLS client outlives the HTTP client.
// Test builds may point GTV_FEED_URL at a plain http:// feed on the local network; release builds
// use the https:// project site, checked against its root certificate.
constexpr bool PLAIN_FEED = GTV_FEED_URL[0] == 'h' && GTV_FEED_URL[4] == ':';

struct Request {
    WiFiClientSecure secure;
    WiFiClient plain;
    HTTPClient http;
    ~Request() {
        http.end();
        secure.stop();
        plain.stop();
    }
};

int open(Request& req, const String& url) {
    req.secure.setCACert(GITHUB_PAGES_ROOT_CA);
    req.secure.setHandshakeTimeout(15);
    req.http.setTimeout(15000);
    req.http.setReuse(false);
    req.http.useHTTP10(true);  // no chunked encoding: the body arrives as it is
    WiFiClient& client = PLAIN_FEED ? req.plain : static_cast<WiFiClient&>(req.secure);
    if (!req.http.begin(client, url)) return -1;
    req.http.addHeader("User-Agent", "GlucoCube/" GLUCOCUBE_VERSION);
    return req.http.GET();
}

// The version tried last, and when, so a version that fails is not retried on every start-up.
bool triedRecently(const String& version, int64_t now) {
    File f = LittleFS.open(ATTEMPT_FILE, "r");
    if (!f) return false;
    JsonDocument doc;
    const bool ok = !deserializeJson(doc, f);
    f.close();
    if (!ok) return false;
    const int64_t t = doc["t"] | (int64_t)0;
    return version == (doc["v"] | "") && now - t < RETRY_AFTER && now >= t;
}

void rememberAttempt(const String& version, int64_t now) {
    File f = LittleFS.open(ATTEMPT_FILE, "w");
    if (!f) return;
    JsonDocument doc;
    doc["v"] = version;
    doc["t"] = now;
    serializeJson(doc, f);
    f.close();
}

String hex(const uint8_t* d, size_t n) {
    String s;
    s.reserve(n * 2);
    char b[3];
    for (size_t i = 0; i < n; i++) {
        snprintf(b, sizeof b, "%02x", d[i]);
        s += b;
    }
    return s;
}

Outcome fail(Report& report, const String& why) {
    report.outcome = Outcome::Failed;
    report.detail = why;
    return Outcome::Failed;
}

}  // namespace

Outcome run(Progress progress, Report& report) {
    report = Report();
    report.when = (int64_t)time(nullptr);
    const String feed = GTV_FEED_URL;

    // 1. What is the newest release, and which file is this board's?
    String file, sha;
    size_t size = 0;
    {
        Request req;
        const int status = open(req, feed + "latest.json");
        if (status != 200) return fail(report, String("couldn't read latest.json (") + status + ")");
        JsonDocument filter;
        filter["version"] = true;
        filter[firmware::CHIP]["file"] = true;
        filter[firmware::CHIP]["size"] = true;
        filter[firmware::CHIP]["sha256"] = true;
        JsonDocument doc;
        if (deserializeJson(doc, req.http.getStream(), DeserializationOption::Filter(filter))) {
            return fail(report, "latest.json is not valid");
        }
        report.latest = doc["version"] | "";
        file = doc[firmware::CHIP]["file"] | "";
        sha = doc[firmware::CHIP]["sha256"] | "";
        size = doc[firmware::CHIP]["size"] | 0;
        sha.toLowerCase();
        if (report.latest.isEmpty() || file.isEmpty() || sha.length() != 64 || size < 4096) {
            return fail(report, "latest.json has no file for this board");
        }
    }
    if (firmware::compareVersions(report.latest.c_str(), GLUCOCUBE_VERSION) <= 0) {
        report.outcome = Outcome::UpToDate;
        report.detail = String("v") + GLUCOCUBE_VERSION + " is the latest";
        return Outcome::UpToDate;
    }
    if (triedRecently(report.latest, report.when)) {
        report.outcome = Outcome::Skipped;
        report.detail = String("v") + report.latest + " failed to install less than a day ago";
        return Outcome::Skipped;
    }
    rememberAttempt(report.latest, report.when);

    // 2. Download it straight into the free app slot, checking as it goes. Nothing runs from that
    // slot until Update.end() succeeds, so any failure leaves the running version in place.
    if (progress) progress(report.latest.c_str(), 0);
    Request req;
    const int status = open(req, feed + file);
    if (status != 200) return fail(report, String("download failed (") + status + ")");
    const int length = req.http.getSize();
    if (length >= 0 && (size_t)length != size) return fail(report, "the download has the wrong size");
    if (!Update.begin(size)) return fail(report, String("can't start the update: ") + Update.errorString());

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts_ret(&ctx, 0);
    uint8_t* buf = new uint8_t[2048];
    WiFiClient* stream = req.http.getStreamPtr();
    size_t got = 0;
    int shown = 0;
    uint32_t lastData = millis();
    String why;
    while (got < size) {
        const size_t avail = stream->available();
        if (avail == 0) {
            if (!stream->connected() || millis() - lastData > STALL_MS) {
                why = "the download stopped";
                break;
            }
            delay(2);
            continue;
        }
        size_t n = avail < 2048 ? avail : 2048;
        if (n > size - got) n = size - got;
        n = stream->readBytes(buf, n);
        if (n == 0) continue;
        lastData = millis();
        if (got == 0) {
            why = firmware::problem(buf, n);
            if (why.length()) break;
        }
        mbedtls_sha256_update_ret(&ctx, buf, n);
        if (Update.write(buf, n) != n) {
            why = String("writing failed: ") + Update.errorString();
            break;
        }
        got += n;
        const int pct = (int)(got * 100 / size);
        if (progress && pct >= shown + 5) {
            shown = pct - pct % 5;
            progress(report.latest.c_str(), shown);
        }
    }
    delete[] buf;
    uint8_t digest[32];
    mbedtls_sha256_finish_ret(&ctx, digest);
    mbedtls_sha256_free(&ctx);

    if (why.isEmpty() && got != size) why = "the download was incomplete";
    if (why.isEmpty() && hex(digest, 32) != sha) why = "the download didn't match its checksum";
    if (why.length()) {
        Update.abort();
        return fail(report, why);
    }
    if (!Update.end(true)) return fail(report, String("installing failed: ") + Update.errorString());
    report.outcome = Outcome::Installed;
    report.detail = String("installed v") + report.latest;
    return Outcome::Installed;
}

}  // namespace autoupdate

#endif  // GTV_AUTO_UPDATE
