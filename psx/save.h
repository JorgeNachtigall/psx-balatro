// A run as bytes, for the memory card: the Run as it lies in memory, and every seeded stream used so far, so what comes next
// is what would have come. Head::build is kLayout (build/layout.h, tools/layout.py), a hash of how the saved records are laid
// out and of their enums: any build with the same layout reads the save, and a layout change refuses it in check().
// The Run's few pointers (texts for the screen) don't survive a new build: read() clears them.
#pragma once
#include <stddef.h>
#include "run.h"
#include "tutorial.h"

namespace save {

struct Head {
    char magic[4];
    uint32_t build, sum, size;
    uint16_t streams;
    uint8_t deck, screen;  // the screen to come back to, as the caller numbers them
    int8_t opening;        // the pack of the shop being opened when this was saved, or -1
    uint8_t cards;         // the Run's idsUsed: how many cards it holds
    tut::State tut;        // read whenever magic and build match, even with no run after them
};

inline uint32_t sum(const uint8_t* p, uint32_t n) {  // FNV-1a
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}
// How many bytes it took, 0 if it doesn't fit.
// The Run goes in four parts, leaving out the cards not given out yet and the last hand's beats (only the screen reads them,
// and read() drops them): every byte costs time on the card.
constexpr uint32_t kCardsAt = offsetof(run::Run, cards), kCardsEnd = kCardsAt + sizeof(run::Run::cards);
constexpr uint32_t kBeatsAt = offsetof(run::Run, last) + offsetof(run::HandResult, beats), kBeatsEnd = kBeatsAt + sizeof(run::HandResult::beats);
static_assert(kCardsEnd <= kBeatsAt);
constexpr uint32_t runBytes(int idsUsed) { return sizeof(run::Run) - (run::kMaxCards - idsUsed) * sizeof(run::Card) - sizeof(run::HandResult::beats); }
// What a saved byte means where its layout alone doesn't say: tools/layout.py hashes this line into kLayout. Bump it when that
// changes, so older saves are refused. 2: a stream's id carries its ante in the low byte (luarng.h Seeds::id).
constexpr int kSaveFormat = 3;  // 3: the beats left out
// A stream as saved: its name's id (Seeds::id) and its state, 16 bytes where the name would take 40.
constexpr uint32_t kStream = 8 + sizeof(double);
// The most a run can need: 64 Jokers, 240 cards and all 512 streams, about 26.4 KB, so 4 blocks of the card with the title
// and the icon. The file takes only the blocks its size needs (MainScene::blocks): a usual run keeps to two.
constexpr int kMax = (sizeof(Head) + runBytes(run::kMaxCards) + sizeof(luarng::Seeds::seed) + sizeof(luarng::Seeds::hashed) +
                      luarng::Seeds::kKeys * kStream + 3) & ~3;
inline int write(uint8_t* out, const run::Run& r, const luarng::Seeds& s, uint32_t build, Head h) {
    const uint32_t fixed = sizeof(h) + runBytes(r.idsUsed) + sizeof(s.seed) + sizeof(s.hashed), streams = uint32_t(s.count) * kStream;
    if (fixed + streams > kMax) return 0;
    uint8_t* p = out + sizeof(h);
    auto put = [&](const void* from, uint32_t n) { __builtin_memcpy(p, from, n), p += n; };
    const auto* bytes = reinterpret_cast<const uint8_t*>(&r);
    put(bytes, kCardsAt), put(r.cards, r.idsUsed * sizeof(run::Card)), put(bytes + kCardsEnd, kBeatsAt - kCardsEnd), put(bytes + kBeatsEnd, sizeof(r) - kBeatsEnd);
    put(s.seed, sizeof(s.seed)), put(&s.hashed, sizeof(s.hashed));
    for (int i = 0; i < s.count; i++) { const uint64_t k = luarng::Seeds::id(s.keys[i]); put(&k, 8), put(&s.keys[i].v, 8); }
    h.cards = uint8_t(r.idsUsed);
    __builtin_memcpy(h.magic, "BJRN", 4);
    h.build = build, h.size = fixed + streams, h.streams = uint16_t(s.count), h.sum = sum(out + sizeof(h), h.size - sizeof(h));
    __builtin_memcpy(out, &h, sizeof(h));
    return int(h.size);
}
// Whether these bytes are a whole save of this build.
inline bool check(const uint8_t* in, uint32_t build, Head& h) {
    __builtin_memcpy(&h, in, sizeof(h));
    return !__builtin_memcmp(h.magic, "BJRN", 4) && h.build == build && h.streams <= luarng::Seeds::kKeys && h.size <= kMax &&
           h.cards <= run::kMaxCards && h.size == sizeof(h) + runBytes(h.cards) + sizeof(luarng::Seeds::seed) + sizeof(luarng::Seeds::hashed) + h.streams * kStream &&
           h.sum == sum(in + sizeof(h), h.size - sizeof(h));
}
inline bool read(const uint8_t* in, run::Run& r, luarng::Seeds& s, uint32_t build, Head& h) {
    if (!check(in, build, h)) return false;
    const uint8_t* p = in + sizeof(h);
    auto get = [&](void* to, uint32_t n) { __builtin_memcpy(to, p, n), p += n; };
    auto* bytes = reinterpret_cast<uint8_t*>(&r);
    get(bytes, kCardsAt), get(r.cards, h.cards * sizeof(run::Card)), get(bytes + kCardsEnd, kBeatsAt - kCardsEnd), get(bytes + kBeatsEnd, sizeof(r) - kBeatsEnd);
    get(s.seed, sizeof(s.seed)), get(&s.hashed, sizeof(s.hashed));
    for (int i = 0; i < h.streams; i++) s.keys[i].name[0] = luarng::Seeds::kLoaded, get(s.keys[i].name + 1, 8), get(&s.keys[i].v, 8);
    s.count = h.streams;
    // The pointers (tools/layout.py CLEARED): only the screen reads them, for what has just happened, which a resumed run hasn't.
    r.noteCount = 0, r.last.beatCount = 0;
    for (run::Note& n : r.notes) n.who = n.what = nullptr;
    for (run::Beat& b : r.last.beats) b.say = nullptr;
    for (run::Joker& j : r.jokers.list) j.stored.say = nullptr;
    for (run::Joker& j : r.last.jokers.list) j.stored.say = nullptr;
    for (run::Offer& o : r.shelf) o.joker.stored.say = nullptr;
    for (run::Offer& o : r.offers) o.joker.stored.say = nullptr;
    return true;
}

}  // namespace save
