// Host tests for the glucose model and the Dexcom Share parser: make -C test/host test
#include <string>
#include <cstdio>
#include <cstring>

#include "Basal.h"
#include "DexcomParse.h"
#include "Forecast.h"
#include "Glucose.h"
#include "NightscoutParse.h"
#include "Treatments.h"
#include "Schedule.h"
#include "WebGuard.h"
#include "Hotspot.h"

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
            failures++;                                                \
        }                                                              \
    } while (0)

static void testDates() {
    CHECK(parseDexcomDate("Date(1703182152000)") == 1703182152);
    CHECK(parseDexcomDate("/Date(1703182152000-0500)/") == 1703182152);
    CHECK(parseDexcomDate("Date()") == 0);
    CHECK(parseDexcomDate("nonsense") == 0);
    CHECK(parseDexcomDate(nullptr) == 0);
}

static void testTrends() {
    CHECK(trendFromName("Flat") == Trend::Flat);
    CHECK(trendFromName("DoubleDown") == Trend::DoubleDown);
    CHECK(trendFromName("Sideways") == Trend::None);
    CHECK(trendFromNumber(4) == Trend::Flat);
    CHECK(trendFromNumber(42) == Trend::None);
}

static void testLevelsAndFormat() {
    Limits l;
    CHECK(levelOf(50, l) == Level::UrgentLow);
    CHECK(levelOf(55, l) == Level::UrgentLow);
    CHECK(levelOf(69, l) == Level::Low);
    CHECK(levelOf(70, l) == Level::InRange);
    CHECK(levelOf(180, l) == Level::InRange);
    CHECK(levelOf(181, l) == Level::High);
    CHECK(levelOf(250, l) == Level::UrgentHigh);
    char b[8];
    formatGlucose(123, Units::MgDl, b, sizeof b);
    CHECK(strcmp(b, "123") == 0);
    formatGlucose(100, Units::MmolL, b, sizeof b);
    CHECK(strcmp(b, "5.6") == 0);
    formatGlucose(39, Units::MgDl, b, sizeof b);
    CHECK(strcmp(b, "LOW") == 0);
    formatGlucose(401, Units::MmolL, b, sizeof b);
    CHECK(strcmp(b, "HIGH") == 0);
}

static void testBuffer() {
    ReadingBuffer rb;
    const int n = (int)MAX_READINGS + 10;
    for (int i = 0; i < n; i++) rb.add({1000 + i * 300, (int16_t)(100 + i), Trend::Flat});
    CHECK(rb.size() == MAX_READINGS);
    CHECK(rb[0].epoch == 1000 + 10 * 300);
    CHECK(rb.latest().mgdl == 100 + n - 1);
    // Out-of-order and duplicate readings.
    ReadingBuffer b2;
    CHECK(b2.add({600, 120, Trend::Flat}));
    CHECK(b2.add({0, 100, Trend::Flat}));
    CHECK(b2.add({300, 110, Trend::Flat}));
    CHECK(!b2.add({300, 111, Trend::Flat}));
    CHECK(b2.size() == 3 && b2[1].mgdl == 111 && b2[0].epoch == 0 && b2[2].epoch == 600);
    b2.dropOlderThan(300);
    CHECK(b2.size() == 2 && b2[0].epoch == 300);

    char d[10];
    CHECK(formatDelta(b2, Units::MgDl, d, sizeof d) && strcmp(d, "+9") == 0);
    ReadingBuffer gap;
    gap.add({0, 100, Trend::Flat});
    gap.add({900, 130, Trend::Flat});
    CHECK(!formatDelta(gap, Units::MgDl, d, sizeof d));
    ReadingBuffer mm;
    mm.add({0, 100, Trend::Flat});
    mm.add({300, 94, Trend::Flat});
    CHECK(formatDelta(mm, Units::MmolL, d, sizeof d) && strcmp(d, "-0.3") == 0);
}

static void testDexcomParsing() {
    char id[40];
    CHECK(dexcom::parseId("\"1234abcd-12ab-34cd-56ef-1234567890ab\"", id, sizeof id));
    CHECK(strcmp(id, "1234abcd-12ab-34cd-56ef-1234567890ab") == 0);
    CHECK(!dexcom::parseId("\"00000000-0000-0000-0000-000000000000\"", id, sizeof id));
    CHECK(!dexcom::parseId("{\"Code\":\"x\"}", id, sizeof id));

    CHECK(dexcom::parseError("{\"Code\":\"SessionIdNotFound\",\"Message\":\"m\"}") ==
          dexcom::ErrorKind::SessionExpired);
    CHECK(dexcom::parseError("{\"Code\":\"AccountPasswordInvalid\"}") == dexcom::ErrorKind::BadCredentials);
    CHECK(dexcom::parseError("{\"Code\":\"SSO_AuthenticateAccountNotFound\"}") ==
          dexcom::ErrorKind::BadCredentials);
    CHECK(dexcom::parseError("<html>") == dexcom::ErrorKind::Other);

    const char* body =
        "[{\"WT\":\"Date(1703182452000)\",\"ST\":\"Date(1703182452000)\",\"DT\":\"Date(1703182452000-0500)\","
        "\"Value\":131,\"Trend\":\"FortyFiveUp\"},"
        "{\"WT\":\"Date(1703182152000)\",\"Value\":120,\"Trend\":4},"
        "{\"WT\":\"bad\",\"Value\":99,\"Trend\":\"Flat\"}]";
    ReadingBuffer rb;
    CHECK(dexcom::parseReadings(body, rb) == 2);
    CHECK(rb.size() == 2);
    CHECK(rb[0].epoch == 1703182152 && rb[0].mgdl == 120 && rb[0].trend == Trend::Flat);
    CHECK(rb.latest().mgdl == 131 && rb.latest().trend == Trend::FortyFiveUp);
    CHECK(dexcom::parseReadings("{\"Code\":\"x\"}", rb) == -1);
    CHECK(dexcom::parseReadings("[]", rb) == 0);
    // A reading stamped well ahead of the clock is dropped; one within 5 minutes is kept.
    ReadingBuffer fb;
    CHECK(dexcom::parseReadings(body, fb, 1703182452 - 301) == 1);  // the 131 is 5 min 1 s ahead
    CHECK(fb.size() == 1 && fb.latest().mgdl == 120);
    ReadingBuffer fb2;
    CHECK(dexcom::parseReadings(body, fb2, 1703182452 - 300) == 2);
    CHECK(fromTheFuture(1000 + 301, 1000) && !fromTheFuture(1000 + 300, 1000) && !fromTheFuture(999999, 0));
}

static void testNightWindow() {
    // 22:00-06:00 wraps midnight
    CHECK(inDailyWindow(22 * 60, 22 * 60, 6 * 60));
    CHECK(inDailyWindow(23 * 60 + 59, 22 * 60, 6 * 60));
    CHECK(inDailyWindow(0, 22 * 60, 6 * 60));
    CHECK(inDailyWindow(5 * 60 + 59, 22 * 60, 6 * 60));
    CHECK(!inDailyWindow(6 * 60, 22 * 60, 6 * 60));
    CHECK(!inDailyWindow(12 * 60, 22 * 60, 6 * 60));
    // same-day window 13:00-15:00
    CHECK(inDailyWindow(14 * 60, 13 * 60, 15 * 60));
    CHECK(!inDailyWindow(15 * 60, 13 * 60, 15 * 60));
    CHECK(!inDailyWindow(12 * 60, 13 * 60, 15 * 60));
    // empty window
    CHECK(!inDailyWindow(600, 600, 600));
    CHECK(parseClockMinutes("22:30", -1) == 1350);
    CHECK(parseClockMinutes("06:00", -1) == 360);
    CHECK(parseClockMinutes("6:05", -1) == 365);
    CHECK(parseClockMinutes("24:00", -1) == -1);
    CHECK(parseClockMinutes("12:60", -1) == -1);
    CHECK(parseClockMinutes("12:5", -1) == -1);
    CHECK(parseClockMinutes("", -1) == -1);
    CHECK(parseClockMinutes("abc", -1) == -1);
    CHECK(parseClockMinutes("10:00x", -1) == -1);
    // next-reading checks: on time, then backing off while the reading is late
    CHECK(readingCheckSeconds(200) == 200);
    CHECK(readingCheckSeconds(1000) == 360);
    CHECK(readingCheckSeconds(0) == 30);
    CHECK(readingCheckSeconds(-59) == 30);
    CHECK(readingCheckSeconds(-60) == 60);
    CHECK(readingCheckSeconds(-179) == 60);
    CHECK(readingCheckSeconds(-180) == 120);
    CHECK(readingCheckSeconds(-3600) == 120);
}

static void testNightscout() {
    CHECK(parseIsoTime("2026-11-30T05:12:00.000Z") == 1796015520);
    CHECK(parseIsoTime("2026-11-30T05:12:00Z") == 1796015520);
    CHECK(parseIsoTime("2026-11-29T23:12:00-06:00") == 1796015520);
    CHECK(parseIsoTime("2026-11-30T05:12:00+0000") == 1796015520);
    CHECK(parseIsoTime("garbage") == 0);
    char tag[11];
    shortTag("Pizza, 2 slices", tag, sizeof tag);
    CHECK(strcmp(tag, "Pizza") == 0);
    shortTag("  Very long food description", tag, sizeof tag);
    CHECK(strcmp(tag, "Very long") == 0);

    CHECK(insulinRemaining(0, 300) == 1.0f);
    CHECK(insulinRemaining(300, 300) == 0.0f);
    const float mid = insulinRemaining(120, 300);
    CHECK(mid > 0.35f && mid < 0.50f);
    CHECK(insulinRemaining(60, 300) > insulinRemaining(120, 300));

    const char* entries = R"([{"_id":"a","sgv":128,"date":1796015520000,"dateString":"x","direction":"FortyFiveDown","type":"sgv","device":"share2-uploader-with-a-very-long-name"},
        {"sgv":131,"date":1796015220000,"direction":"NOT COMPUTABLE"},{"sgv":0,"date":1796014920000}])";
    JsonDocument f, doc;
    nightscout::entriesFilter(f);
    CHECK(!deserializeJson(doc, entries, DeserializationOption::Filter(f)));
    ReadingBuffer rb;
    CHECK(nightscout::readEntries(doc, rb) == 2);
    {
        ReadingBuffer fut;
        CHECK(nightscout::readEntries(doc, fut, 1796015220 - 1) == 1);  // the newest is 5 min 1 s ahead
    }
    CHECK(rb.size() == 2 && rb.latest().mgdl == 128 && rb.latest().trend == Trend::FortyFiveDown);
    CHECK(rb[0].trend == Trend::NotComputable);
    char dev[12] = "old";
    nightscout::entryDevice(doc[0], dev, sizeof dev);
    CHECK(strcmp(dev, "share2-uplo") == 0);
    nightscout::entryDevice(doc[1], dev, sizeof dev);
    CHECK(dev[0] == '\0');

    const char* status = R"([{"created_at":"2026-11-30T05:00:00.000Z","glurooIob":1.33,"device":"gluroo"}])";
    JsonDocument sf, sdoc;
    nightscout::deviceStatusFilter(sf);
    CHECK(!deserializeJson(sdoc, status, DeserializationOption::Filter(sf)));
    int sIob = 0;
    int64_t sAt = 0;
    CHECK(nightscout::readDeviceIob(sdoc, sIob, sAt) && sIob == 133 && sAt == 1796014800);

    const char* treatments = R"([
        {"eventType":"Meal Bolus","created_at":"2026-11-30T05:00:00.000Z","insulin":6.5,"carbs":45,"notes":"Pizza, 2 slices"},
        {"eventType":"Correction Bolus","mills":1796011920000,"insulin":2.8},
        {"eventType":"Carb Correction","created_at":"2026-11-30T04:30:00Z","carbs":15,"foodType":"Apple"},
        {"eventType":"Automatic Bolus","created_at":"2026-11-30T04:40:00Z","insulin":0.4},
        {"eventType":"Note","created_at":"2026-11-30T04:45:00Z","notes":"walk"}])";
    JsonDocument tf, tdoc;
    nightscout::treatmentsFilter(tf);
    CHECK(!deserializeJson(tdoc, treatments, DeserializationOption::Filter(tf)));
    TreatmentBuffer tb;
    CHECK(nightscout::readTreatments(tdoc, tb) == 4);
    CHECK(tb.size() == 4);
    CHECK(tb[0].insulinCenti == 280);                       // oldest first
    const Treatment& meal = tb[3];
    CHECK(meal.insulinCenti == 650 && meal.carbs == 45 && strcmp(meal.tag, "Pizza") == 0);
    bool sawAuto = false, sawApple = false;
    for (size_t i = 0; i < tb.size(); i++) {
        if (tb[i].automatic) sawAuto = tb[i].insulinCenti == 40;
        if (strcmp(tb[i].tag, "Apple") == 0) sawApple = tb[i].carbs == 15;
    }
    CHECK(sawAuto && sawApple);
    const int iob = iobCenti(tb, 1796015520, 300);
    CHECK(iob > 650 && iob < 980);  // 6.5 u 12 min ago (~6.4), 0.4 u ~0.35, 2.8 u an hour ago (~2.3)
}

static void testGlurooEnhancements() {
    // Re-posts: the same value after a gap of more than 7.5 minutes, and every repeat after it, go.
    ReadingBuffer rb;
    const int64_t t0 = 1796000000;
    rb.add({t0, 120, Trend::Flat});
    rb.add({t0 + 300, 122, Trend::Flat});
    rb.add({t0 + 302, 122, Trend::Flat});        // a second uploader, seconds apart: real
    rb.add({t0 + 600, 125, Trend::Flat});
    rb.add({t0 + 600 + 780, 125, Trend::Flat});  // 13 min later, same value: re-post
    rb.add({t0 + 600 + 1680, 125, Trend::Flat}); // and again
    rb.add({t0 + 600 + 1700, 131, Trend::Flat}); // a real reading again
    CHECK(rb.dropReposts() == 2);
    CHECK(rb.size() == 5 && rb.latest().mgdl == 131 && rb[3].epoch == t0 + 600);
    CHECK(rb.dropReposts() == 0);

    // Basal schedule.
    uint16_t slots[48] = {};
    CHECK(parseBasalSchedule("0:00=1.0,7:30=0.8,13:00=1.25,21:00=0.9", slots));
    CHECK(slots[0] == 100 && slots[14] == 100 && slots[15] == 80 && slots[25] == 80 && slots[26] == 125);
    CHECK(slots[41] == 125 && slots[42] == 90 && slots[47] == 90);
    CHECK(!parseBasalSchedule("", slots));  // the default: no schedule
    CHECK(parseBasalSchedule("6:00=1.5", slots) && slots[0] == 150 && slots[47] == 150);  // wraps
    CHECK(!parseBasalSchedule("junk", slots));
    CHECK(parseBasalSchedule("x, 8:00=1.0", slots) && slots[20] == 100);

    // Temp basals and Gluroo's IOB.
    const char* treatments = R"([
        {"eventType":"Temp Basal","created_at":"2026-11-30T05:00:00Z","absolute":2.65,"duration":30},
        {"eventType":"Temp Basal","created_at":"2026-11-30T04:30:00Z","rate":1.8},
        {"eventType":"Correction Bolus","created_at":"2026-11-30T04:40:00Z","insulin":3,"carbs":30}])";
    JsonDocument tf, tdoc;
    nightscout::treatmentsFilter(tf);
    CHECK(!deserializeJson(tdoc, treatments, DeserializationOption::Filter(tf)));
    BasalBuffer bb;
    TreatmentBuffer tb;
    CHECK(nightscout::readBasals(tdoc, bb) == 2);
    CHECK(nightscout::readTreatments(tdoc, tb) == 1 && tb[0].insulinCenti == 300 && tb[0].carbs == 30);
    CHECK(bb[0].centi == 180 && bb.latest().centi == 265);
    CHECK(bb.centiAt(parseIsoTime("2026-11-30T04:29:00Z")) == -1);
    CHECK(bb.centiAt(parseIsoTime("2026-11-30T04:45:00Z")) == 180);
    CHECK(bb.centiAt(parseIsoTime("2026-11-30T06:00:00Z")) == 265);

    JsonDocument df, ddoc;
    nightscout::deviceStatusFilter(df);
    CHECK(!deserializeJson(ddoc, R"([{"device":"x","glurooIob":-0.42,"glurooCob":0}])", DeserializationOption::Filter(df)));
    int iob = 0;
    int64_t iobAt = -1;
    CHECK(nightscout::readDeviceIob(ddoc, iob, iobAt) && iob == -42 && iobAt == 0);
    CHECK(!deserializeJson(ddoc, R"([{"device":"x"}])", DeserializationOption::Filter(df)));
    CHECK(!nightscout::readDeviceIob(ddoc, iob, iobAt));

    // Carbs on board: all of it at first, about half near the peak region, none after the absorption time.
    TreatmentBuffer meal;
    Treatment m;
    m.epoch = t0;
    m.carbs = 60;
    meal.add(m);
    CHECK(carbsOnBoard(meal, t0, 300, 60) == 60);
    CHECK(carbsOnBoard(meal, t0 + 300 * 60, 300, 60) == 0);
    const int mid = carbsOnBoard(meal, t0 + 90 * 60, 300, 60);
    CHECK(mid > 15 && mid < 45);

    // Forecast: 60 g at CR 5 needs 12 u. Uncovered carbs raise BG by 60 x CF/CR; covered ones end flat.
    ForecastInputs in;
    in.treatments = &meal;
    in.isf = 35;
    in.carbRatio = 5;
    in.now = t0;
    Forecast fc;
    fc.prepare(in);
    const Reading start{t0, 120, Trend::Flat};
    const float uncovered = fc.at(start, t0 + 6 * 3600);
    CHECK(fabsf(uncovered - (120 + 60 * 7)) < 401 - 120);  // clamped at 401
    CHECK(uncovered == 401);
    TreatmentBuffer small;
    m.carbs = 10;  // +70 mg/dL
    small.add(m);
    in.treatments = &small;
    fc.prepare(in);
    CHECK(fabsf(fc.at(start, t0 + 6 * 3600) - 190) < 3);
    Treatment bolus;
    bolus.epoch = t0;
    bolus.insulinCenti = 200;  // covers 10 g exactly
    small.add(bolus);
    fc.prepare(in);
    CHECK(fabsf(fc.at(start, t0 + 6 * 3600) - 120) < 4);
    CHECK(fc.activeUntil() == t0 + 300 * 60);
    CHECK(!fc.canForecast());  // no IOB from Gluroo: no forecast

    // Gluroo's IOB sets how much insulin is still to act: half the logged 2 u -> half the drop.
    in.haveIob = true;
    in.iobCenti = 200;
    fc.prepare(in);
    CHECK(fc.canForecast());
    CHECK(fabsf(fc.at(start, t0 + 6 * 3600) - 120) < 4);
    in.iobCenti = 100;
    fc.prepare(in);
    CHECK(fabsf(fc.at(start, t0 + 6 * 3600) - (120 + 35)) < 4);  // 1 u missing = +CF
    // IOB with no logged bolus behind it acts as if given now.
    TreatmentBuffer carbsOnly;
    in.treatments = &carbsOnly;
    in.iobCenti = 100;
    fc.prepare(in);
    CHECK(fabsf(fc.at(start, t0 + 6 * 3600) - (120 - 35)) < 4);
    // Negative IOB (basal held back) is a real figure: BG drifts up by it.
    in.iobCenti = -40;
    fc.prepare(in);
    CHECK(fc.canForecast() && fabsf(fc.at(start, t0 + 6 * 3600) - (120 + 14)) < 3);
    in.haveIob = false;
    in.iobCenti = 0;

    // Basal above the schedule counts as extra insulin: 1 u/hr extra for an hour lowers BG by ~CF.
    TreatmentBuffer none;
    BasalBuffer high;
    high.add({(uint32_t)t0, 300});
    high.add({(uint32_t)(t0 + 3600), 200});
    uint16_t flat[48];
    for (uint16_t& v : flat) v = 200;
    in.treatments = &none;
    in.basals = &high;
    in.schedCenti = flat;
    in.now = t0 + 3600;
    fc.prepare(in);
    CHECK(fabsf(fc.at(start, t0 + 7 * 3600) - (120 - 35)) < 4);
    // With Gluroo's IOB the extra basal is already in that figure: it must not be counted again. What
    // is left of the extra 1 u (by the model's own curve) is the IOB; BG falls by IOB x CF, as est says.
    float extraLeft = 0;
    for (int k = 0; k < 12; k++) extraLeft += insulinRemaining(60 - (k * 5 + 2.5f), Forecast::DIA_MIN, Forecast::PEAK_MIN) / 12;
    in.haveIob = true;
    in.iobCenti = (int)lroundf(extraLeft * 100);
    fc.prepare(in);
    const Reading atNow{t0 + 3600, 120, Trend::Flat};
    CHECK(fabsf(fc.at(atNow, t0 + 7 * 3600) - (120 - extraLeft * 35)) < 3);
    // The past is drawn from the basal as delivered, with or without Gluroo's IOB.
    const float pastWithIob = fc.insulinActivity(t0 + 3000);
    in.haveIob = false;
    fc.prepare(in);
    CHECK(pastWithIob > 0.1f && fabsf(fc.insulinActivity(t0 + 3000) - pastWithIob) < 1e-4f);
    in.haveIob = false;
    in.iobCenti = 0;
}

static void testTokens() {
    CHECK(nightscout::tokenValid("glucocube-1a2b3c4d5e6f"));
    CHECK(nightscout::tokenValid("noc_abc.DEF_123"));
    CHECK(!nightscout::tokenValid(""));
    CHECK(!nightscout::tokenValid("has space"));
    CHECK(!nightscout::tokenValid("line\r\nX-Evil: 1"));
    char longTok[202];
    memset(longTok, 'a', 201);
    longTok[201] = '\0';
    CHECK(!nightscout::tokenValid(longTok));
    longTok[200] = '\0';
    CHECK(nightscout::tokenValid(longTok));  // 200 characters: the most allowed
    CHECK(nightscout::tokenIsNocturne("noc_abc"));
    CHECK(!nightscout::tokenIsNocturne("glucocube-abc"));
    CHECK(!nightscout::tokenIsNocturne(nullptr));

    // A token pasted as part of the address.
    char t[202];
    auto from = [&](const char* url) { nightscout::tokenFromUrl(url, t, sizeof t); return t; };
    CHECK(strcmp(from("https://site.example/?token=abc-123"), "abc-123") == 0);
    CHECK(strcmp(from("https://site.example?x=1&token=abc&y=2"), "abc") == 0);
    CHECK(strcmp(from("https://site.example/?token=abc#top"), "abc") == 0);
    CHECK(strcmp(from("https://site.example/"), "") == 0);
    CHECK(strcmp(from("https://site.example/token=abc"), "") == 0);
    CHECK(strcmp(from("https://site.example/?mytoken=abc&"), "") == 0);
    CHECK(strcmp(from(""), "") == 0);
    const std::string tooLong = "https://site.example/?token=" + std::string(300, 'a');
    CHECK(!nightscout::tokenValid(from(tooLong.c_str())));
    CHECK(nightscout::urlLengthWithoutQuery("https://site.example/?token=abc") == 21);
    CHECK(nightscout::urlLengthWithoutQuery("https://site.example") == 20);
}

static void testHotspot() {
    char pw[hotspot::PASSWORD_LENGTH + 1];
    uint8_t n = 0;
    hotspot::makePassword(pw, [&] { return n++; });
    CHECK(strlen(pw) == 12 && hotspot::passwordValid(pw));
    for (const char* c = pw; *c; c++) CHECK(strchr("0o1li", *c) == nullptr);
    CHECK(!hotspot::passwordValid("short"));
    CHECK(!hotspot::passwordValid("seventeen-chars!!"));
    CHECK(hotspot::passwordValid("sixteen-chars!!!"));
    char qr[96];
    CHECK(hotspot::wifiQrText("GlucoCube-Setup", "k7mx3hq9tdwa", qr, sizeof qr));
    CHECK(strcmp(qr, "WIFI:T:WPA;S:GlucoCube-Setup;P:k7mx3hq9tdwa;;") == 0);
    CHECK(hotspot::wifiQrText("a;b", "p:w\\x", qr, sizeof qr));
    CHECK(strcmp(qr, "WIFI:T:WPA;S:a\\;b;P:p\\:w\\\\x;;") == 0);
    char tiny[10];
    CHECK(!hotspot::wifiQrText("GlucoCube-Setup", "k7mx3hq9tdwa", tiny, sizeof tiny) && tiny[0] == '\0');
}

static void testWebGuard() {
    using namespace webguard;
    const char* ip = "192.168.1.50";
    const char* name = "glucocube-1a2b3c";
    CHECK(hostIsDevice("192.168.1.50", ip, name));
    CHECK(hostIsDevice("192.168.1.50:80", ip, name));
    CHECK(!hostIsDevice("192.168.1.50:8080", ip, name));
    CHECK(hostIsDevice("glucocube-1a2b3c", ip, name));
    CHECK(hostIsDevice("GlucoCube-1A2B3C.local", ip, name));
    CHECK(hostIsDevice("glucocube-1a2b3c.lan", ip, name));
    CHECK(hostIsDevice("glucocube-1a2b3c.home.arpa", ip, name));
    CHECK(!hostIsDevice("glucocube-1a2b3cx.local", ip, name));
    CHECK(!hostIsDevice("glucocube-1a2b3c.", ip, name));
    CHECK(!hostIsDevice("glucocube-1a2b3c.evil/x", ip, name));
    CHECK(!hostIsDevice("glucocube-1a2b3c.attacker.example", ip, name));  // DNS rebinding with our name
    CHECK(!hostIsDevice("glucocube-1a2b3c.local.attacker.example", ip, name));
    CHECK(!hostIsDevice("attacker.example", ip, name));
    CHECK(!hostIsDevice("", ip, name));
    CHECK(!hostIsDevice(nullptr, ip, name));
    CHECK(!hostIsDevice("192.168.1.5", ip, name));

    CHECK(originIsOwnPage(nullptr, "192.168.1.50"));  // curl and other scripts
    CHECK(originIsOwnPage("", "192.168.1.50"));
    CHECK(originIsOwnPage("http://192.168.1.50", "192.168.1.50"));
    CHECK(originIsOwnPage("http://GLUCOCUBE-1a2b3c.local", "glucocube-1a2b3c.local"));
    CHECK(!originIsOwnPage("http://attacker.example", "192.168.1.50"));
    CHECK(!originIsOwnPage("https://192.168.1.50", "192.168.1.50"));
    CHECK(!originIsOwnPage("null", "192.168.1.50"));
    CHECK(!originIsOwnPage("http://192.168.1.50", nullptr));

    CHECK(plainText("correct horse", ADMIN_PASSWORD_MIN, ADMIN_PASSWORD_MAX));
    CHECK(!plainText("short", ADMIN_PASSWORD_MIN, ADMIN_PASSWORD_MAX));
    CHECK(!plainText("line\nbreak!!", 1, 64));

    CHECK(wrongPasswordWaitMs(0) == 0);
    CHECK(wrongPasswordWaitMs(1) == 2000);
    CHECK(wrongPasswordWaitMs(3) == 2000);
    CHECK(wrongPasswordWaitMs(4) == 4000);
    CHECK(wrongPasswordWaitMs(8) == 64000);
    CHECK(wrongPasswordWaitMs(200) == 64000);
}

int main() {
    testWebGuard();
    testTokens();
    testHotspot();
    testNightWindow();
    testDates();
    testTrends();
    testLevelsAndFormat();
    testBuffer();
    testDexcomParsing();
    testNightscout();
    testGlurooEnhancements();
    if (failures == 0) printf("All tests passed.\n");
    return failures == 0 ? 0 : 1;
}
