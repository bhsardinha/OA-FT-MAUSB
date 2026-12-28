// USB vocabulary shared by the driver and the emulator. No I/O here.
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

namespace ft {

struct Setup { uint8_t type, request; uint16_t value, index, length; };

enum class UsbStatus { Ok, Stall, Timeout, NoDevice, NoBandwidth, TooLate, Aborted };

struct Reply { UsbStatus status = UsbStatus::Ok; std::vector<uint8_t> data; };

struct Endpoint { uint8_t address = 0, attributes = 0; uint16_t maxPacket = 0; };

// One alternate setting, as read from the configuration descriptor.
struct AltSetting {
    uint8_t interface = 0, alt = 0, cls = 0, sub = 0, protocol = 0;
    uint8_t channels = 0, bytesPerSample = 0, bits = 0;
    uint16_t format = 0;                 // 1 = PCM; 0x2001 = IEC 61937 (AC-3) for audio 1.0; 0xD0 = type III for 2.0
    bool continuous = false;             // rates[0]..rates[1] is a range
    std::vector<uint32_t> rates;         // empty: not stated by the descriptors (audio 2.0)
    Endpoint data, feedback;             // address 0 = none
    bool bigEndian = false;              // not in the descriptors: Model::prepare() sets it
    bool async() const { return (data.attributes >> 2 & 3) == 1; }
    bool pcm() const { return format == 1; }
    bool supports(uint32_t rate) const;
};

struct UsbConfiguration {
    uint8_t value = 0;
    std::vector<AltSetting> alts;
    bool parse(const uint8_t* bytes, size_t length);   // false on a malformed descriptor
    const AltSetting* find(uint8_t interface, uint8_t alt) const;
};

inline uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t le24(const uint8_t* p) { return p[0] | p[1] << 8 | uint32_t(p[2]) << 16; }

} // namespace ft
