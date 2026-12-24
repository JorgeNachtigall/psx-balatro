// A run seed typed as controller buttons. 12 buttons (Start and Select are kept for OK / erase),
// up to 12 presses. Sequences and seeds (1 to 8 of "1".."9" "A".."Z", what the PC game accepts) are
// both counted in bijective base N, so every PC seed has a button code and every code is a seed.
#pragma once
#include <stdint.h>

namespace seedcode {

constexpr int kButtons = 12, kMaxPresses = 12, kMaxSeed = 8, kSymbols = 35;

constexpr uint64_t countUpTo(int base, int len) {  // non-empty strings of at most len symbols
    uint64_t n = 0;
    for (int i = 0; i < len; i++) n = n * base + base;
    return n;
}
constexpr uint64_t kSeeds = countUpTo(kSymbols, kMaxSeed);
static_assert(countUpTo(kButtons, kMaxPresses) >= kSeeds);

struct Code { uint8_t button[kMaxPresses]; int count = 0; };

// Codes past the last seed wrap round, so those share a seed with a shorter or earlier code.
inline void toSeed(const Code& c, char out[kMaxSeed + 1]) {
    uint64_t v = 0;
    for (int i = 0; i < c.count; i++) v = v * kButtons + c.button[i] + 1;
    if (v > kSeeds) v = (v - 1) % kSeeds + 1;
    int n = 0;
    for (; v; v = (v - 1) / kSymbols) out[n++] = "123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[(v - 1) % kSymbols];
    out[n] = 0;
    for (int i = 0; i < n / 2; i++) { char t = out[i]; out[i] = out[n - 1 - i]; out[n - 1 - i] = t; }
}

inline Code fromSeed(const char* seed) {
    uint64_t v = 0;
    for (; *seed; seed++) v = v * kSymbols + (*seed <= '9' ? *seed - '1' : *seed - 'A' + 9) + 1;
    Code c;
    for (; v; v = (v - 1) / kButtons) c.button[c.count++] = uint8_t((v - 1) % kButtons);
    for (int i = 0; i < c.count / 2; i++) {
        uint8_t t = c.button[i]; c.button[i] = c.button[c.count - 1 - i]; c.button[c.count - 1 - i] = t;
    }
    return c;
}

}  // namespace seedcode
