#include "Portal.h"

#include "Basal.h"

#include <ArduinoJson.h>
#include <DNSServer.h>

#if defined(ESP32)
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
using WebServerT = WebServer;
#else
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <Updater.h>
#include <WiFiUdp.h>
using WebServerT = ESP8266WebServer;
#endif

#include "Board.h"
#include "Display.h"
#include "PortalHtml.h"
#include "Schedule.h"
#include "Settings.h"

namespace portal {
namespace {

WebServerT server(80);
DNSServer dns;
bool hotspot = false;
bool restart = false;
uint32_t restartAt = 0;
bool updateOk = false;
bool panelUnsaved = false;  // a panel test changed the wiring in use without saving it
String updateError;
std::function<String()> status;
std::function<void(int)> brightnessHook;

// The settings password protects everything once the device is on the home network. The setup
// hotspot is left open, as it only exists until WiFi is configured.
bool allowed() {
    if (hotspot || settings.adminPassword.length() == 0) return true;
    if (server.authenticate("admin", settings.adminPassword.c_str())) return true;
    server.requestAuthentication(BASIC_AUTH, "GlucoCube");
    return false;
}

void sendSettings() {
    if (!allowed()) return;
    JsonDocument doc;
    doc["ssid"] = settings.wifiSsid;
    doc["dexuser"] = settings.dexcomUsername;
    doc["region"] = static_cast<int>(settings.region);
    doc["src"] = static_cast<int>(settings.source);
    doc["nsurl"] = settings.nsUrl;
    doc["treat"] = settings.showTreatments ? 1 : 0;
    doc["isf"] = settings.isf;
    doc["cr"] = settings.carbRatio;
    doc["carbmin"] = settings.carbMinutes / 60.0;
    doc["cpeak"] = settings.carbPeakMin;
    doc["sched"] = settings.basalSchedule;
    doc["forecast"] = settings.forecast ? 1 : 0;
    doc["stale"] = settings.staleMinutes;
    doc["units"] = static_cast<int>(settings.units);
    doc["h24"] = settings.use24h ? 1 : 0;
    doc["tz"] = settings.timezone;
    doc["bright"] = settings.brightness;
    doc["ndim"] = settings.nightDim ? 1 : 0;
    char hm[6];
    snprintf(hm, sizeof hm, "%02u:%02u", settings.nightStart / 60, settings.nightStart % 60);
    doc["nstart"] = hm;
    snprintf(hm, sizeof hm, "%02u:%02u", settings.nightEnd / 60, settings.nightEnd % 60);
    doc["nend"] = hm;
    doc["nbright"] = settings.nightBrightness;
    doc["ulow"] = settings.limits.urgentLow;
    doc["low"] = settings.limits.low;
    doc["high"] = settings.limits.high;
    doc["uhigh"] = settings.limits.urgentHigh;
    // Passwords never leave the device; the page only learns whether one is stored.
    doc["hasWifiPassword"] = settings.wifiPassword.length() > 0;
    doc["hasDexcomPassword"] = settings.dexcomPassword.length() > 0;
    doc["hasNsToken"] = settings.nsToken.length() > 0;
    doc["hasAdminPassword"] = settings.adminPassword.length() > 0;
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

int intArg(const char* name, int fallback) {
    return server.hasArg(name) && server.arg(name).length() ? server.arg(name).toInt() : fallback;
}

void save() {
    if (!allowed()) return;
    Settings s = settings;
    s.wifiSsid = server.arg("ssid");
    s.wifiSsid.trim();
    if (s.wifiSsid.length() == 0 || s.wifiSsid.length() > 32) {
        server.send(400, "text/plain", "Enter the WiFi network name.");
        return;
    }
    if (server.arg("wifipw").length()) s.wifiPassword = server.arg("wifipw");
    s.dexcomUsername = server.arg("dexuser");
    s.dexcomUsername.trim();
    if (server.arg("dexpw").length()) s.dexcomPassword = server.arg("dexpw");
    s.region = intArg("region", 0) == 1 ? DexcomRegion::OutsideUS : DexcomRegion::US;
    s.source = intArg("src", 0) == 1 ? DataSource::Nightscout : DataSource::Dexcom;
    s.nsUrl = server.arg("nsurl");
    s.nsUrl.trim();
    if (server.arg("nstoken").length()) s.nsToken = server.arg("nstoken");
    if (server.arg("nstokenclear") == "1") s.nsToken = "";
    s.showTreatments = intArg("treat", 1) == 1;
    if (server.hasArg("isf") && server.arg("isf").length()) s.isf = constrain(intArg("isf", s.isf), 0, 400);
    if (server.hasArg("cr") && server.arg("cr").length()) s.carbRatio = constrain(intArg("cr", s.carbRatio), 1, 100);
    if (server.hasArg("carbmin") && server.arg("carbmin").length())
        s.carbMinutes = (uint16_t)constrain((int)lroundf(server.arg("carbmin").toFloat() * 60), 60, 480);
    if (server.hasArg("cpeak") && server.arg("cpeak").length())
        s.carbPeakMin = constrain(intArg("cpeak", s.carbPeakMin), 15, s.carbMinutes - 15);
    if (server.hasArg("sched")) {
        String sched = server.arg("sched");
        sched.trim();
        uint16_t slots[48];
        if (sched.length() > 0 && (sched.length() > 160 || !parseBasalSchedule(sched.c_str(), slots))) {
            server.send(400, "text/plain", "Scheduled basal: use time=rate pairs, e.g. 0:00=2.2,6:30=1.8");
            return;
        }
        s.basalSchedule = sched;
    }
    s.forecast = intArg("forecast", s.forecast ? 1 : 0) == 1;
    if (server.hasArg("stale") && server.arg("stale").length()) s.staleMinutes = constrain(intArg("stale", 15), 6, 60);
    if (s.source == DataSource::Nightscout && s.nsUrl.length() == 0) {
        server.send(400, "text/plain", "Enter the Nightscout or Gluroo URL.");
        return;
    }
    s.units = intArg("units", 0) == 1 ? Units::MmolL : Units::MgDl;
    s.use24h = intArg("h24", 0) == 1;
    if (server.arg("tz").length() && server.arg("tz").length() < 64) s.timezone = server.arg("tz");
    s.brightness = constrain(intArg("bright", s.brightness), 5, 100);
    s.nightDim = intArg("ndim", 0) == 1;
    s.nightStart = parseClockMinutes(server.arg("nstart").c_str(), s.nightStart);
    s.nightEnd = parseClockMinutes(server.arg("nend").c_str(), s.nightEnd);
    s.nightBrightness = constrain(intArg("nbright", s.nightBrightness), 0, 100);
    Limits l;
    l.urgentLow = intArg("ulow", 55);
    l.low = intArg("low", 70);
    l.high = intArg("high", 180);
    l.urgentHigh = intArg("uhigh", 250);
    if (!(l.urgentLow >= 40 && l.urgentLow < l.low && l.low < l.high && l.high < l.urgentHigh && l.urgentHigh <= 400)) {
        server.send(400, "text/plain", "Limits must go up: urgent low < low < high < urgent high.");
        return;
    }
    s.limits = l;
    if (server.arg("adminclear") == "1") {
        s.adminPassword = "";
    } else if (server.arg("adminpw").length()) {
        s.adminPassword = server.arg("adminpw");
    }
    settings = s;
    settings.save();
    server.send(200, "text/plain", "saved");
    restart = true;
    restartAt = millis() + 1500;
}

// GET /api/brightness?preview=40            -> show 40% now (not saved)
// GET /api/brightness?bright=..&ndim=..&nstart=..&nend=..&nbright=..&save=1 -> store and apply now,
// without a restart. Any subset of the fields may be sent.
void brightness() {
    if (!allowed()) return;
    if (server.hasArg("preview")) {
        const int level = constrain(server.arg("preview").toInt(), 0, 100);
        if (brightnessHook) brightnessHook(level);
        server.send(200, "text/plain", "preview");
        return;
    }
    if (server.hasArg("bright")) settings.brightness = constrain(server.arg("bright").toInt(), 5, 100);
    if (server.hasArg("ndim")) settings.nightDim = server.arg("ndim") == "1";
    if (server.hasArg("nstart")) settings.nightStart = parseClockMinutes(server.arg("nstart").c_str(), settings.nightStart);
    if (server.hasArg("nend")) settings.nightEnd = parseClockMinutes(server.arg("nend").c_str(), settings.nightEnd);
    if (server.hasArg("nbright")) settings.nightBrightness = constrain(server.arg("nbright").toInt(), 0, 100);
    if (server.arg("save") == "1") settings.save();
    if (brightnessHook) brightnessHook(-1);
    server.send(200, "text/plain", "saved");
}

void scan() {
    if (!allowed()) return;
    const int n = WiFi.scanNetworks();
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < n && i < 20; i++) {
        const String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) continue;
        bool seen = false;
        for (JsonVariant v : arr) seen |= ssid == v.as<const char*>();
        if (!seen) arr.add(ssid);
    }
    WiFi.scanDelete();
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

// GET /api/panel                       -> the panel wiring in use
// GET /api/panel?mode=3&hz=20000000...  -> try it now and draw a numbered test pattern (label=)
//                 &save=1               -> also keep it across restarts
// Parameters: sclk mosi cs dc rst (GPIO, -1 = none), mode (0/3), hz, inv (0/1), rot (0-3), hold (ms).
void panel() {
    if (!allowed()) return;
    PanelConfig c = settings.panel;
    bool changed = false;
    auto pin = [&](const char* name, int8_t& v) {
        if (server.hasArg(name)) { v = (int8_t)server.arg(name).toInt(); changed = true; }
    };
    pin("sclk", c.sclk);
    pin("mosi", c.mosi);
    pin("cs", c.cs);
    pin("dc", c.dc);
    pin("rst", c.rst);
    if (server.hasArg("mode")) { c.mode = (uint8_t)server.arg("mode").toInt(); changed = true; }
    if (server.hasArg("hz")) { c.hz = (uint32_t)server.arg("hz").toInt(); changed = true; }
    if (server.hasArg("inv")) { c.invert = server.arg("inv") == "1"; changed = true; }
    if (server.hasArg("rot")) { c.rotation = (uint8_t)server.arg("rot").toInt(); changed = true; }
    const bool test = changed || server.hasArg("label");
    if (test && !panelConfigValid(c)) {
        server.send(400, "text/plain", "Not allowed: pins must be safe GPIOs, distinct, mode 0 or 3.");
        return;
    }
    if (test) {
        display::reconfigure(c);
        const uint32_t hold = server.hasArg("hold") ? (uint32_t)server.arg("hold").toInt() : 20000;
        display::testPattern(server.hasArg("label") ? server.arg("label") : String("TEST"), hold > 300000 ? 300000 : hold);
        settings.panel = c;  // in use until restart
        if (server.arg("save") == "1") {
            settings.save();
            panelUnsaved = false;
        } else {
            panelUnsaved = true;
        }
    }
    JsonDocument doc;
    doc["sclk"] = c.sclk;
    doc["mosi"] = c.mosi;
    doc["cs"] = c.cs;
    doc["dc"] = c.dc;
    doc["rst"] = c.rst;
    doc["mode"] = c.mode;
    doc["hz"] = c.hz;
    doc["inv"] = c.invert ? 1 : 0;
    doc["rot"] = c.rotation;
    doc["unsaved"] = panelUnsaved;  // true: in use now, but a restart goes back to the stored wiring
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

#if defined(ESP32) && defined(GTV_TOUCH_PIN)
// GET /api/inputs?ms=10000 -> samples every touch channel the display does not use and the input-only
// pins, and reports each one's range (a touch lowers a touch value; a touch chip flips a digital pin).
// For finding and checking the pad: call it, then tap or hold the case while it runs. Read-only;
// blocks the device for up to 15 s.
void inputs() {
    if (!allowed()) return;
    uint32_t ms = server.hasArg("ms") ? (uint32_t)server.arg("ms").toInt() : 10000;
    if (ms > 15000) ms = 15000;
    static const uint8_t touchPins[] = {0, 4, 12, 27, 32, 33};
    static const uint8_t inPins[] = {34, 35, 36, 39};
    constexpr size_t nt = sizeof touchPins, ni = sizeof inPins;
    int first[nt], lo[nt], hi[nt];
    int dFirst[ni], dChanges[ni], dLast[ni];
    for (size_t i = 0; i < nt; i++) first[i] = lo[i] = hi[i] = touchRead(touchPins[i]);
    for (size_t i = 0; i < ni; i++) {
        pinMode(inPins[i], INPUT);
        dFirst[i] = dLast[i] = digitalRead(inPins[i]);
        dChanges[i] = 0;
    }
    const uint32_t start = millis();
    while (millis() - start < ms) {
        for (size_t i = 0; i < nt; i++) {
            const int v = touchRead(touchPins[i]);
            if (v < lo[i]) lo[i] = v;
            if (v > hi[i]) hi[i] = v;
        }
        for (size_t i = 0; i < ni; i++) {
            const int v = digitalRead(inPins[i]);
            if (v != dLast[i]) { dChanges[i]++; dLast[i] = v; }
        }
        delay(5);
    }
    JsonDocument doc;
    doc["ms"] = ms;
    doc["pad"] = GTV_TOUCH_PIN;
    for (size_t i = 0; i < nt; i++) {
        JsonObject o = doc["touch" + String(touchPins[i])].to<JsonObject>();
        o["first"] = first[i];
        o["min"] = lo[i];
        o["max"] = hi[i];
    }
    for (size_t i = 0; i < ni; i++) {
        JsonObject o = doc["gpio" + String(inPins[i])].to<JsonObject>();
        o["start"] = dFirst[i];
        o["changes"] = dChanges[i];
    }
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}
#else
// GET /api/inputs?ms=10000 -> samples the GPIOs the panel and backlight do not use, plus A0 on the
// ESP8266, and reports how often each changed. For finding a touch pad or button on a clone: call
// it, then tap or hold the case while it runs. Read-only; blocks the device for up to 15 s.
void inputs() {
    if (!allowed()) return;
    const uint8_t pins[] = {4, 12, 16};
    uint32_t ms = server.hasArg("ms") ? (uint32_t)server.arg("ms").toInt() : 10000;
    if (ms > 15000) ms = 15000;
    const size_t n = sizeof pins;
    int first[n], last[n], changes[n], lowMs[n];
    for (size_t i = 0; i < n; i++) {
        pinMode(pins[i], pins[i] == 16 ? INPUT : INPUT_PULLUP);
    }
    delay(5);
    for (size_t i = 0; i < n; i++) {
        first[i] = last[i] = digitalRead(pins[i]);
        changes[i] = lowMs[i] = 0;
    }
    int aMin = 1024, aMax = -1;
    const uint32_t start = millis();
    uint32_t prev = start;
    while (millis() - start < ms) {
        const uint32_t now = millis();
        for (size_t i = 0; i < n; i++) {
            const int v = digitalRead(pins[i]);
            if (v != last[i]) { changes[i]++; last[i] = v; }
            if (v == LOW) lowMs[i] += now - prev;
        }
        const int a = analogRead(A0);
        if (a < aMin) aMin = a;
        if (a > aMax) aMax = a;
        prev = now;
        delay(5);  // also feeds the watchdog
    }
    JsonDocument doc;
    doc["ms"] = ms;
    for (size_t i = 0; i < n; i++) {
        JsonObject o = doc["gpio" + String(pins[i])].to<JsonObject>();
        o["start"] = first[i];
        o["end"] = last[i];
        o["changes"] = changes[i];
        o["lowMs"] = lowMs[i];
    }
    doc["a0min"] = aMin;
    doc["a0max"] = aMax;
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}
#endif

// Refuses a file built for the other board before anything is written: the same check the update page
// makes in the browser. Returns why, or "" when the file looks right for this board.
String wrongFile(const uint8_t* b, size_t n) {
#if defined(ESP32)
    const char* want = "glucocube-nm-tv-<version>-update.bin";
#else
    const char* want = "glucocube-<version>.bin.gz";
#endif
    if (n < 36) return "";  // too short to tell; the updater checks it
    const bool gz = b[0] == 0x1f && b[1] == 0x8b;
    const bool full = b[0] == 0xff;  // a complete ESP32 image starts with blank flash
    const bool app32 = b[0] == 0xe9 && b[32] == 0x32 && b[33] == 0x54 && b[34] == 0xcd && b[35] == 0xab;
#if defined(ESP32)
    if (app32) return "";
    if (full) return String("This is the complete image for the first install over USB. Use ") + want + ".";
    if (gz || b[0] == 0xe9) return String("This file is for the Smart Weather Clock, not this NM-TV. Use ") + want + ".";
#else
    if (app32 || full) return String("This file is for the NM-TV, not this Smart Weather Clock. Use ") + want + ".";
    if (gz || b[0] == 0xe9) return "";
#endif
    return String("This isn't a GlucoCube firmware file. Use ") + want + ".";
}

bool firstChunk = false;

// Where the update page finds the newest release: latest.json and the update files, on the project
// site (tools/make-release.sh puts them there).
#ifndef GTV_FEED_URL
#define GTV_FEED_URL "https://vortecguy.github.io/glucocube/firmware/"
#endif

void updateUpload() {
    if (!hotspot && settings.adminPassword.length() &&
        !server.authenticate("admin", settings.adminPassword.c_str())) {
        return;  // the final handler answers with the auth request
    }
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        updateOk = false;
        updateError = "";
        // As in the core's own update server: stop UDP users (mDNS, NTP) so the upload has the
        // memory, and offer the whole free space; gzip-compressed images (.bin.gz) are accepted.
#if defined(ESP32)
        const bool started = Update.begin(UPDATE_SIZE_UNKNOWN);  // plain .bin only: no gzip on the ESP32
#else
        WiFiUDP::stopAll();
        const bool started = Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000);
#endif
        if (!started) updateError = "not enough space";
        firstChunk = true;
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (firstChunk) {
            firstChunk = false;
            const String why = wrongFile(up.buf, up.currentSize);
            if (why.length()) {
                updateError = why;
#if defined(ESP32)
                Update.abort();
#else
                Update.end(false);
#endif
            }
        }
        if (updateError.length() == 0 && Update.isRunning()) Update.write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        updateOk = updateError.length() == 0 && Update.end(true);
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        Update.end(false);
    }
}

void updateDone() {
    if (!allowed()) return;
    if (updateOk) {
        server.send(200, "text/plain", "ok");
        restart = true;
        restartAt = millis() + 1500;
    } else {
#if defined(ESP32)
        String why = updateError.length() ? updateError : String(Update.errorString());
#else
        String why = updateError.length() ? updateError : Update.getErrorString();
#endif
        if (why.length() == 0) why = "upload failed";
        server.send(500, "text/plain", why);
    }
}

}  // namespace

void startHotspot() {
    if (hotspot) return;
    hotspot = true;
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(SETUP_SSID);
    dns.start(53, "*", WiFi.softAPIP());
}

void stopHotspot() {
    if (!hotspot) return;
    hotspot = false;
    dns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
}

// Safe to call again: later calls only switch the setup hotspot on.
void begin(bool setupHotspot, std::function<String()> statusJson) {
    static bool started = false;
    status = statusJson;
    if (setupHotspot) startHotspot();
    if (started) return;
    started = true;
    server.on("/", HTTP_GET, [] {
        if (allowed()) server.send_P(200, "text/html", PAGE_SETTINGS);
    });
    server.on("/update", HTTP_GET, [] {
        if (!allowed()) return;
        JsonDocument b;
        b["board"] = GTV_BOARD_NAME;
        b["version"] = GLUCOCUBE_VERSION;
        b["feed"] = GTV_FEED_URL;
#if defined(ESP32)
        b["chip"] = "esp32";
#else
        b["chip"] = "esp8266";
#endif
        String info;
        serializeJson(b, info);
        server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server.send(200, "text/html", "");
        server.sendContent_P(PAGE_UPDATE_A);
        server.sendContent(info);
        server.sendContent_P(PAGE_UPDATE_B);
        server.sendContent("");
    });
    server.on("/update", HTTP_POST, updateDone, updateUpload);
    server.on("/api/settings", HTTP_GET, sendSettings);
    server.on("/api/save", HTTP_POST, save);
    server.on("/api/scan", HTTP_GET, scan);
    server.on("/api/brightness", HTTP_GET, brightness);
    server.on("/api/panel", HTTP_GET, panel);
    server.on("/api/inputs", HTTP_GET, inputs);
    server.on("/api/status", HTTP_GET, [] {
        if (allowed()) server.send(200, "application/json", status ? status() : "{}");
    });
    // Captive portal: phones probe random URLs on a new network; send them all to the settings page.
    server.onNotFound([] {
        if (hotspot) {
            server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
            server.send(302, "text/plain", "");
        } else {
            server.send(404, "text/plain", "Not found");
        }
    });
    server.begin();
}

void loop() {
    if (hotspot) dns.processNextRequest();
    server.handleClient();
}

void setBrightnessHook(std::function<void(int)> hook) { brightnessHook = hook; }

bool restartRequested() { return restart && (int32_t)(millis() - restartAt) >= 0; }

}  // namespace portal
