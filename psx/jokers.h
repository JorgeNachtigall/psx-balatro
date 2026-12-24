// The Jokers: phase 5 of docs/poker-hands.md. resolve() finds which Joker really answers (the copying Jokers);
// Run asks them step by step while a hand scores: before, onCard, retriggers, onHeld, onTurn.
#pragma once
#include "hands.h"

namespace run {

// Applied in this order: + chips, + mult, money, x mult. Money waits in Run::pending. say: a word for the screen.
struct Answer { double mult = 0, chips = 0, xmult = 1; int money = 0; const char* say = nullptr; };

// The by-type Jokers answer `main` if the hand contains `needs`, whatever it is played as.
struct JokerDef { HandType needs = kHandTypes; Answer main = {}; };  // names: jokerName
constexpr JokerDef kJokerDefs[kJokerIds] = TABLE_JOKER_DEFS;

// For sale, but without its effect: none any more. Kept while psx/main.cpp still asks.
constexpr bool waiting(JokerId) { return false; }

// What the shop needs to know of each, in the order above. order: its place in the collection, which is how seeded
// picks count. Not every Joker can be Eternal or Perishable; some only appear once the deck has a card they need.
enum : uint8_t { kCommon = 1, kUncommon, kRare, kLegendary };
struct JokerSale { uint8_t order, rarity, cost; bool eternal = true, perishable = true; Enhancement needs = Enhancement::None; };
constexpr JokerSale kJokerSales[kJokerIds] = TABLE_JOKER_SALES;
static_assert(sizeof(kJokerSales) / sizeof(kJokerSales[0]) == kJokerIds);
inline const char* jokerName(int id) { return kJokerNames[id]; }  // JokerId is collection order

struct Joker {
    JokerId id = J_006;
    bool debuffed = false, faceDown = false;  // by the bosses that debuff a Joker or flip them
    uint16_t age = 0;                         // creation order, which seeded picks and shuffles start from
    Answer stored = {};                       // what it has grown to, paid on its `main` turn
    HandType wants = kHighCard;               // the Joker that pays for one hand type
    Edition edition = Edition::None;
    int since = 0;                            // Run::handsTotal when it arrived, for the Joker that acts every few hands
    uint8_t uses = J_102_extra;  // hands left on the one that runs out; discards left on the one that grows with discards
    bool leaving = false;                     // destroyed, and gone at the next Run::sweep
    bool pinned = false;                      // the challenge that pins it leftmost (Run::pinLeft)
    bool eternal = false, rental = false;     // stickers; expired: a Perishable one whose rounds are up
    bool perishable = false, expired = false;
    uint8_t rounds = GAME_perishable_rounds;  // rounds left on a sticker that wears off
    int extra = 0;                            // added to what it sells for, by the Jokers that raise sell values
};

constexpr int kMaxJokers = 64;  // in all, Negative ones included; no new one can come past that
struct Jokers {
    Joker list[kMaxJokers];  // left to right
    int count = 0;
    uint16_t made = kDeckSize;  // creation numbers given out: playing cards, Jokers and consumables share them

    Joker fresh(JokerId id) {
        Joker j{.id = id, .age = made++};
        if (id == J_050) j.stored.chips = J_050_extra_chips;
        if (id == J_097) j.stored.mult = J_097_mult;
        if (id == J_100) j.stored.xmult = J_100_Xmult;
        if (id == J_148) j.uses = J_148_extra_discards;
        if (id == J_137) j.uses = 0;  // rounds held
        if (id == J_074) j.stored.chips = J_074_extra_dollars;  // dollars paid
        if (id == J_080) j.stored.chips = J_080_extra_h_size;   // hand size
        return j;
    }
    bool add(const Joker& j) { return count < kMaxJokers && (list[count++] = j, true); }
    bool add(JokerId id) { return count < kMaxJokers && add(fresh(id)); }
    void remove(int i) { for (count--; i < count; i++) list[i] = list[i + 1]; }
    // own(): having two is no better than one, and a copier doesn't own what it copies.
    bool own(JokerId id) const { return working(id) > 0; }
    int working(JokerId id) const {
        int n = 0;
        for (int i = 0; i < count; i++) n += list[i].id == id && !list[i].debuffed;
        return n;
    }
    void sortByAge() {
        for (int i = 1; i < count; i++)
            for (int j = i; j > 0 && list[j - 1].age > list[j].age; j--) { Joker t = list[j]; list[j] = list[j - 1]; list[j - 1] = t; }
    }
    // Which Joker answers for the i-th one; index -1 = none. Growth belongs to the owner: skip it when `copy`.
    struct Resolved { int index = -1; bool copy = false; };
    Resolved resolve(int i) const {
        bool copy = false;
        for (int hops = 0; !list[i].debuffed && (list[i].id == J_123 || list[i].id == J_138); copy = true) {
            int target = list[i].id == J_123 ? i + 1 : 0;
            if (target == count || target == i || ++hops > count + 1) return {};
            i = target;
        }
        if (list[i].debuffed) return {};
        return {i, copy};
    }
};

}  // namespace run
