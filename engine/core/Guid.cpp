#include "core/Guid.h"

#include <mutex>
#include <random>

namespace vt {

Guid Guid::Generate() {
    // One generator seeded from the system entropy source (getentropy / crypto.getRandomValues).
    static std::mutex mutex;
    static std::mt19937_64 engine = [] {
        std::random_device device;
        std::seed_seq seed{device(), device(), device(), device(), device(), device(), device(), device()};
        return std::mt19937_64(seed);
    }();
    std::lock_guard lock(mutex);
    Guid guid;
    do {
        guid.high = engine();
        guid.low = engine();
        guid.high = (guid.high & ~0xF000ull) | 0x4000ull;                       // version 4
        guid.low = (guid.low & ~0xC000000000000000ull) | 0x8000000000000000ull; // RFC 4122 variant
    } while (guid.IsNull());
    return guid;
}

std::string Guid::ToString() const {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string text;
    text.reserve(36);
    auto append = [&](u64 value, int nibbles) {
        for (int i = nibbles - 1; i >= 0; --i) {
            text += kHex[(value >> (i * 4)) & 0xF];
        }
    };
    append(high >> 32, 8);
    text += '-';
    append((high >> 16) & 0xFFFF, 4);
    text += '-';
    append(high & 0xFFFF, 4);
    text += '-';
    append(low >> 48, 4);
    text += '-';
    append(low & 0xFFFFFFFFFFFFull, 12);
    return text;
}

bool Guid::Parse(std::string_view text, Guid& out) {
    if (text.size() != 36 || text[8] != '-' || text[13] != '-' || text[18] != '-' || text[23] != '-') {
        return false;
    }
    u64 parts[2] = {0, 0};
    int nibble = 0;
    for (usize i = 0; i < text.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            continue;
        }
        const char c = text[i];
        u64 value = 0;
        if (c >= '0' && c <= '9') {
            value = static_cast<u64>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value = static_cast<u64>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            value = static_cast<u64>(c - 'A' + 10);
        } else {
            return false;
        }
        u64& part = parts[nibble / 16];
        part = (part << 4) | value;
        ++nibble;
    }
    out = Guid{parts[0], parts[1]};
    return true;
}

} // namespace vt
