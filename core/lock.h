// A mutex for the console and for the host.
#pragma once
#include <mutex>
#ifdef __3DS__
#include <3ds.h>
#endif

namespace zl {
#ifdef __3DS__
class Lock {
public:
    Lock() { LightLock_Init(&lock_); }

    void lock() { LightLock_Lock(&lock_); }

    void unlock() { LightLock_Unlock(&lock_); }

private:
    LightLock lock_;
};
#else
using Lock = std::mutex;
#endif
using Guard = std::lock_guard<Lock>;
}  // namespace zl
