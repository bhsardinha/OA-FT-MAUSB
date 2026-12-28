// A short lock that lends its holder the priority of whoever waits (os_unfair_lock, macOS 10.12+). Not recursive.
#pragma once
#include <os/lock.h>

namespace ft {
class Lock {
public:
    void lock() { os_unfair_lock_lock(&l_); }
    void unlock() { os_unfair_lock_unlock(&l_); }
private:
    os_unfair_lock l_ = OS_UNFAIR_LOCK_INIT;
};
struct Guard { Lock& l; explicit Guard(Lock& k) : l(k) { l.lock(); } ~Guard() { l.unlock(); } Guard(const Guard&) = delete; };
} // namespace ft
