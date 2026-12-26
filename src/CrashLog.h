#pragma once
// Keeps what happened at the last crash, so it can be read over WiFi afterwards: the clock's USB port
// carries power only, so the crash report the core prints on the serial port is never seen.
// ESP8266 only (the ESP32 has its own reset reasons). The record sits in RTC memory, which survives a
// restart but not a power cut.

#include <ArduinoJson.h>

namespace crashlog {

// Copies the record kept from earlier crashes into `out` ("count" 0 when none since power-on).
void report(JsonObject out);

// What the device is doing, kept with a crash: a fetch step such as "entries", or "render", "web".
// Must point to text that lives for good (a literal).
void setActivity(const char* what);

}  // namespace crashlog
