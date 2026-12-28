// Host clock ticks and nanoseconds.
#pragma once
#include <cstdint>
#include <mach/mach_time.h>

namespace ft {

inline double machToNanos(uint64_t t) { static mach_timebase_info_data_t b = [] { mach_timebase_info_data_t i; mach_timebase_info(&i); return i; }(); return double(t) * b.numer / b.denom; }
inline uint64_t nanosToMach(double n) { static mach_timebase_info_data_t b = [] { mach_timebase_info_data_t i; mach_timebase_info(&i); return i; }(); return uint64_t(n * b.denom / b.numer); }

} // namespace ft
