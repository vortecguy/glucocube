#pragma once
// Automatic updates: the device reads latest.json from the project site and, if a newer release is
// out, downloads its update file, checks the size and SHA-256 and the first bytes, and installs it.
// For now on the ESP32 (NM-TV) only: on the ESP8266 the TLS connection and the updater's flash buffer
// do not both fit beside GlucoCube; it keeps the update page's Download and install button.
#include <Arduino.h>

#if defined(ESP32)
#define GTV_AUTO_UPDATE 1
#endif

namespace autoupdate {

enum class Outcome : uint8_t {
    UpToDate,   // nothing newer
    Installed,  // a new version is written and will run after a restart
    Skipped,    // this version failed to install less than a day ago
    Failed,     // could not check or install; the running version is untouched
};

struct Report {
    Outcome outcome = Outcome::UpToDate;
    String latest;    // the newest release, when known
    String detail;    // what happened, for /api/status
    int64_t when = 0;  // UTC seconds of the check
};

// Called while a new version downloads: percent 0..100.
using Progress = void (*)(const char* version, int percent);

#if defined(GTV_AUTO_UPDATE)
// Checks for a newer release and installs it. Blocks for up to a couple of minutes while it
// downloads. On Installed the caller restarts the device.
Outcome run(Progress progress, Report& report);
#endif

const char* describe(Outcome o);

}  // namespace autoupdate
