// The first-run tutorial (docs/tutorial.md): which part of Jimbo's dialogue starts when, its steps, and what Skip marks.
// The texts are the game's own, generated into texts.h at build time.
#pragma once
#include <stdint.h>
#include "texts.h"

namespace tut {

enum Part : uint8_t { kSmallBlind, kFirstHand, kFirstHand2, kFirstHand3, kFirstHand4, kShop, kBigBlind, kSecondHand, kParts, kNone = kParts };
// What ends a step: Next, or the game button it waits for.
enum Act : uint8_t { kNext, kSelectBlind, kRunInfo, kPlay, kDiscard, kBuy, kUse, kLeaveShop };
struct Step { const char* const* lines; uint8_t count; Act act; };
template <int N> constexpr Step step(const char* const (&lines)[N], Act act = kNext) { return {lines, N, act}; }

inline constexpr Step kSteps[] = {
    step(t_sb_1), step(t_sb_2), step(t_sb_3), step(t_sb_4, kSelectBlind),
    step(t_fh_1), step(t_fh_2), step(t_fh_3, kRunInfo),
    step(t_fh_4), step(t_fh_5, kPlay),
    step(t_fh_6, kDiscard),
    step(t_fh_7), step(t_fh_8),
    step(t_s_1), step(t_s_2, kBuy), step(t_s_3), step(t_s_4), step(t_s_5), step(t_s_6, kBuy), step(t_s_7), step(t_s_8),
    step(t_s_9), step(t_s_10), step(t_s_11), step(t_s_12, kLeaveShop),
    step(t_bb_1), step(t_bb_2), step(t_bb_3), step(t_bb_4), step(t_bb_5, kSelectBlind),
    step(t_sh_1), step(t_sh_2), step(t_sh_3, kUse),
};
inline constexpr uint8_t kFirst[kParts + 1] = {0, 4, 7, 9, 10, 12, 24, 29, 32};  // each part's first step, then the end
static_assert(kFirst[kParts] == sizeof(kSteps) / sizeof(kSteps[0]));

// Kept on the memory card with the run, and when a run is lost. shortcut: the original keeps it in the settings, shared
// by the profiles; there is one profile here and no settings file yet.
struct State {
    uint16_t started = 0, finished = 0;  // bits by Part: started when it begins, finished when its last step is gone
    bool complete = false, firstHandDone = false;
    bool has(Part p) const { return started >> p & 1; }
    bool done(Part p) const { return finished >> p & 1; }
    void begin(Part p) { started |= 1 << p; if (p == kFirstHand4) firstHandDone = true; }
    // Skip marks the section started, not finished: so skipping the second blind's means no second hand's this run.
    void skip(Part p) {
        if (p >= kFirstHand && p <= kFirstHand4) for (int q = kFirstHand; q <= kFirstHand4; q++) begin(Part(q));
        if (p == kSecondHand) finished |= 1 << p;
    }
};

// Where the game is, for the controller. selecting: cards dealt and waiting for the player.
struct Moment { bool blindSelect, selecting, shop; int round; };

// Phase 5: the part to start now, or kNone; completes the tutorial once the second hand's is over. One part at a time:
// the original can start two together (its quirk 4, a one-hand first blind), and their bubbles collide.
inline Part next(State& s, const Moment& m) {
    if (s.complete) return kNone;
    if (m.blindSelect && !s.has(kSmallBlind)) return kSmallBlind;
    if (m.blindSelect && !s.has(kBigBlind) && m.round > 0) return kBigBlind;
    if (m.selecting && !s.has(kSecondHand) && s.done(kBigBlind)) return kSecondHand;
    if (s.done(kSecondHand)) { s.complete = true; return kNone; }
    if (!s.firstHandDone && m.selecting) {
        if (!s.has(kFirstHand)) return kFirstHand;
        for (int p = kFirstHand2; p <= kFirstHand4; p++) if (!s.has(Part(p)) && s.done(Part(p - 1))) return Part(p);
    }
    if (m.shop && !s.has(kShop)) return kShop;
    return kNone;
}

}  // namespace tut
