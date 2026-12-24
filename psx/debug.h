// The game's side of tools/dbg.py. The host finds this block in RAM by its magic (through the
// emulator's web server), queues button presses in it, and reads the game state back as JSON.
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include "psyqo/xprintf.h"

namespace debug {

// Layout shared with tools/dbg.py.
struct Mailbox {
    char magic[8];
    uint32_t seq, ack;     // the host bumps seq; the game sets ack = seq once json is written
    uint16_t wait, count;  // extra frames to run after the presses; number of presses
    uint8_t buttons[64];   // psyqo::SimplePad::Button values
    uint8_t jokers;        // 0 = leave them, else replace them with this many - 1
    uint8_t jokerIds[10];  // run::JokerId
    uint8_t boss;          // 0 = leave it, else go to this BlindId + 1's select screen
    uint8_t editions[10];  // of those Jokers: run::Edition, then bits 3..6 Eternal, Perishable, Rental, expired
    uint16_t cardCount, cards[8];  // put these in the hand, from the left; bits: rank 4, suit 2, enhancement 4, edition 2, seal 3
    uint16_t plasma;       // 1 = play the current run by the rules of the deck that balances chips and mult
    uint16_t money;        // 0 = leave it, else have this many dollars + 1
    uint16_t pack;         // 0 = none, else open this pack + 1 (run::packDef), from the blind select or shop
    uint16_t item;         // 0 = none, else run::Set * 256 + id + 1: the pack's first offer on the pack screen, else one more in the tray
    uint16_t profOp, profArg;  // profile: 1 unlock all, 2 a fresh profile, 3 + prof::Stat: set that career stat to profArg, 40 challenges open, 41 those done
    uint32_t jsonAt;       // the RAM address of the JSON (kJsonMax bytes): it lives in scratch, not here, to save RAM
};
constexpr int kJsonMax = 12288;  // tools/dbg.py JSON_MAX: 40 Jokers took more than 8 KB
extern volatile Mailbox g_mailbox;
volatile Mailbox g_mailbox = {{'B', 'J', 'D', 'B', 'G', '0', '0', '8'}, 0, 0, 0, 0, {}, 0, {}, 0, {}, 0, {}, 0, 0, 0, 0, 0, 0, 0};
inline volatile char* g_json = nullptr;  // set by the game at boot, with g_mailbox.jsonAt

// Appends to the JSON, dropping whatever doesn't fit (dbg.py then reports invalid JSON).
struct Json {
    int n = 0;
    void add(const char* f, ...) {
        char buf[128];
        va_list ap;
        va_start(ap, f);
        vsnprintf(buf, sizeof(buf), f, ap);
        va_end(ap);
        for (const char* s = buf; *s && n < kJsonMax - 1; s++) g_json[n++] = *s;
        g_json[n] = 0;
    }
};

}  // namespace debug
