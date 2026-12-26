#pragma once
// Firmware files and versions, shared by the update page and automatic updates.

#include <Arduino.h>

// Where the newest release is published: latest.json and the update files, on the project site
// (tools/make-release.sh puts them there). The update page's button and automatic updates read it.
#ifndef GTV_FEED_URL
#define GTV_FEED_URL "https://vortecguy.github.io/glucocube/firmware/"
#endif

namespace firmware {

// The update file this board takes, for messages.
#if defined(ESP32)
constexpr const char* WANT = "glucocube-nm-tv-<version>-update.bin";
constexpr const char* CHIP = "esp32";
#else
constexpr const char* WANT = "glucocube-<version>.bin.gz";
constexpr const char* CHIP = "esp8266";
#endif

// Refuses a file built for the other board from its first bytes, before anything is written.
// Returns why, or "" when the file looks right for this board.
//   gzip 1f 8b: a compressed clock image. ff: a complete ESP32 image (it starts with blank flash).
//   e9: an app image; an ESP32 one when the app descriptor's magic ABCD5432 sits at byte 32.
inline String problem(const uint8_t* b, size_t n) {
    if (n < 36) return "";  // too short to tell; the updater checks it
    const bool gz = b[0] == 0x1f && b[1] == 0x8b;
    const bool full = b[0] == 0xff;
    const bool app32 = b[0] == 0xe9 && b[32] == 0x32 && b[33] == 0x54 && b[34] == 0xcd && b[35] == 0xab;
#if defined(ESP32)
    if (app32) return "";
    if (full) return String(F("This is the complete image for the first install over USB. Use ")) + WANT + ".";
    if (gz || b[0] == 0xe9) return String(F("This file is for the Smart Weather Clock, not this NM-TV. Use ")) + WANT + ".";
#else
    if (app32 || full) return String(F("This file is for the NM-TV, not this Smart Weather Clock. Use ")) + WANT + ".";
    if (gz || b[0] == 0xe9) return "";
#endif
    return String(F("This isn't a GlucoCube firmware file. Use ")) + WANT + ".";
}

// Versions such as 0.2.0-beta6: major.minor.patch, then the number of a pre-release. A final 0.2.0
// comes after all of its betas. Returns <0, 0 or >0, like strcmp.
inline int compareVersions(const char* a, const char* b) {
    auto parse = [](const char* s, long out[4]) {
        out[0] = out[1] = out[2] = 0;
        out[3] = 1000000000L;  // no pre-release: the final version
        for (int i = 0; i < 3; i++) {
            out[i] = strtol(s, (char**)&s, 10);
            if (*s == '.') s++;
            else break;
        }
        if (*s == '-') {
            while (*s && (*s < '0' || *s > '9')) s++;
            if (*s) out[3] = strtol(s, nullptr, 10);
        }
    };
    long x[4], y[4];
    parse(a, x);
    parse(b, y);
    for (int i = 0; i < 4; i++) {
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}

}  // namespace firmware
