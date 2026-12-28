// releasedcheck: prints the models a finished bundle runs with real units (FTModels, driver/Released.h), as its own code decides it. usage: releasedcheck BUNDLE      Loads nothing, touches no unit.
#include "Released.h"
#include <cstdio>
#include <cstring>
int main(int argc, char** argv) {
    if (argc < 2) return 2; CFURLRef u = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(argv[1]), CFIndex(std::strlen(argv[1])), true); CFBundleRef b = CFBundleCreate(nullptr, u); if (!b) return 1;
    size_t n = 0; const ft::Model* t = ft::modelTable(n); const char* gap = ""; for (size_t i = 0; i < n; i++) if (ft::released(b, t[i])) { std::printf("%s%s", gap, t[i].id); gap = " "; } std::puts(""); return 0;
}
