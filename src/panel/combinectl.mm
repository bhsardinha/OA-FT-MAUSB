// combinectl free|joined CLOCK_UNIT UNIT... | show | remove: the Combine page's own code from the command line, on the installed driver, for a trial. Units by their full name in macOS.
#import <Foundation/Foundation.h>
#include "Combined.h"
#include <cstdio>
#include <cstring>
int main(int n, char** a) { @autoreleasepool {
    if (n < 2) { std::printf("usage: combinectl free|joined CLOCK_UNIT UNIT... | show | remove\n"); return 2; }
    auto l = ft::Link::coreAudio(); bool ok = true;
    if (!std::strcmp(a[1], "remove")) ok = ft::removeCombined(*l);
    else if (std::strcmp(a[1], "show")) {
        ft::Combined c; c.joined = !std::strcmp(a[1], "joined"); for (int i = 2; i < n; i++) for (auto& u : l->units()) if (u.name == a[i]) c.units.push_back(u.uid);
        ok = int(c.units.size()) == n - 2 && ft::makeCombined(*l, c);
    }
    if (std::strcmp(a[1], "remove") && std::strcmp(a[1], "show")) [NSThread sleepForTimeInterval:2];           // time to lock
    const ft::Combined m = ft::madeCombined(*l); const char* words[] = {"locked", "not connected", "not answering", "searching", "internal clock", "other rate"};
    std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", a[1], !m.exists() ? "no combined device" : !m.whole ? "edited elsewhere" : m.joined ? "joined" : "free");
    for (size_t i = 0; i < m.units.size(); i++) std::printf("  %s%s %s\n", m.units[i].c_str(), i ? "" : " (clock)", words[int(ft::stateOf(*l, m, i))]);
    if (n > 1 && !std::strcmp(a[1], "show")) if (CFDictionaryRef d = l->copyAggregate()) { std::printf("%s\n", [(__bridge NSDictionary*)d description].UTF8String); CFRelease(d); }
    return ok ? 0 : 1;
} }
