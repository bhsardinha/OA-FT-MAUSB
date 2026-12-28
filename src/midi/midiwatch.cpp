// midiwatch [SECONDS]: the MIDI driver's USB side with a real unit, nothing installed: prints ports as they come and go, writes one harmless Active Sensing
// byte (0xFE) to each, and prints what arrives. The unit has a port for us only while our sound driver holds it (run plughost … real beside it).
#include "UsbPort.h"
#include <cstdio>
#include <unistd.h>
using namespace ft::midi;
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0); std::mutex lock; std::map<Port*, std::shared_ptr<Link>> links; int came = 0, went = 0, heard = 0;
    UsbWatch w;
    w.start([&](std::shared_ptr<Port> p) { auto l = std::make_shared<Link>(p, 16, [&](const std::vector<Event>& in, uint64_t) { for (auto& e : in) std::printf("in: %02x %02x %02x\n", e[1], e[2], e[3]); heard += int(in.size()); });
                std::lock_guard<std::mutex> g(lock); links[p.get()] = l; came++; std::printf("+ %s at %08x\n", p->name.c_str(), p->location); l->start(); const uint8_t b = 0xfe; l->send(&b, 1); },
            [&](std::shared_ptr<Port> p) { std::lock_guard<std::mutex> g(lock); went++; std::printf("- %s, %zu events never left\n", p->name.c_str(), links[p.get()]->waiting()); links.erase(p.get()); });
    sleep(argc > 1 ? unsigned(atoi(argv[1])) : 10); w.stop(); std::printf("%d arrivals, %d departures, %d events heard\n", came, went, heard); return 0;
}
