#include "Portal.h"

#include "AutoUpdate.h"
#include "Basal.h"
#include "NightscoutParse.h"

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
#include "FirmwareFile.h"
#include "Hotspot.h"
#include "PortalHtml.h"
#include "Schedule.h"
#include "Settings.h"
#include "WebGuard.h"

namespace portal {
namespace {

WebServerT server(80);
DNSServer dns;
bool hotspot = false;
bool restart = false;
bool erase = false;            // erase every setting before the restart
uint32_t restartAt = 0;
bool updateOk = false;
bool uploadAccepted = false;   // decided when an upload starts, so a refusal never drops part of one
uint32_t wrongPasswordMs = 0;  // when the last wrong settings password arrived (0 = none)
uint8_t wrongPasswords = 0;    // wrong ones in a row; forgotten after a quiet spell
constexpr uint32_t WRONG_PASSWORD_FORGET_MS = 10 * 60 * 1000UL;
bool panelUnsaved = false;  // a panel test changed the wiring in use without saving it
String updateError;
std::function<String()> status;
std::function<void(int)> brightnessHook;

// A header of this request, or "" when it has none. Check the length: the web server empties a
// collected header between requests but can keep the previous request's characters.
String requestHeader(const char* name) {
    const String& v = server.header(name);
    return v.length() ? v : String();
}

String deviceHostname() {
#if defined(ESP32)
    const char* n = WiFi.getHostname();
    return n ? String(n) : String();
#else
    return WiFi.hostname();
#endif
}

// Was the request sent to this device by its address or name? A web page using DNS rebinding sends
// its own site's name, and is turned away here.
bool addressedToUs() {
    const String host = requestHeader("Host");
    const String name = deviceHostname();
    return webguard::hostIsDevice(host.c_str(), WiFi.localIP().toString().c_str(), name.c_str()) ||
           (hotspot && webguard::hostIsDevice(host.c_str(), WiFi.softAPIP().toString().c_str(), name.c_str()));
}

// Did it come from GlucoCube's own page (or a script)? Stops other web pages, open in a browser on
// the same network, from sending settings or firmware.
bool fromOwnPage() {
    return webguard::originIsOwnPage(requestHeader("Origin").c_str(), requestHeader("Host").c_str());
}

// The right password also clears the count, so earlier typing mistakes cost nothing more.
bool passwordAccepted() {
    if (!server.authenticate("admin", settings.adminPassword.c_str())) return false;
    wrongPasswordMs = 0;
    wrongPasswords = 0;
    return true;
}

// Slows down guessing: no password is checked for a while after a wrong one, longer after several.
bool waitingAfterWrongPassword() {
    if (wrongPasswordMs == 0) return false;
    const uint32_t since = millis() - wrongPasswordMs;
    if (since >= WRONG_PASSWORD_FORGET_MS) {
        wrongPasswordMs = 0;
        wrongPasswords = 0;
        return false;
    }
    return since < webguard::wrongPasswordWaitMs(wrongPasswords);
}

// Every page and API call goes through here. The optional settings password protects everything once
// the device is on the home network; the setup hotspot has its own WiFi password.
bool allowed() {
    if (!addressedToUs()) {
        if (hotspot) {  // a phone's captive-portal check: send it to the settings page
            server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
            server.send(302, "text/plain", F(""));
        } else {
            server.send(403, "text/plain", F("Open GlucoCube by its IP address or .local name."));
        }
        return false;
    }
    if (!fromOwnPage()) {
        server.send(403, "text/plain", F("Refused: the request came from another web page."));
        return false;
    }
    if (hotspot || settings.adminPassword.length() == 0) return true;
    if (waitingAfterWrongPassword()) {
        server.send(429, "text/plain", F("Wrong password. Wait a moment and try again."));
        return false;
    }
    if (passwordAccepted()) return true;
    if (server.hasHeader("Authorization")) {
        wrongPasswordMs = millis() | 1;
        if (wrongPasswords < 255) wrongPasswords++;
    }
    server.requestAuthentication(BASIC_AUTH, "GlucoCube");
    return false;
}

// Pages must not be shown inside another site's page, where it could steer clicks on them.
void pageHeaders() {
    server.sendHeader(F("X-Frame-Options"), F("DENY"));
    server.sendHeader(F("Content-Security-Policy"), F("frame-ancestors 'none'"));
    server.sendHeader(F("X-Content-Type-Options"), F("nosniff"));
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
    doc["showac"] = settings.showCarbs ? 1 : 0;
    doc["showiob"] = settings.showIob ? 1 : 0;
    doc["autoupd"] = settings.autoUpdate ? 1 : 0;
    doc["updhour"] = settings.updateHour;
#if defined(GTV_AUTO_UPDATE)
    doc["autoupdOk"] = true;  // the clock (ESP8266) has no automatic updates yet
#endif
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
        server.send(400, "text/plain", F("Enter the WiFi network name."));
        return;
    }
    // A saved WiFi password is only ever tried on the network it was entered for.
    if (server.arg("wifipw").length()) {
        if (server.arg("wifipw").length() > webguard::WIFI_PASSWORD_MAX) {
            server.send(400, "text/plain", F("The WiFi password is too long (64 characters at most)."));
            return;
        }
        s.wifiPassword = server.arg("wifipw");
    } else if (s.wifiSsid != settings.wifiSsid) {
        s.wifiPassword = "";
    }
    s.dexcomUsername = server.arg("dexuser");
    s.dexcomUsername.trim();
    if (server.arg("dexpw").length()) {
        s.dexcomPassword = server.arg("dexpw");
    } else if (s.dexcomUsername != settings.dexcomUsername) {
        s.dexcomPassword = "";  // a saved password is only ever sent with the account it was entered for
    }
    s.region = intArg("region", 0) == 1 ? DexcomRegion::OutsideUS : DexcomRegion::US;
    s.source = intArg("src", 0) == 1 ? DataSource::Nightscout : DataSource::Dexcom;
    s.nsUrl = server.arg("nsurl");
    s.nsUrl.trim();
    // A token pasted as part of the address moves to the token setting: the address is shown on the
    // settings page, a token never is.
    String newToken = server.arg("nstoken");
    newToken.trim();
    if (newToken.length() == 0) {
        char fromUrl[202];  // one more than a token may have, so one that is too long is refused below
        nightscout::tokenFromUrl(s.nsUrl.c_str(), fromUrl, sizeof fromUrl);
        newToken = fromUrl;
    }
    s.nsUrl = s.nsUrl.substring(0, nightscout::urlLengthWithoutQuery(s.nsUrl.c_str()));
    // Likewise a token is only ever sent to the site it was entered for.
    if (s.nsUrl != settings.nsUrl) s.nsToken = "";
    if (newToken.length()) {
        if (!nightscout::tokenValid(newToken.c_str())) {
            server.send(400, "text/plain", F("The token has characters a token can't have (such as spaces), or is too long."));
            return;
        }
        s.nsToken = newToken;
    }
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
            server.send(400, "text/plain", F("Scheduled basal: use time=rate pairs, e.g. 0:00=1.0,8:00=1.2"));
            return;
        }
        s.basalSchedule = sched;
    }
    s.forecast = intArg("forecast", s.forecast ? 1 : 0) == 1;
    s.showCarbs = intArg("showac", s.showCarbs ? 1 : 0) == 1;
    s.showIob = intArg("showiob", s.showIob ? 1 : 0) == 1;
    s.autoUpdate = intArg("autoupd", s.autoUpdate ? 1 : 0) == 1;
    if (server.hasArg("updhour") && server.arg("updhour").length()) s.updateHour = constrain(intArg("updhour", 12), -1, 23);
    if (server.hasArg("stale") && server.arg("stale").length()) s.staleMinutes = constrain(intArg("stale", 15), 6, 60);
    if (s.source == DataSource::Nightscout && s.nsUrl.length() == 0) {
        server.send(400, "text/plain", F("Enter the Nightscout, Nocturne or Gluroo URL."));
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
        server.send(400, "text/plain", F("Limits must go up: urgent low < low < high < urgent high."));
        return;
    }
    s.limits = l;
    if (server.arg("appw").length()) {
        if (!hotspot::passwordValid(server.arg("appw").c_str())) {
            server.send(400, "text/plain", F("The setup hotspot password needs 8 to 16 plain characters."));
            return;
        }
        s.hotspotPassword = server.arg("appw");
    }
    if (server.arg("adminclear") == "1") {
        s.adminPassword = "";
    } else if (server.arg("adminpw").length()) {
        if (!webguard::plainText(server.arg("adminpw").c_str(), webguard::ADMIN_PASSWORD_MIN, webguard::ADMIN_PASSWORD_MAX)) {
            server.send(400, "text/plain", F("The settings password needs 8 to 64 plain characters (letters, digits, spaces, punctuation)."));
            return;
        }
        s.adminPassword = server.arg("adminpw");
    }
    settings = s;
    settings.save();
    server.send(200, "text/plain", F("saved"));
    restart = true;
    restartAt = millis() + 1500;
}

// POST /api/brightness?preview=40            -> show 40% now (not saved)
// POST /api/brightness?bright=..&ndim=..&nstart=..&nend=..&nbright=..&save=1 -> store and apply now,
// without a restart. Any subset of the fields may be sent.
void brightness() {
    if (!allowed()) return;
    if (server.hasArg("preview")) {
        const int level = constrain(server.arg("preview").toInt(), 0, 100);
        if (brightnessHook) brightnessHook(level);
        server.send(200, "text/plain", F("preview"));
        return;
    }
    if (server.hasArg("bright")) settings.brightness = constrain(server.arg("bright").toInt(), 5, 100);
    if (server.hasArg("ndim")) settings.nightDim = server.arg("ndim") == "1";
    if (server.hasArg("nstart")) settings.nightStart = parseClockMinutes(server.arg("nstart").c_str(), settings.nightStart);
    if (server.hasArg("nend")) settings.nightEnd = parseClockMinutes(server.arg("nend").c_str(), settings.nightEnd);
    if (server.hasArg("nbright")) settings.nightBrightness = constrain(server.arg("nbright").toInt(), 0, 100);
    if (server.arg("save") == "1") settings.save();
    if (brightnessHook) brightnessHook(-1);
    server.send(200, "text/plain", F("saved"));
}

// POST /api/reset?confirm=erase -> forget every setting (WiFi, passwords, tokens) and restart in setup mode.
void factoryReset() {
    if (!allowed()) return;
    if (server.arg("confirm") != "erase") {
        server.send(400, "text/plain", F("Add confirm=erase."));
        return;
    }
    server.send(200, "text/plain", F("erased"));
    erase = true;
    restart = true;
    restartAt = millis() + 1500;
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
// POST /api/panel?mode=3&hz=20000000... -> try it now and draw a numbered test pattern (label=)
//                 &save=1               -> also keep it across restarts
// Parameters: sclk mosi cs dc rst (GPIO, -1 = none), mode (0/3), hz, inv (0/1), rot (0-3), hold (ms).
void panel() {
    if (!allowed()) return;
    if (server.method() == HTTP_GET && server.args() > 0) {
        server.send(405, "text/plain", F("Use POST to change the panel, e.g. curl -X POST \"http://<address>/api/panel?rot=0&save=1\""));
        return;
    }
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
        server.send(400, "text/plain", F("Not allowed: pins must be safe GPIOs, distinct, mode 0 or 3."));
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
// POST /api/inputs?ms=10000 -> samples every touch channel the display does not use and the input-only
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
// POST /api/inputs?ms=10000 -> samples the GPIOs the panel and backlight do not use, plus A0 on the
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
        const PanelConfig& p = settings.panel;
        const int8_t pin = pins[i];
        if (pin == p.sclk || pin == p.mosi || pin == p.cs || pin == p.dc || pin == p.rst) continue;  // in use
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

bool firstChunk = false;

void updateUpload() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        updateOk = false;
        uploadAccepted = addressedToUs() && fromOwnPage() &&
                         (hotspot || settings.adminPassword.length() == 0 ||
                          (!waitingAfterWrongPassword() && passwordAccepted()));
    }
    if (!uploadAccepted) return;  // the final handler answers
    if (up.status == UPLOAD_FILE_START) {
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
            const String why = firmware::problem(up.buf, up.currentSize);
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
        updateOk = false;
        server.send(200, "text/plain", F("ok"));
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
    // Made here, with the radio on, when the chip's random numbers are at their best.
    if (!hotspot::passwordValid(settings.hotspotPassword.c_str())) {
        char own[hotspot::PASSWORD_LENGTH + 1];
#if defined(ESP32)
        hotspot::makePassword(own, [] { return (uint8_t)esp_random(); });
#else
        hotspot::makePassword(own, [] { return (uint8_t)ESP.random(); });
#endif
        settings.hotspotPassword = own;
        // Add it to what is stored: the settings in use may hold an unsaved panel test or brightness.
        Settings stored;
        stored.load();
        stored.hotspotPassword = own;
        stored.save();
    }
    WiFi.softAP(SETUP_SSID, settings.hotspotPassword.c_str());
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
        if (!allowed()) return;
        pageHeaders();
        server.send_P(200, "text/html", PAGE_SETTINGS);
    });
    server.on("/update", HTTP_GET, [] {
        if (!allowed()) return;
        pageHeaders();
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
        server.send(200, "text/html", F(""));
        server.sendContent_P(PAGE_UPDATE_A);
        server.sendContent(info);
        server.sendContent_P(PAGE_UPDATE_B);
        server.sendContent("");
    });
    server.on("/update", HTTP_POST, updateDone, updateUpload);
    server.on("/api/settings", HTTP_GET, sendSettings);
    server.on("/api/save", HTTP_POST, save);
    server.on("/api/reset", HTTP_POST, factoryReset);
    server.on("/api/scan", HTTP_GET, scan);
    server.on("/api/brightness", HTTP_POST, brightness);
    server.on("/api/panel", HTTP_GET, panel);
    server.on("/api/panel", HTTP_POST, panel);
    server.on("/api/inputs", HTTP_POST, inputs);
    server.on("/api/status", HTTP_GET, [] {
        if (allowed()) server.send(200, "application/json", status ? status() : "{}");
    });
    // Captive portal: phones probe random URLs on a new network; send them all to the settings page.
    server.onNotFound([] {
        if (hotspot) {
            server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
            server.send(302, "text/plain", F(""));
        } else {
            server.send(404, "text/plain", F("Not found"));
        }
    });
#if defined(ESP32)
    static const char* headers[] = {"Host", "Origin"};
    server.collectHeaders(headers, 2);
#else
    server.collectHeaders("Host", "Origin");
#endif
    server.begin();
}

void loop() {
    if (hotspot) dns.processNextRequest();
    server.handleClient();
}

void setBrightnessHook(std::function<void(int)> hook) { brightnessHook = hook; }

bool restartRequested() { return restart && (int32_t)(millis() - restartAt) >= 0; }
bool restartPending() { return restart; }
bool eraseRequested() { return erase; }

}  // namespace portal
