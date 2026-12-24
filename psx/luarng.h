// Bit-exact port of the game's seeded shuffle: pseudohash / pseudoseed / pseudoshuffle
// (functions/misc_functions.lua) on top of LuaJIT 2.1's math.random (lib_math.c, Tausworthe
// TW223). Everything is IEEE double; the PS1 has no FPU, so gcc runs these through libgcc's
// software floating point. Only used a few times per round, so the cost doesn't matter.
// Random::step and Random::seed follow LuaJIT 2.1's lib_math.c, which carries this notice:
//   LuaJIT -- a Just-In-Time Compiler for Lua. https://luajit.org/
//   Copyright (C) 2005-2023 Mike Pall. All rights reserved.
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
//   documentation files (the "Software"), to deal in the Software without restriction, including without limitation
//   the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
//   permit persons to whom the Software is furnished to do so, subject to the following conditions:
//   The above copyright notice and this permission notice shall be included in all copies or substantial portions of
//   the Software.
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
//   THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
//   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
//   SOFTWARE.
#pragma once
#include <stdint.h>
#include "rng.h"  // the hash's constants and the stream names (RK_ ids), read from the game (tools/rng.py)
// The RK_ ids our code uses were chosen against this list: another game version gives another list, and must fail here.
static_assert(kRngListHash == 0x7a32e758u, "build/rng.h comes from another game version: its RK_ stream ids may mean other names");

namespace luarng {

constexpr double kPi = 3.14159265358979323846, kE = 2.7182818284590452354;

// No libc on the PS1 build: the few string helpers this needs.
inline int len(const char* s) { int n = 0; while (s[n]) n++; return n; }
inline bool same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }
inline bool starts(const char* s, const char* p) { while (*p && *s == *p) s++, p++; return !*p; }
inline void copy(char* d, const char* s, int max) { int i = 0; for (; i < max - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }

inline uint64_t bits(double d) { uint64_t u; __builtin_memcpy(&u, &d, 8); return u; }
inline double fromBits(uint64_t u) { double d; __builtin_memcpy(&d, &u, 8); return d; }

// floor for |x| < 2^52 (all we ever see), as lj_vm_floor.
inline double floor(double x) {
    double t = double(int64_t(x));
    return t > x ? t - 1.0 : t;
}
// Lua's a % 1 = a - floor(a).
inline double mod1(double a) { return a - floor(a); }

// Just enough unsigned 128-bit maths for round13.
struct U128 {
    uint64_t hi, lo;
    U128 shr(int n) const {
        if (n == 0) return *this;
        if (n >= 128) return {0, 0};
        if (n >= 64) return {0, hi >> (n - 64)};
        return {hi >> n, (lo >> n) | (hi << (64 - n))};
    }
    U128 shl(int n) const {
        if (n == 0) return *this;
        if (n >= 128) return {0, 0};
        if (n >= 64) return {lo << (n - 64), 0};
        return {(hi << n) | (lo >> (64 - n)), lo << n};
    }
    U128 sub(U128 b) const { return {hi - b.hi - (lo < b.lo), lo - b.lo}; }
    int cmp(U128 b) const { return hi != b.hi ? (hi < b.hi ? -1 : 1) : lo != b.lo ? (lo < b.lo ? -1 : 1) : 0; }
};

// 64 x 64 -> 128 bit multiply.
inline U128 mul(uint64_t a, uint64_t b) {
    uint64_t a0 = a & 0xffffffff, a1 = a >> 32, b0 = b & 0xffffffff, b1 = b >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xffffffff) + (p10 & 0xffffffff);
    return {p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32), (p00 & 0xffffffff) | (mid << 32)};
}

// For 0 <= x < 1024, as the game's 13-decimal print and parse: round x to 13 decimals exactly as
// printf does (round half to even on the exact binary value), then back to the nearest double.
inline double round13(double x) {
    uint64_t u = bits(x);
    int e = int(u >> 52 & 0x7ff);
    if (e == 0) return 0.0;  // zero (or subnormal, which rounds to zero)
    uint64_t m = (u & ((1ull << 52) - 1)) | (1ull << 52);
    int shift = 1075 - e;  // x = m / 2^shift; shift >= 43 since x < 1024
    U128 p = mul(m, 10000000000000ull);  // x * 10^13 = p / 2^shift
    U128 q = p.shr(shift);
    U128 rem = p.sub(q.shl(shift));
    U128 half = U128{0, 1}.shl(shift - 1);
    int c = rem.cmp(half);
    uint64_t n = q.lo;
    if (c > 0 || (c == 0 && (n & 1))) n++;
    return double(n) / 1e13;  // n and 1e13 are exact doubles, so this is correctly rounded
}

// The game's string hash.
inline double pseudohash(const char* s) {
    double num = 1;
    for (int i = len(s); i >= 1; i--)
        num = mod1((kHashStep / num) * double(uint8_t(s[i - 1])) * kPi + kPi * double(i));
    return num;
}

// LuaJIT's math.random state.
struct Random {
    uint64_t gen[4];
    uint64_t step() {
        uint64_t z, r = 0;
#define TW223_GEN(i, k, q, s) \
        z = gen[i]; \
        z = (((z << q) ^ z) >> (k - s)) ^ ((z & (~0ull << (64 - k))) << s); \
        r ^= z; gen[i] = z;
        TW223_GEN(0, 63, 31, 18)
        TW223_GEN(1, 58, 19, 28)
        TW223_GEN(2, 55, 24, 7)
        TW223_GEN(3, 47, 21, 8)
#undef TW223_GEN
        return (r & 0x000fffffffffffffull) | 0x3ff0000000000000ull;
    }
    // math.randomseed(d)
    void seed(double d) {
        uint32_t r = 0x11090601;  // 64-k[i] as four 8 bit constants
        for (int i = 0; i < 4; i++) {
            uint64_t m = 1ull << (r & 255);
            r >>= 8;
#ifdef LUARNG_FUSED  // only for tools/compare.py: a LuaJIT built for ARM rounds once here, the PC game twice
            d = __builtin_fma(d, kPi, kE);
#else
            d = d * kPi + kE;
#endif
            uint64_t u = bits(d);
            if (u < m) u += m;  // ensure k[i] MSB of u[i] are non-zero
            gen[i] = u;
        }
        for (int i = 0; i < 10; i++) step();
    }
    double random() { return fromBits(step()) - 1.0; }      // math.random()
    int random(int n) { return int(floor(random() * n)) + 1; }  // math.random(n)
    int random(int lo, int hi) { return int(floor(random() * (hi - lo + 1.0))) + lo; }
};

// The run's random state: the run seed, its hash, and one advancing state per key.
struct Seeds {
    char seed[9] = {};
    double hashed = 0;
    static constexpr int kName = 32;  // the longest: a Spectral card's source, with the ante and the resample suffix
    struct Key { char name[kName]; double v; };
    // A key read back from a save (save.h) keeps only an id of its name: name[0] is kLoaded, then the id's 8 bytes.
    // shortcut: two names with one id would share a stream; at 512 keys that is about 1 run in 10^14.
    static constexpr char kLoaded = 1;
    static uint64_t id(const char* s) {  // FNV-1a over what copy() keeps of the name, then the ante in the low byte
        uint64_t h = 14695981039346656037ull;
        for (int i = 0; i < kName - 1 && s[i]; i++) h = (h ^ uint8_t(s[i])) * 1099511628211ull;
        return h << 8 | anteOf(s);
    }
    // The ante a stream's name carries: the 5 of a name made of a word, an ante 5 and more words. 0 for a stream that lasts
    // the whole run. May read too high (a source ending in ante 1, then a 5, reads 15), never too low, so a stream still wanted is never dropped.
    static uint8_t anteOf(const char* s) {
        auto digit = [](char c) { return c >= '0' && c <= '9'; };
        int e = 0;
        while (s[e] && !starts(s + e, RK_1034)) e++;  // the resample suffix
        const bool rarity = starts(s, RK_2210);
        if (rarity) for (e = 6; digit(s[e]);) e++;
        int b = e, n = 0;
        while (b > 0 && digit(s[b - 1])) b--;
        if (e == 6 && s[0] == 'J' && s[5] == '4') return 0;  // the Legendary rarity's stream: no ante in it
        while (b < e) n = n * 10 + s[b++] - '0';
        return uint8_t(n > 255 ? 0 : n);
    }
    static uint8_t anteOf(const Key& k) { return k.name[0] == kLoaded ? uint8_t(k.name[1]) : anteOf(k.name); }  // the id's low byte comes first
    // Full: drops the streams of the lowest ante. They are never asked for again: only the two Vouchers that take an ante back lower the
    // ante, once each, and the last three antes with the lasting streams come nowhere near kKeys.
    void dropOldest() {
        int low = 256, n = 0;
        for (int i = 0; i < count; i++) if (const int a = anteOf(keys[i]); a && a < low) low = a;
        for (int i = 0; i < count; i++) if (anteOf(keys[i]) != low) keys[n++] = keys[i];
        count = n < kKeys ? n : kKeys - 1;
    }
    static uint64_t id(const Key& k) {
        uint64_t h;
        if (k.name[0] != kLoaded) return id(k.name);
        __builtin_memcpy(&h, k.name + 1, 8);
        return h;
    }
    static constexpr int kKeys = 512;
#ifdef LUARNG_KEYS_ELSEWHERE
    Key* keys;  // kKeys of them, not zeroed (count says how many are real); the owner sets it. Don't copy a Seeds here.
#else
    Key keys[kKeys] = {};
#endif
    int count = 0;

    void set(const char* s) {
        copy(seed, s, 9);
        hashed = pseudohash(seed);
        count = 0;
    }
    // The game's per-key seed.
    double pseudoseed(const char* key) {
        int i = 0;
        uint64_t h = 0;  // key's id, worked out only if a loaded key needs it: 64-bit sums are slow here
        for (; i < count; i++) {
            if (keys[i].name[0] != kLoaded) { if (same(keys[i].name, key)) break; continue; }
            if (!h) h = id(key);
            uint64_t k;
            __builtin_memcpy(&k, keys[i].name + 1, 8);
            if (k == h) break;
        }
        if (i == count) {
            if (count == kKeys) dropOldest();
            i = count++;
            char buf[kName + 9];
            copy(buf, key, kName);
            copy(buf + len(buf), seed, 9);
            copy(keys[i].name, key, kName);
            keys[i].v = pseudohash(buf);
        }
        double v = round13(mod1(kSeedAdd + keys[i].v * kSeedMul));
        keys[i].v = v < 0 ? -v : v;
        return (keys[i].v + hashed) / 2;
    }

    // A keyed roll: every roll reseeds the generator and takes its first number. Each key is its
    // own stream, so a roll that isn't needed must not be made, or that stream falls out of step.
    double roll(const char* key) {
        Random rng;
        rng.seed(pseudoseed(key));
        return rng.random();  // 0 <= u < 1
    }
    int roll(const char* key, int lo, int hi) { return int(floor(roll(key) * (hi - lo + 1.0))) + lo; }
    // luck in n. luck: 1, doubled by each Joker that doubles odds.
    bool chance(const char* key, int n, double luck) { return roll(key) < luck / n; }
};

// The game's seeded shuffle over n items already in sort_id order.
inline void pseudoshuffle(uint8_t* list, int n, double seed) {
    Random rng;
    rng.seed(seed);
    for (int i = n; i >= 2; i--) {
        int j = rng.random(i);
        uint8_t t = list[i - 1]; list[i - 1] = list[j - 1]; list[j - 1] = t;
    }
}

// Known answers for our own seeds and keys, recorded from the host build (which tools/compare.py checks against the
// game's Lua). Returns 0 if this build computes them bit for bit, else the
// first step that differs.
// s: scratch, 20 KB, given by the caller: on the PS1 stack it ran into the heap at boot.
inline int selfTest(Seeds& s) {
    s.set("SELFTST1");
    if (bits(s.hashed) != 0x3fd4068a9d9b9000ull) return 1;
    double p = s.pseudoseed("ka");
    if (bits(p) != 0x3fdd929379f80f5full) return 2;
    Random r;
    r.seed(p);
    if (r.step() != 0x3ff02f19521b1129ull) return 3;
    uint8_t l[52];
    for (int i = 0; i < 52; i++) l[i] = uint8_t(i);
    pseudoshuffle(l, 52, p);
    static constexpr uint8_t kWant[8] = {50, 18, 17, 7, 20, 37, 21, 51};
    for (int i = 0; i < 8; i++) if (l[i] != kWant[i]) return 4;
    s.set("TEST");
    if (s.roll("kb") != 0.81881314203376432 || s.roll("kc", 0, 23) != 5) return 5;
    s.set("7LB2WVPK");  // this one also comes out wrong if multiply-adds are fused
    if (s.hashed != 0.17691054639954018 || s.roll("kd") != 0.85957812805961753) return 6;
    return 0;
}
inline int selfTest() { static Seeds s; return selfTest(s); }  // the host tests

}  // namespace luarng
