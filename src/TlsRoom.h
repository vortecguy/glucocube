#pragma once
// ESP8266: makes sure a TLS connection has the memory it needs before it starts. BearSSL allocates its
// client context and its certificate checker with std::make_shared, and a failed allocation there does
// not return an error: it aborts, and the clock restarts ("Software/System restart"). The receive
// buffer, allocated between the two, fails cleanly, so a check of the largest free block alone is not
// enough: after that buffer takes it, the certificate checker must still find room.
#if !defined(ESP32)

#include <Arduino.h>
#if defined(MMU_IRAM_HEAP)
#include <umm_malloc/umm_heap_select.h>
#endif

extern void* umm_last_fail_alloc_addr;
extern int umm_last_fail_alloc_size;

namespace tlsroom {

// sizeof(br_ssl_client_context) and sizeof(br_x509_minimal_context) in this core's BearSSL (measured
// with the ESP8266 compiler), plus std::make_shared's bookkeeping.
constexpr size_t CLIENT_CONTEXT = 3408 + 16;
constexpr size_t X509_CONTEXT = 3064 + 16;
// Left over for the TCP connection, its packets and the HTTP headers. Successful Gluroo fetches have
// had 3.6 KB and more free with everything open.
constexpr size_t MARGIN = 2048;

// A TLS buffer goes where BearSSL puts it: in the IRAM heap when there is one and it has room (see
// WiFiClientSecureCtx::_alloc_iobuf), else in the main heap.
inline void* allocBuffer(size_t size) {
#if defined(MMU_IRAM_HEAP)
    {
        HeapSelectIram iram;
        if (void* p = malloc(size)) return p;
    }
    HeapSelectDram dram;
#endif
    return malloc(size);
}

// Makes the allocations a connection with these buffer sizes makes, in the same order, and frees them.
// True when all of them fit with MARGIN to spare.
inline bool fits(size_t inBuffer, size_t outBuffer) {
    // A failed try here is not a failure worth reporting after a crash: keep the core's record of one.
    void* const lastFailAddr = umm_last_fail_alloc_addr;
    const int lastFailSize = umm_last_fail_alloc_size;
    void* a = malloc(CLIENT_CONTEXT);
    void* b = a ? allocBuffer(inBuffer) : nullptr;
    void* c = b ? allocBuffer(outBuffer) : nullptr;
    void* d = c ? malloc(X509_CONTEXT) : nullptr;
    const bool ok = d != nullptr && ESP.getFreeHeap() >= MARGIN;
    free(d);
    free(c);
    free(b);
    free(a);
    umm_last_fail_alloc_addr = lastFailAddr;
    umm_last_fail_alloc_size = lastFailSize;
    return ok;
}

}  // namespace tlsroom

#endif
