// What the host programs need in place of the console: random bytes, and a
// connection to the mock server (tests/mock.mjs).
#pragma once
#include <cstdio>
#include <string>

#include "../core/http.h"

inline bool hostRandom(void* out, size_t len) {
    FILE* file = fopen("/dev/urandom", "rb");
    const bool ok = file && fread(out, 1, len, file) == len;
    if (file) fclose(file);
    return ok;
}

inline zl::NetConfig mockConfig(const std::string& port, const std::string& caFile) {
    zl::NetConfig config;
    config.caFile = caFile;
    config.connectTo = {"::127.0.0.1:" + port};
    return config;
}

// Waits for a condition. False if the time is over.
template <class Condition>
bool until(Condition condition, int ms = 15000) {
    for (; ms > 0; ms -= 20) {
        if (condition()) return true;
        zl::sleepMs(20);
    }
    return false;
}
