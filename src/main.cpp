// GlucoCube: Dexcom Share / Nightscout / Gluroo glucose on the ESP8266 "Smart Weather Clock" and the
// ESP32 NM-TV-154.
//
// Start-up: no WiFi settings -> setup hotspot with the settings
// page. Otherwise join WiFi, set the clock over NTP (TLS needs it), then poll Dexcom Share shortly
// after each expected 5-minute reading, and redraw when data, time or view changes.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <time.h>

#if defined(ESP32)
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_system.h>
#else
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <StackThunk.h>
#if defined(MMU_IRAM_HEAP)
#include <umm_malloc/umm_heap_select.h>
#endif
#endif

#include "AutoUpdate.h"
#include "CrashLog.h"
#include "Hotspot.h"
#include "Board.h"
#include "DexcomClient.h"
#include "NightscoutClient.h"
#include "Basal.h"
#include "Treatments.h"
#include "Display.h"
#include "Portal.h"
#include "Schedule.h"
#include "Settings.h"

namespace {

enum class Phase : uint8_t { Setup, Connecting, WaitingForClock, Running };

Phase phase = Phase::Connecting;
ReadingBuffer readings;
TreatmentBuffer treatments;
BasalBuffer basals;
uint32_t lastTreatmentsMs = 0;
bool haveTreatments = false;
uint16_t schedSlots[48];         // scheduled basal per local half hour, u/hr x 100
int deviceIob = 0;               // Gluroo's own IOB (devicestatus), units x 100
bool haveDeviceIob = false;
uint32_t deviceIobMs = 0;        // when it was fetched
int64_t deviceIobEpoch = 0;      // when Gluroo worked it out (UTC seconds; 0 = not given)
bool deviceIobPending = false;   // the last IOB request failed: try it first next time
bool reloadAfterGap = false;     // data is flowing again after a gap: refetch the whole history
size_t repostsDropped = 0;
char bgDevice[33] = "";  // the uploader Nightscout/Gluroo names for the newest reading
constexpr uint32_t DEVICE_IOB_STALE_MS = 10 * 60 * 1000UL;
ScreenState screen;
String ipText;
String line1Text;
dexcom::Result lastResult = dexcom::Result::Ok;  // also holds Nightscout results (same meanings)
bool haveResult = false;
bool credentialsRejected = false;   // stop polling until the settings change, so the account is not locked
uint32_t connectStartedMs = 0;
bool fallbackShown = false;
uint32_t wifiLostMs = 0;        // when WiFi dropped after having been connected (0 = connected)
uint32_t lastWifiRetryMs = 0;
uint16_t wifiRetries = 0;       // since power-on, for /api/status
constexpr uint32_t WIFI_RETRY_MS = 60 * 1000UL;  // while offline, start joining afresh this often
bool lostHotspotOpen = false;   // the setup hotspot was opened because WiFi stayed down
uint32_t nextFetchMs = 0;
uint32_t lastFullFetchMs = 0;
bool dirty = true;
int lastDrawnMinute = -1;
int appliedBrightness = -1;  // what the schedule last set
uint32_t previewUntil = 0;   // a brightness preview from the settings page is showing
constexpr uint32_t PREVIEW_MS = 15 * 1000UL;

#if defined(GTV_AUTO_UPDATE)
autoupdate::Report updateReport;  // the last automatic update check
#endif
bool updateCheckedAtStart = false;
int updateCheckedDay = -1;        // local day of the year of the last daily check

constexpr uint32_t WIFI_FALLBACK_MS = 3 * 60 * 1000UL;  // still offline after this: also open the setup hotspot
constexpr uint32_t FULL_REFRESH_MS = 30 * 60 * 1000UL;  // refill gaps in the 3-hour history
constexpr uint32_t RETRY_MS = 60 * 1000UL;
constexpr int64_t READING_INTERVAL = 5 * 60;
constexpr int64_t READING_DELAY = 20;  // Dexcom publishes a little after the sensor reading

int64_t utcNow() { return (int64_t)time(nullptr); }

// "glucocube-1a2b3c": unique per device (the chip ID, the last 3 bytes of the MAC), so several
// units on one network each answer at their own <name>.local.
String deviceName() {
#if defined(ESP32)
    const uint64_t mac = ESP.getEfuseMac();  // bytes in transmission order, first byte lowest
    const uint32_t id = ((uint32_t)((mac >> 24) & 0xFF) << 16) | ((uint32_t)((mac >> 32) & 0xFF) << 8) |
                        (uint32_t)((mac >> 40) & 0xFF);
#else
    const uint32_t id = ESP.getChipId();
#endif
    char buf[24];
    snprintf(buf, sizeof buf, "glucocube-%06x", (unsigned)id);
    return String(buf);
}
bool clockSet() { return utcNow() > 1700000000; }  // after Nov 2023: NTP has answered

const char* sourceName() { return settings.source == DataSource::Nightscout ? "Nightscout" : "Dexcom"; }

const char* describeResult(dexcom::Result r) {
    return settings.source == DataSource::Nightscout ? nightscout::describe(static_cast<nightscout::Result>(r))
                                                     : dexcom::describe(r);
}

// Nightscout results map one to one onto Dexcom's, so the rest of the loop handles both alike.
bool fetchDeviceIob() {
    int iob = 0;
    int64_t epoch = 0;
    bool found = false;
    if (nightscout::fetchDeviceIob(settings, iob, epoch, found) != nightscout::Result::Ok) return false;
    haveDeviceIob = found;
    deviceIob = iob;
    deviceIobEpoch = epoch;
    deviceIobMs = millis();
    return true;
}

// How old Gluroo's IOB is: from Gluroo's own time on it, so a figure it worked out long ago is not
// taken as current just because it was fetched again. Falls back to the fetch time if it has none.
int64_t deviceIobAgeSeconds() {
    const int64_t sinceFetch = (millis() - deviceIobMs) / 1000;
    if (deviceIobEpoch == 0 || utcNow() < 1000000000) return sinceFetch;
    const int64_t age = utcNow() - deviceIobEpoch;
    return age > sinceFetch ? age : sinceFetch;
}

dexcom::Result fetchNightscout(bool full) {
    // A third TLS connection right after two others sometimes cannot connect (the low-memory network
    // stack is still closing them), so a failed IOB request is retried first, on a fresh start.
    bool iobDone = false;
    if (deviceIobPending && settings.showTreatments && settings.showIob) {
        iobDone = fetchDeviceIob();
        deviceIobPending = !iobDone;
    }
    const int64_t latestBefore = readings.empty() ? 0 : readings.latest().epoch;
    const bool inGap = latestBefore != 0 && utcNow() - latestBefore > 10 * 60;
    nightscout::Result r = nightscout::fetchEntries(settings, full ? (int)MAX_READINGS : 6, readings, bgDevice, sizeof bgDevice);
    if (r != nightscout::Result::Ok) return static_cast<dexcom::Result>(r);
    repostsDropped += readings.dropReposts();  // never let a re-posted old value pass as new
    const bool newReading = !readings.empty() && readings.latest().epoch != latestBefore;
    // Data is flowing again after a gap (the phone came back in range and uploaded its backlog).
    if (full) reloadAfterGap = false;
    else if (newReading && inGap) reloadAfterGap = true;
    // Boluses, carbs, basal and Gluroo's IOB: with each new reading, and at least every 5 minutes.
    if (settings.showTreatments && (full || newReading || !haveTreatments || millis() - lastTreatmentsMs > 5 * 60 * 1000UL)) {
        const nightscout::Result t = nightscout::fetchTreatments(settings, utcNow() - TREATMENT_SECONDS, treatments, basals);
        if (t == nightscout::Result::Ok) {
            haveTreatments = true;
            lastTreatmentsMs = millis();
        }
        if (!iobDone && settings.showIob) deviceIobPending = !fetchDeviceIob();
    }
    return dexcom::Result::Ok;
}

String statusJson() {
    JsonDocument doc;
    doc["version"] = GLUCOCUBE_VERSION;
    doc["board"] = GTV_BOARD_NAME;
    doc["wifi"] = WiFi.status() == WL_CONNECTED ? String("on ") + WiFi.SSID() : String("not connected");
    doc["ip"] = ipText;
    doc["hostname"] = deviceName() + ".local";
    doc["wifiRetries"] = wifiRetries;
    doc["rssi"] = WiFi.RSSI();
    doc["source"] = sourceName();
    doc["dexcom"] = !settings.hasSource() ? "not set up" : haveResult ? describeResult(lastResult) : "starting";
#if defined(GTV_AUTO_UPDATE)
    JsonObject au = doc["autoUpdate"].to<JsonObject>();
    au["enabled"] = settings.autoUpdate;
    if (updateReport.when) {
        au["result"] = autoupdate::describe(updateReport.outcome);
        au["detail"] = updateReport.detail;
        au["latest"] = updateReport.latest;
        au["checkedSecondsAgo"] = utcNow() - updateReport.when;
    }
#endif
    if (settings.source == DataSource::Nightscout) {
        const nightscout::Diag& n = nightscout::lastDiag();
        JsonObject nd = doc["nsLast"].to<JsonObject>();
        nd["step"] = n.step;
        nd["http"] = n.httpStatus;
        nd["items"] = n.items;
        nd["sslError"] = n.sslError;
        nd["heapBefore"] = n.heapBefore;
        nd["maxBlockBefore"] = n.maxBlockBefore;
        nd["tlsBuffer"] = n.tlsBuffer;
        nd["heapDuring"] = n.heapDuring;
        if (n.lowMemory) nd["lowMemory"] = true;
        doc["treatments"] = treatments.size();
        doc["basals"] = basals.size();
        doc["repostsDropped"] = repostsDropped;
        doc["bgDevice"] = bgDevice;
        if (haveTreatments) {
            doc["activeCarbs"] = carbsOnBoard(treatments, utcNow(), settings.carbMinutes, settings.carbPeakMin);
        }
        if (haveDeviceIob) {
            doc["iob"] = deviceIob / 100.0;
            doc["iobAgeSeconds"] = deviceIobAgeSeconds();
            doc["iobFetchedSeconds"] = (millis() - deviceIobMs) / 1000;
        }
    }
    if (!readings.empty()) {
        doc["sgv"] = readings.latest().mgdl;
        doc["readingAgeSeconds"] = utcNow() - readings.latest().epoch;
    }
    doc["brightnessNow"] = appliedBrightness;
    doc["freeHeap"] = ESP.getFreeHeap();
#if defined(MMU_IRAM_HEAP)
    {
        HeapSelectIram iram;  // the second heap, in spare IRAM: BearSSL's buffers go here first
        doc["iramFree"] = ESP.getFreeHeap();
        doc["iramMaxBlock"] = ESP.getMaxFreeBlockSize();
    }
#endif
#if !defined(ESP32)
    doc["wifiSleep"] = (int)WiFi.getSleepMode();
#endif
#if defined(ESP32)
    doc["maxBlock"] = ESP.getMaxAllocHeap();
    doc["resetReason"] = (int)esp_reset_reason();
#else
    doc["maxBlock"] = ESP.getMaxFreeBlockSize();
    doc["resetReason"] = ESP.getResetReason();
    doc["resetInfo"] = ESP.getResetInfo();
#endif
    crashlog::report(doc["lastCrash"].to<JsonObject>());
    const dexcom::Diag& d = dexcom::lastDiag();
    JsonObject dx = doc["dexcomLast"].to<JsonObject>();
    dx["step"] = d.step;
    dx["http"] = d.httpStatus;
    dx["bodyBytes"] = d.bodyBytes;
    dx["sslError"] = d.sslError;
    dx["tlsBuffer"] = d.tlsBuffer;
    dx["heapBefore"] = d.heapBefore;
    dx["maxBlockBefore"] = d.maxBlockBefore;
    doc["uptimeSeconds"] = millis() / 1000;
    String out;
    serializeJson(doc, out);
    return out;
}

void showMessage(ScreenMode mode, const char* title, const char* l1, const char* l2, const char* l3) {
    screen.mode = mode;
    screen.title = title;
    screen.line1 = l1;
    screen.line2 = l2;
    screen.line3 = l3;
    screen.qr = "";
    dirty = true;
}

// A screen for joining the setup hotspot: a QR code a phone's camera reads, then the network name,
// its password and the address to open, for joining by hand. Call after portal::begin(true, ...),
// which makes the password.
void showHotspot(ScreenMode mode, const char* title, const char* firstLine) {
    static char qr[72];  // WIFI:T:WPA;S:GlucoCube-Setup;P:<up to 16, escaped>;;
    static String pw;
    pw = settings.hotspotPassword;
    if (!hotspot::wifiQrText(portal::SETUP_SSID, pw.c_str(), qr, sizeof qr)) qr[0] = '\0';
    showMessage(mode, title, firstLine, pw.c_str(), "then open http://192.168.4.1");
    screen.qr = qr;
}

void startSetup() {
    phase = Phase::Setup;
    portal::begin(true, statusJson);
    showHotspot(ScreenMode::Setup, "Welcome to GlucoCube", "Scan, or join GlucoCube-Setup:");
}

void startWifi() {
    phase = Phase::Connecting;
#if defined(ESP32)
    WiFi.setHostname(deviceName().c_str());  // must come before the mode is set
    WiFi.mode(WIFI_STA);
#else
    WiFi.mode(WIFI_STA);
    WiFi.hostname(deviceName());
#endif
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPassword.c_str());
    connectStartedMs = millis();
    line1Text = String("Joining ") + settings.wifiSsid;
    showMessage(ScreenMode::Connecting, "Connecting", line1Text.c_str(), "", "");
}

// When the next Dexcom reading should be available: 5 minutes after the latest one, plus a little.
uint32_t msUntilNextReading() {
    if (readings.empty() || !clockSet()) return RETRY_MS;
    const int64_t due = readings.latest().epoch + READING_INTERVAL + READING_DELAY;
    return (uint32_t)(readingCheckSeconds(due - utcNow()) * 1000);  // backs off while it is late
}

// Answers at <device name>.local.
void startMdns() {
    MDNS.begin(deviceName().c_str());
    MDNS.addService("http", "tcp", 80);
}

#if !defined(ESP32)
// After a long network outage (many WiFi rejoins) the ESP8266's heap can stay broken up: enough free in
// total, but no block big enough for the full TLS receive buffer, so every fetch falls back to the small
// one and fails against Gluroo's 16 KB records. Nothing frees it short of a restart, so if fetches have
// failed for 10 minutes while the full buffer would not fit, restart (the readings are fetched again).
void restartIfHeapStuck(bool fetchOk) {
    static uint32_t stuckSinceMs = 0;
    static bool stuck = false;
    const uint32_t fullBuffer = 16384 + 325;
    const uint32_t used = settings.source == DataSource::Nightscout ? nightscout::lastDiag().tlsBuffer
                                                                    : dexcom::lastDiag().tlsBuffer;
    const bool lowMemory = settings.source == DataSource::Nightscout && nightscout::lastDiag().lowMemory;
    const bool cramped = lowMemory || (used != 0 && used < fullBuffer);
    if (fetchOk || !cramped || WiFi.status() != WL_CONNECTED) {
        stuck = false;
        return;
    }
    if (!stuck) {
        stuck = true;
        stuckSinceMs = millis();
    } else if (millis() - stuckSinceMs >= 10 * 60 * 1000UL) {
        ESP.restart();
    }
}
#endif

void fetchIfDue() {
    if (credentialsRejected || !settings.hasSource()) return;
    if ((int32_t)(millis() - nextFetchMs) < 0) return;

    const bool full = readings.empty() || millis() - lastFullFetchMs >= FULL_REFRESH_MS || reloadAfterGap;
    const size_t before = readings.size();
    const int64_t latestBefore = readings.empty() ? 0 : readings.latest().epoch;
    display::releaseBuffer();  // gives TLS room for the full 16 KB receive buffer
#if !defined(ESP32)
    // The ESP8266's mDNS responder reads every .local packet on the network the moment it arrives,
    // allocating as it goes, and the core aborts when an allocation there fails. During a TLS fetch the
    // heap is nearly all taken, so it is closed for the few seconds of the fetch (found by the crash
    // log: operator new(544) in MDNSResponder::_readRRAnswer). The IP address keeps working meanwhile.
    MDNS.close();
#endif
    const dexcom::Result r = settings.source == DataSource::Nightscout ? fetchNightscout(full)
                             : full ? dexcom::fetch(settings, 180, 40, readings)
                                    : dexcom::fetch(settings, 15, 3, readings);
#if !defined(ESP32)
    startMdns();
#endif
    dirty = true;  // redraw (and take the drawing buffer back)
    lastResult = r;
#if !defined(ESP32)
    restartIfHeapStuck(r == dexcom::Result::Ok);
#endif
    haveResult = true;

    if (r == dexcom::Result::Ok) {
        if (full) lastFullFetchMs = millis();
        readings.dropOlderThan(utcNow() - HISTORY_SECONDS - 60);
        if (readings.size() != before || (!readings.empty() && readings.latest().epoch != latestBefore)) dirty = true;
        nextFetchMs = millis() + msUntilNextReading();
        if (readings.empty()) {
            showMessage(ScreenMode::Waiting, "No recent readings",
                        settings.source == DataSource::Nightscout ? "Nightscout has no data from" : "Dexcom has no data from",
                        "the last 3 hours.",
                        ipText.c_str());
            nextFetchMs = millis() + RETRY_MS;
        } else {
            screen.mode = ScreenMode::Glucose;
        }
    } else if (r == dexcom::Result::BadCredentials) {
        credentialsRejected = true;
        if (settings.source == DataSource::Nightscout) {
            showMessage(ScreenMode::Error, "Nightscout token rejected", "Check the URL and", "token in settings:",
                        ipText.c_str());
        } else {
            showMessage(ScreenMode::Error, "Dexcom login failed", "Check the username and", "password in settings:",
                        ipText.c_str());
        }
    } else {
        // Keep showing the last readings; they turn gray when they get old.
        nextFetchMs = millis() + RETRY_MS;
        if (readings.empty()) {
            showMessage(ScreenMode::Waiting, settings.source == DataSource::Nightscout ? "Waiting for Nightscout" : "Waiting for Dexcom",
                        describeResult(r), "Retrying every minute",
                        ipText.c_str());
        }
    }
}

#if defined(GTV_AUTO_UPDATE)
// Automatic updates (off unless turned on in settings): once at start-up, and daily at the hour set (none if -1).
void showUpdateProgress(const char* version, int percent) {
    static String to, pct;
    to = String("to v") + version;
    pct = String("Downloading ") + percent + "%";
    showMessage(ScreenMode::Waiting, "Updating GlucoCube", to.c_str(), pct.c_str(), "Don't unplug it");
    dirty = false;
    display::show(screen);
}

void autoUpdateIfDue() {
    if (!settings.autoUpdate || !clockSet() || portal::restartPending()) return;
    time_t t = (time_t)utcNow();
    struct tm local;
    localtime_r(&t, &local);
    const bool atStart = !updateCheckedAtStart;
    const bool inHour = settings.updateHour >= 0 && local.tm_hour == settings.updateHour;
    const bool daily = inHour && local.tm_yday != updateCheckedDay;
    if (!atStart && !daily) return;
    updateCheckedAtStart = true;
    if (inHour) updateCheckedDay = local.tm_yday;

    const ScreenMode modeBefore = screen.mode;
    const char *title = screen.title, *l1 = screen.line1, *l2 = screen.line2, *l3 = screen.line3;
    display::releaseBuffer();
    const autoupdate::Outcome o = autoupdate::run(showUpdateProgress, updateReport);
    if (o == autoupdate::Outcome::Installed) {
        static String l;
        l = String("v") + updateReport.latest + " installed";
        showMessage(ScreenMode::Waiting, "GlucoCube updated", l.c_str(), "Restarting...", "");
        dirty = false;
        display::show(screen);
        delay(1500);
        ESP.restart();
    }
    // Nothing changed: put back what was showing.
    if (screen.mode != modeBefore || screen.title != title) {
        if (modeBefore == ScreenMode::Glucose) {
            screen.mode = ScreenMode::Glucose;
        } else {
            showMessage(modeBefore, title, l1, l2, l3);
        }
    }
    dirty = true;
}
#endif

// The WiFi stack can stop trying on its own (seen after a router blocked and then unblocked a clock),
// so start joining afresh every minute while offline. Not while a phone is on the setup hotspot:
// joining would interrupt it.
void retryWifi(uint32_t downSinceMs) {
    if (millis() - downSinceMs < WIFI_RETRY_MS || millis() - lastWifiRetryMs < WIFI_RETRY_MS) return;
    if (WiFi.softAPgetStationNum() > 0) return;
    lastWifiRetryMs = millis();
    wifiRetries++;
    WiFi.disconnect();
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPassword.c_str());
}

// After start-up: if WiFi stays down for WIFI_FALLBACK_MS, open the setup hotspot (while still
// retrying the saved network), so a changed router or password can be fixed from a phone. Returns
// true while WiFi is up.
bool watchWifi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (wifiLostMs != 0) {
            wifiLostMs = 0;
            ipText = String("http://") + WiFi.localIP().toString();  // the router may hand out a new address
            line1Text = String("Connected to ") + settings.wifiSsid;
            if (lostHotspotOpen) {
                lostHotspotOpen = false;
                portal::stopHotspot();
                if (!readings.empty()) {
                    screen.mode = ScreenMode::Glucose;
                    dirty = true;
                } else {
                    showMessage(ScreenMode::Waiting, "WiFi is back", line1Text.c_str(), "Settings at", ipText.c_str());
                }
                nextFetchMs = millis();
            }
        }
        return true;
    }
    if (wifiLostMs == 0) wifiLostMs = millis() | 1;
    retryWifi(wifiLostMs);
    if (!lostHotspotOpen && millis() - wifiLostMs > WIFI_FALLBACK_MS) {
        lostHotspotOpen = true;
        portal::begin(true, statusJson);
        line1Text = String("Lost ") + settings.wifiSsid;
        showHotspot(ScreenMode::Error, "WiFi lost: fix it here", "Scan, or join GlucoCube-Setup:");
    }
    return false;
}

void onConnected() {
    portal::stopHotspot();  // in case the fallback hotspot was opened while WiFi was down
    ipText = String("http://") + WiFi.localIP().toString();
    startMdns();
    portal::begin(false, statusJson);
#if defined(ESP32)
    configTzTime(settings.timezone.c_str(), "pool.ntp.org", "time.nist.gov");
#else
    configTime(settings.timezone.c_str(), "pool.ntp.org", "time.nist.gov");
#endif
    phase = Phase::WaitingForClock;
    line1Text = String("Connected to ") + settings.wifiSsid;
    showMessage(ScreenMode::Waiting, "Setting the clock", line1Text.c_str(), "Settings at", ipText.c_str());
}

void updateClockFields() {
    screen.now = utcNow();
    screen.clockValid = clockSet();
    if (screen.clockValid) {
        time_t t = (time_t)screen.now;
        struct tm local;
        localtime_r(&t, &local);
        screen.hour = local.tm_hour;
        screen.minute = local.tm_min;
        // Local minus UTC, for the basal schedule (which is in local time).
        int32_t off = local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec - (int32_t)(screen.now % 86400);
        if (off > 14 * 3600) off -= 86400;
        if (off < -12 * 3600) off += 86400;
        screen.utcOffset = off;
    }
    screen.haveDeviceIob = haveDeviceIob;
    screen.deviceIobCenti = deviceIob;
    screen.iobStale = haveDeviceIob && deviceIobAgeSeconds() > DEVICE_IOB_STALE_MS / 1000;
}

uint8_t scheduledBrightness() {
    if (*screen.qr) return settings.brightness < 50 ? 50 : settings.brightness;  // keep a code readable
    if (settings.nightDim && screen.clockValid &&
        inDailyWindow(screen.hour * 60 + screen.minute, settings.nightStart, settings.nightEnd)) {
        return settings.nightBrightness;
    }
    return settings.brightness;
}

void applyBrightnessSchedule() {
    if (previewUntil != 0) {
        if ((int32_t)(millis() - previewUntil) < 0) return;
        previewUntil = 0;
        appliedBrightness = -1;  // preview over: put the scheduled level back
    }
    const int target = scheduledBrightness();
    if (target != appliedBrightness) {
        appliedBrightness = target;
        display::setBrightness((uint8_t)target);
    }
}

void onBrightnessChanged(int previewLevel) {
    if (previewLevel >= 0) {
        display::setBrightness((uint8_t)previewLevel);
        previewUntil = millis() + PREVIEW_MS;
    } else {
        previewUntil = 0;
        appliedBrightness = -1;
        applyBrightnessSchedule();
    }
}

#if defined(GTV_TOUCH_PIN)
// The case's touch pad: a tap switches between the normal screen and the large value; a hold of 2 s
// switches to the large carbs and IOB view (and back). touchRead() drops when a finger is on the pad;
// the resting level is tracked slowly, so humidity and temperature drift do not count as touches.
namespace touch {
constexpr uint32_t SAMPLE_MS = 20;
constexpr uint32_t HOLD_MS = 2000;
float rest = 0;
bool down = false;
uint8_t streak = 0;
uint32_t downAt = 0, lastSample = 0;
bool holdFired = false;

void switchView(View v) {
    screen.view = v;
    dirty = true;
}

void poll() {
    if (millis() - lastSample < SAMPLE_MS) return;
    lastSample = millis();
    const int v = touchRead(GTV_TOUCH_PIN);
    if (v <= 0) return;
    if (rest == 0) rest = v;
    const bool pressed = v < rest * 0.85f;
    const bool released = v > rest * 0.92f;
    if (!down) {
        rest += (v - rest) * 0.01f;
        streak = pressed ? streak + 1 : 0;
        if (streak >= 3) {  // 60 ms: not a glitch
            down = true;
            downAt = millis();
            holdFired = false;
        }
        return;
    }
    if (!holdFired && millis() - downAt >= HOLD_MS) {
        holdFired = true;
        switchView(screen.view == View::LargeOnBoard ? View::ValueAndGraph : View::LargeOnBoard);
    }
    if (released) {
        down = false;
        streak = 0;
        if (!holdFired) switchView(screen.view == View::ValueAndGraph ? View::LargeValue : View::ValueAndGraph);
    }
}
}  // namespace touch
#endif

}  // namespace

void setup() {
    Serial.begin(115200);
#if !defined(ESP32)
    // BearSSL's own 6 KB stack, taken now while the heap is in one piece and kept: otherwise every
    // fetch takes and frees it, which splits the heap, and the core aborts when it can't get it.
    stack_thunk_add_ref();
    // The default modem sleep wakes the radio only at the router's beacons, so replies to the web page
    // and TCP acknowledgements wait, and their buffers stay in the heap longer. The clock runs on USB.
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
#endif
    WiFi.persistent(false);  // the ESP32 would keep its own copy of the WiFi password in flash
    settings.load();
    display::begin(settings.panel);

    screen.readings = &readings;
    screen.treatments = settings.source == DataSource::Nightscout && settings.showTreatments ? &treatments : nullptr;
    screen.basals = &basals;
    screen.carbMinutes = settings.carbMinutes;
    screen.carbPeakMin = settings.carbPeakMin;
    screen.isf = settings.isf;
    screen.carbRatio = settings.carbRatio;
    screen.schedCenti = parseBasalSchedule(settings.basalSchedule.c_str(), schedSlots) ? schedSlots : nullptr;
    screen.forecast = settings.forecast;
    screen.showCarbs = settings.showCarbs;
    screen.showIob = settings.showIob;
    screen.staleMinutes = settings.staleMinutes;
    screen.limits = settings.limits;
    screen.units = settings.units;
    screen.use24h = settings.use24h;
    updateClockFields();
    applyBrightnessSchedule();
    portal::setBrightnessHook(onBrightnessChanged);

    // Holding the pad while powering on opens setup, for moving the device to a new network.
    if (!settings.hasWifi()) {
        startSetup();
    } else {
        startWifi();
    }
    display::show(screen);
}

void loop() {
    crashlog::setActivity("web");
    portal::loop();
    crashlog::setActivity("loop");
#if defined(GTV_TOUCH_PIN)
    touch::poll();
#endif
    if (portal::restartRequested()) {
        delay(200);
        if (portal::eraseRequested()) Settings::eraseAll();
        ESP.restart();
    }

    switch (phase) {
        case Phase::Setup:
            break;
        case Phase::Connecting:
            if (WiFi.status() == WL_CONNECTED) {
                onConnected();
                break;
            }
            retryWifi(connectStartedMs);
            if (!fallbackShown && millis() - connectStartedMs > WIFI_FALLBACK_MS) {
                fallbackShown = true;
                // Keep trying the saved network, and open the hotspot so the settings can be fixed.
                portal::begin(true, statusJson);
                showHotspot(ScreenMode::Error, "Can't join WiFi: fix it here", "Scan, or join GlucoCube-Setup:");
            }
            break;
        case Phase::WaitingForClock:
            if (!watchWifi()) break;
            if (clockSet()) {
                phase = Phase::Running;
                nextFetchMs = millis();
                if (!settings.hasSource()) {
                    showMessage(ScreenMode::Error, "Glucose source not set up", "Enter Dexcom or Nightscout", "in settings:",
                                ipText.c_str());
                } else {
                    showMessage(ScreenMode::Waiting,
                                settings.source == DataSource::Nightscout ? "Waiting for Nightscout" : "Waiting for Dexcom",
                                line1Text.c_str(), "Settings at", ipText.c_str());
                }
            }
            break;
        case Phase::Running:
            if (watchWifi()) {  // no fetches while offline: they would only time out
#if defined(GTV_AUTO_UPDATE)
                autoUpdateIfDue();
#endif
                fetchIfDue();
            }
            break;
    }
#if !defined(ESP32)
    MDNS.update();
#endif

    static bool testWasActive = false;
    const bool testNow = display::testActive();
    if (testWasActive && !testNow) dirty = true;  // a display test pattern just expired
    testWasActive = testNow;

    updateClockFields();
    applyBrightnessSchedule();
    if (screen.clockValid && screen.minute != lastDrawnMinute) {
        lastDrawnMinute = screen.minute;
        dirty = true;
    }
    if (dirty) {
        dirty = false;
        crashlog::setActivity("render");
        display::show(screen);
    }
    delay(5);
}
