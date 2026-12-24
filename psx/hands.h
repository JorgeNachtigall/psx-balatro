// The data behind poker hands: playing cards, the 12 hand types and their levels.
// Phases 1 (data) and 2 (detection) of docs/poker-hands.md; scoring (phase 3 on) is Run::playCards.
// Chips and mult are doubles everywhere, as in the game: never round or regroup them.
#pragma once
#include <stdint.h>
#include "texts.h"  // every name and text the game shows, from the user's copy (tools/texts.py)
#include "tables.h"  // the item ids and the numbers the rules use (tools/tables.py)

namespace run {

enum Suit : uint8_t { kHearts, kClubs, kDiamonds, kSpades };
constexpr uint8_t kJack = 11, kQueen = 12, kKing = 13, kAce = 14;  // the other ranks are their number
enum class Enhancement : uint8_t { None, Bonus, Mult, Wild, Glass, Steel, Stone, Gold, Lucky };
enum class Edition : uint8_t { None, Foil, Holographic, Polychrome, Negative };
enum class Seal : uint8_t { None, Red, Gold, Blue, Purple };

// The Jokers that change the rules below just by being owned; see Run::jokersChanged.
struct Owned { bool fourFingers = false, shortcut = false, smeared = false, pareidolia = false, splash = false; };

// How isSuit treats debuffed cards.
enum class SuitCheck : uint8_t { Normal, IgnoreDebuff, Flush };

struct Card {
    uint8_t rank = 2;  // 2..14
    Suit suit = kHearts;
    Enhancement enhancement = Enhancement::None;
    Edition edition = Edition::None;
    Seal seal = Seal::None;
    bool debuffed = false;        // set by bosses
    bool alwaysDebuffed = false;  // Run::debuffPlayed: no boss needed
    bool gone = false;            // destroyed: no one owns it
    bool spare = false;           // gone, and the screen is done with it (Run::gather): Run::addCard may give its id again
    bool playedThisAnte = false;  // for the boss that debuffs cards played this ante
    bool faceDown = false;        // drawn that way by a boss; still plays and scores as normal
    bool forced = false;          // the boss that forces a card: stays picked until played or discarded
    uint16_t age = 0;             // creation order: seeded picks and shuffles count by it
    int permanentChips = 0;       // only the chip-adding Joker raises it

    double chips() const { return isStone() ? 0 : rank == kAce ? 11 : rank >= kJack ? 10 : rank; }
    bool isStone() const { return enhancement == Enhancement::Stone; }
    int rankOf() const { return isStone() ? 0 : rank; }  // 0 = no rank, matches nothing
    bool isSuit(Suit s, SuitCheck check, const Owned& own) const {
        if (debuffed && check == SuitCheck::Normal) return false;
        if (isStone()) return false;
        if (enhancement == Enhancement::Wild && !(check == SuitCheck::Flush && debuffed)) return true;
        auto red = [](Suit x) { return x == kHearts || x == kDiamonds; };
        return suit == s || (own.smeared && red(suit) == red(s));
    }
    bool isFace(const Owned& own, bool fromBoss = false) const {
        if (debuffed && !fromBoss) return false;
        return own.pareidolia || (rankOf() >= kJack && rankOf() <= kKing);
    }
};

constexpr int kDeckSize = 52;  // at the start of a run
// Cards are drawn and named by id, suit*13 + (rank - 2); this is their place in the game's
// creation order: suits C D H S, ranks 2..9 A J K Q T. Cards added later have the next free ids, so come after.
constexpr int sortId(int id) {
    if (id >= kDeckSize) return id;
    constexpr int8_t suit[4] = {2, 0, 1, 3}, rank[13] = {0, 1, 2, 3, 4, 5, 6, 7, 12, 9, 11, 10, 8};
    return suit[id / 13] * 13 + rank[id % 13];
}
inline Card freshCard(int id) {
    Card c;
    c.rank = uint8_t(id % 13 + 2), c.suit = Suit(id / 13), c.age = uint16_t(sortId(id));
    return c;
}

// Best first, which is also the order they are detected in.
enum HandType : uint8_t {
    kFlushFive, kFlushHouse, kFiveOfAKind, kStraightFlush, kFourOfAKind, kFullHouse,
    kFlush, kStraight, kThreeOfAKind, kTwoPair, kPair, kHighCard, kHandTypes
};
struct HandDef { int chips, mult, chipsPerLevel, multPerLevel; bool secret; };  // names: kHandNames
constexpr HandDef kHandDefs[kHandTypes] = TABLE_HAND_DEFS;

// What 1 to 5 cards make. Sets of cards are bits: bit i = the i-th card given.
struct Detected {
    HandType type = kHighCard;
    uint8_t cards = 0;      // the ones forming the hand
    uint16_t contains = 0;  // every type they satisfy, bit = HandType
    bool royal = false;     // a Straight Flush shown as kRoyalFlushName
    bool has(HandType t) const { return contains >> t & 1; }
    const char* name() const { return royal ? kRoyalFlushName : kHandNames[type]; }
};

inline Detected detect(const Card* const* cards, int n, const Owned& own) {
    Detected out;
    if (n < 1) return out;
    const int need = own.fourFingers ? 4 : 5;

    uint8_t byRank[kAce + 1] = {};
    for (int i = 0; i < n; i++) if (cards[i]->rankOf()) byRank[cards[i]->rankOf()] |= 1 << i;
    // Groups of exactly k cards, highest rank first; five cards hold at most two.
    uint8_t same[6][2] = {};
    int groups[6] = {};
    for (int r = kAce; r >= 2; r--) {
        int k = __builtin_popcount(byRank[r]);
        if (k >= 2) same[k][groups[k]++] = byRank[r];
    }

    uint8_t flush = 0;
    constexpr Suit kFlushOrder[4] = {kSpades, kHearts, kClubs, kDiamonds};
    for (Suit s : kFlushOrder) {
        uint8_t m = 0;
        for (int i = 0; i < n; i++) if (cards[i]->isSuit(s, SuitCheck::Flush, own)) m |= 1 << i;
        if (__builtin_popcount(m) >= need) { flush = m; break; }
    }

    uint8_t straight = 0;
    bool found = false, gap = false;
    for (int pos = 1, length = 0; pos <= kAce; pos++) {  // the Ace is both 1 and 14
        uint8_t here = byRank[pos == 1 ? kAce : pos];
        if (here) length++, gap = false, straight |= here;
        else if (own.shortcut && !gap && pos != kAce) gap = true;
        else if (found) break;
        else length = 0, gap = false, straight = 0;
        if (length >= need) found = true;
    }
    if (!found) straight = 0;

    auto highest = [&] {
        auto key = [&](int i) {  // rank, then suit; Stone Cards below the rest
            constexpr uint8_t order[4] = {2, 1, 0, 3};  // S > H > C > D
            return cards[i]->rankOf() * 4 + order[cards[i]->suit];
        };
        int best = 0;
        for (int i = 1; i < n; i++)
            if (key(i) > key(best) || (key(i) == key(best) && cards[i]->age < cards[best]->age)) best = i;
        return uint8_t(1 << best);
    };

    // Asked best first, so the first one to match is the hand's type.
    auto match = [&](HandType t, bool yes, uint8_t with) {
        if (!yes) return;
        if (!out.contains) out.type = t, out.cards = with;
        out.contains |= 1 << t;
    };
    const uint8_t full = same[3][0] | same[2][0];
    const bool house = groups[3] && groups[2];
    match(kFlushFive, groups[5] && flush, same[5][0]);
    match(kFlushHouse, house && flush, full);
    match(kFiveOfAKind, groups[5], same[5][0]);
    match(kStraightFlush, flush && straight, flush | straight);
    match(kFourOfAKind, groups[4], same[4][0]);
    match(kFullHouse, house, full);
    match(kFlush, flush, flush);
    match(kStraight, straight, straight);
    match(kThreeOfAKind, groups[3], same[3][0]);
    match(kTwoPair, groups[2] == 2 || house, groups[2] == 2 ? same[2][0] | same[2][1] : full);
    match(kPair, groups[2], same[2][0]);
    match(kHighCard, true, highest());
    // Five of a Kind also holds Four, Four holds Three, and Three holds a Pair.
    if (out.has(kFiveOfAKind)) out.contains |= 1 << kFourOfAKind;
    if (out.has(kFourOfAKind)) out.contains |= 1 << kThreeOfAKind;
    if (out.has(kThreeOfAKind)) out.contains |= 1 << kPair;

    out.royal = out.type == kStraightFlush;
    for (int i = 0; i < n; i++) if ((out.cards >> i & 1) && cards[i]->rank < 10) out.royal = false;
    return out;
}

// What a run keeps about each hand type.
struct HandState {
    int level = 1;
    double chips = 0, mult = 0;
    int played = 0, playedThisRound = 0;
    bool visible = true;                  // secret hands stay hidden until first played
};
struct Hands {
    HandState state[kHandTypes];
    Hands() { for (int t = 0; t < kHandTypes; t++) state[t].visible = !kHandDefs[t].secret, addLevels(HandType(t), 0); }
    // set_level. No maximum; below level 1 only if something takes levels away without checking.
    void addLevels(HandType t, int amount) {
        HandState& s = state[t];
        const HandDef& d = kHandDefs[t];
        s.level = s.level + amount < 0 ? 0 : s.level + amount;
        double up = s.level - 1.0;
        s.chips = d.chips + d.chipsPerLevel * up, s.mult = d.mult + d.multPerLevel * up;
        if (s.chips < 0) s.chips = 0;
        if (s.mult < 1) s.mult = 1;
    }
};

}  // namespace run
