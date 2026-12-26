#include "CrashLog.h"

#if defined(ESP8266)

#include <Arduino.h>
#include <StackThunk.h>
#include <user_interface.h>

// From the core's heap: the caller and size of the last allocation that failed.
extern void* umm_last_fail_alloc_addr;
extern int umm_last_fail_alloc_size;

namespace crashlog {
namespace {

constexpr uint32_t MAGIC = 0x47434c31;  // "GCL1"
// RTC user memory: the first 128 bytes hold the core's update command, so start well past them.
constexpr uint32_t RTC_OFFSET = 64;      // in 4-byte blocks from the start of user memory (256 bytes)
constexpr int ADDRS = 12;

struct Record {
    uint32_t magic;
    uint32_t count;         // crashes since power-on
    uint32_t reason;        // 2 exception, 3 soft watchdog, 253 stack smashing, 254 abort / panic / out of memory
    uint32_t exccause;
    uint32_t epc1;
    uint32_t excvaddr;
    uint32_t failAddr;      // last allocation that failed: who asked
    uint32_t failSize;      // ...and for how much
    uint32_t uptimeS;
    uint32_t inTls;         // 1 when it happened on the TLS (BearSSL) stack: then addrs starts with its frames
    char activity[16];
    uint32_t addrs[ADDRS];  // code addresses found on the stack, innermost first
};
static_assert(sizeof(Record) + RTC_OFFSET * 4 <= 512, "RTC user memory is 512 bytes");

const char* activity = "start";

bool isCode(uint32_t v) { return (v >= 0x40200000 && v < 0x40300000) || (v >= 0x40100000 && v < 0x40108000); }

}  // namespace

void setActivity(const char* what) { activity = what; }

void report(JsonObject out) {
    Record r;
    if (!ESP.rtcUserMemoryRead(RTC_OFFSET, reinterpret_cast<uint32_t*>(&r), sizeof r) || r.magic != MAGIC) {
        out[F("count")] = 0;
        return;
    }
    char hex[12];
    auto h = [&](uint32_t v) {
        snprintf_P(hex, sizeof hex, PSTR("0x%08x"), (unsigned)v);
        return String(hex);
    };
    r.activity[sizeof r.activity - 1] = '\0';
    out[F("count")] = r.count;
    out[F("reason")] = r.reason == 254 ? F("abort, panic or out of memory")
                       : r.reason == 253 ? F("stack smashing")
                       : r.reason == 2   ? F("exception")
                       : r.reason == 3   ? F("software watchdog")
                                         : F("other");
    out[F("reasonCode")] = r.reason;
    out[F("exccause")] = r.exccause;
    out[F("epc1")] = h(r.epc1);
    out[F("excvaddr")] = h(r.excvaddr);
    out[F("failedAlloc")] = h(r.failAddr);
    out[F("failedAllocSize")] = r.failSize;
    out[F("uptimeSeconds")] = r.uptimeS;
    out[F("inTls")] = r.inTls == 1;
    out[F("activity")] = r.activity;
    JsonArray a = out[F("stack")].to<JsonArray>();
    for (int i = 0; i < ADDRS && r.addrs[i]; i++) a.add(h(r.addrs[i]));
}

}  // namespace crashlog

// Called by the core's crash handler just before it restarts the chip. Keep it simple: the heap may
// be broken, so nothing here allocates.
extern "C" void custom_crash_callback(struct rst_info* info, uint32_t stack, uint32_t stackEnd) {
    using namespace crashlog;
    Record r;
    if (!ESP.rtcUserMemoryRead(RTC_OFFSET, reinterpret_cast<uint32_t*>(&r), sizeof r) || r.magic != MAGIC) r.count = 0;
    const uint32_t count = r.count + 1;
    memset(&r, 0, sizeof r);
    r.magic = MAGIC;
    r.count = count;
    r.reason = info->reason;
    r.exccause = info->exccause;
    r.epc1 = info->epc1;
    r.excvaddr = info->excvaddr;
    r.failAddr = (uint32_t)umm_last_fail_alloc_addr;
    r.failSize = (uint32_t)umm_last_fail_alloc_size;
    r.uptimeS = millis() / 1000;
    // A crash on BearSSL's stack: the core reports the main stack from where BearSSL was entered.
    r.inTls = stack_thunk_get_stack_bot() != 0 && stack == stack_thunk_get_cont_sp();
    strncpy(r.activity, activity, sizeof r.activity - 1);
    int n = 0;
    if (r.inTls) {
        // Half the slots from BearSSL's own stack (repainted before each connection), innermost first.
        const uint32_t* p = reinterpret_cast<const uint32_t*>(stack_thunk_get_stack_bot());
        const uint32_t* top = reinterpret_cast<const uint32_t*>(stack_thunk_get_stack_top());
        while (p < top && *p == 0xdeadbeef) p++;
        for (; p < top && n < ADDRS / 2; p++) {
            if (isCode(*p)) r.addrs[n++] = *p;
        }
    }
    for (uint32_t p = stack; p + 4 <= stackEnd && n < ADDRS; p += 4) {
        const uint32_t v = *reinterpret_cast<const uint32_t*>(p);
        if (isCode(v)) r.addrs[n++] = v;
    }
    ESP.rtcUserMemoryWrite(RTC_OFFSET, reinterpret_cast<uint32_t*>(&r), sizeof r);
}

#else

namespace crashlog {
void report(JsonObject out) { out["count"] = 0; }
void setActivity(const char*) {}
}  // namespace crashlog

#endif
