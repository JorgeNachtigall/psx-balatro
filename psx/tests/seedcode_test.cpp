// Host test: c++ -std=c++20 -o /tmp/t psx/tests/seedcode_test.cpp && /tmp/t   (or `make test`)
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include "../seedcode.h"
using namespace seedcode;

static void roundTrip(const char* seed) {
    char out[9];
    Code c = fromSeed(seed);
    assert(c.count >= 1 && c.count <= kMaxPresses);
    toSeed(c, out);
    assert(!strcmp(out, seed));
}

int main() {
    for (const char* s : {"1", "Z", "11", "SEEDCODE", "11111111", "ZZZZZZZZ"}) roundTrip(s);
    std::mt19937 rng(1);
    for (int n = 0; n < 200000; n++) {
        char s[9] = {};
        int len = 1 + rng() % 8;
        for (int i = 0; i < len; i++) s[i] = "123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[rng() % 35];
        roundTrip(s);
        Code c;  // any code gives a seed of 1..8 characters
        c.count = 1 + rng() % 12;
        for (int i = 0; i < c.count; i++) c.button[i] = rng() % 12;
        toSeed(c, s);
        assert(strlen(s) >= 1 && strlen(s) <= 8);
        roundTrip(s);
    }
    Code top;
    top.count = 12;
    memset(top.button, 11, 12);
    char s[9];
    toSeed(top, s);
    roundTrip(s);
    puts("seedcode ok");
}
