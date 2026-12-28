#include "Usb.h"

namespace ft {

bool AltSetting::supports(uint32_t rate) const {
    if (rates.empty()) return true;
    if (continuous) return rate >= rates[0] && rate <= rates[1];
    for (uint32_t r : rates) if (r == rate) return true;
    return false;
}

const AltSetting* UsbConfiguration::find(uint8_t interface, uint8_t alt) const {
    for (auto& a : alts) if (a.interface == interface && a.alt == alt) return &a;
    return nullptr;
}

bool UsbConfiguration::parse(const uint8_t* b, size_t n) {
    alts.clear();
    if (n < 9 || b[1] != 2 || le16(b + 2) != n) return false;
    value = b[5];
    for (size_t i = b[0]; i < n;) {
        const uint8_t* d = b + i; size_t len = d[0];
        if (len < 2 || i + len > n) return false;
        if (d[1] == 4 && len >= 9) {
            AltSetting a; a.interface = d[2]; a.alt = d[3]; a.cls = d[5]; a.sub = d[6]; a.protocol = d[7];
            alts.push_back(a);
        } else if (!alts.empty()) {
            AltSetting& a = alts.back();
            bool streaming = (a.cls == 1 || a.cls == 0xff) && a.sub == 2;
            if (d[1] == 0x24 && streaming && d[2] == 1 && len == 7) a.format = le16(d + 5);
            else if (d[1] == 0x24 && streaming && d[2] == 1 && len == 16) { a.format = uint16_t(le16(d + 6)); a.channels = d[10]; }
            else if (d[1] == 0x24 && streaming && d[2] == 2 && a.protocol == 0x20 && len == 6) { a.bytesPerSample = d[4]; a.bits = d[5]; }
            else if (d[1] == 0x24 && streaming && d[2] == 2 && len >= 8) {
                a.channels = d[4]; a.bytesPerSample = d[5]; a.bits = d[6]; a.continuous = d[7] == 0;
                size_t count = d[7] ? d[7] : 2;
                if (len < 8 + 3 * count) return false;
                for (size_t k = 0; k < count; k++) a.rates.push_back(le24(d + 8 + 3 * k));
            } else if (d[1] == 5 && len >= 7 && streaming && (d[3] & 3) == 1) {
                Endpoint e; e.address = d[2]; e.attributes = d[3]; e.maxPacket = le16(d + 4);
                (a.data.address ? a.feedback : a.data) = e;
            }
        }
        i += len;
    }
    return true;
}

} // namespace ft
