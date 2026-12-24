// Everything the shop sells besides Jokers: phase 1 of docs/shop-and-consumables.md. Every list is in the game's
// order, as seeded picks count by it. What each does is in shop.h; its text comes from the guide (build/setup.h).
#pragma once
#include "hands.h"

namespace run {

enum class Set : uint8_t { Joker, Tarot, Planet, Spectral, Voucher, Card, None };

// select: the most cards it takes from the hand, 0 = it takes none. makes: the enhancement it gives them.
struct TarotDef { uint8_t select = 0; Enhancement makes = Enhancement::None; };
constexpr TarotDef kTarotDefs[kTarots] = TABLE_TAROT_DEFS;
struct SpectralDef { uint8_t select = 0; Seal seal = Seal::None; };
constexpr SpectralDef kSpectralDefs[kSpectrals] = TABLE_SPECTRAL_DEFS;
// The Planets, named in kHandDefs, by the hand each levels up.
constexpr int kPlanets = kHandTypes;
constexpr HandType kPlanetHands[kPlanets] = TABLE_PLANET_HANDS;
constexpr int planetOf(HandType t) { int i = 0; while (kPlanetHands[i] != t) i++; return i; }

// Each is followed by its upgrade, so odd ones need the one before.

// Booster packs. The list has one entry per picture, and the same pack can fill several.
enum class PackKind : uint8_t { Arcana, Celestial, Standard, Buffoon, Spectral };
struct PackDef { PackKind kind; uint8_t size, cost, cards, choose; double weight; };  // size: 0 normal, 1 Jumbo, 2 Mega
constexpr PackDef kPackDefs[kPacks] = TABLE_PACK_DEFS;
constexpr PackDef packDef(int i) { return kPackDefs[i]; }
constexpr int firstPack(PackKind k, int size) { int i = 0; while (kPackDefs[i].kind != k || kPackDefs[i].size != size) i++; return i; }
constexpr int kBuffoonPack = firstPack(PackKind::Buffoon, 0);
// What the pack Tags open.
constexpr int kMegaArcana = firstPack(PackKind::Arcana, 2), kMegaCelestial = firstPack(PackKind::Celestial, 2),
              kMegaStandard = firstPack(PackKind::Standard, 2), kMegaBuffoon = firstPack(PackKind::Buffoon, 2),
              kSpectralPack = firstPack(PackKind::Spectral, 0);
static_assert(packDef(kMegaBuffoon).cards == 4 && packDef(kMegaBuffoon).choose == 2 && packDef(kSpectralPack).cards == 2);

struct TagDef { uint8_t minAnte = 0; };  // names and texts: kTagNames, kTagTexts; 0: from the start
constexpr TagDef kTagDefs[kTags] = TABLE_TAG_DEFS;

// In the game's order, as in kDecks.
// docs/challenges.md: an index into kChallengeDefs (G.CHALLENGES' order), kNoChallenge in a normal run. Its rules, by
// texts.py's CH_RULES order; a ban's set is run::Set, then these.
using Challenge = uint8_t;
constexpr Challenge kNoChallenge = 255;
enum ChRule : uint8_t {
    kNoReward, kNoRewardSpecific, kNoExtraHandMoney, kNoInterest, kChipsDollarCap, kFlippedCards, kMinusHandSizePerXDollar,
    kAllEternal, kDebuffPlayedCards, kSetEternalAnte, kSetJokerSlotsAnte, kInflationRule, kDiscardCost, kNoShopJokers
};
enum ChMod : uint8_t { kModHands, kModDiscards, kModHandSize, kModJokerSlots, kModConsumableSlots, kModDollars, kModRerollCost };
constexpr int kBanPack = 5, kBanTag = 6, kBanBlind = 7;

// docs/challenges-menu.md 5.1: its deck. Whether rank r (0 is the 2) comes twice, and its card for a fresh id.
constexpr bool challengeFace(const ChallengeDef& c, int r) { return (c.deck & 1) && r >= 9 && r <= 11; }
inline Card challengeCard(const ChallengeDef& c, int id) {
    Card x = freshCard(id);
    if (c.deck & 2) x.enhancement = Enhancement::Glass;
    if ((c.deck & 4) && x.rank >= kJack && x.rank <= kKing) x.enhancement = Enhancement::Stone;
    if (c.deck & 8) x.seal = Seal::Red;
    return x;
}

constexpr int setSize(Set s) {
    return s == Set::Joker ? kJokerIds : s == Set::Tarot ? kTarots : s == Set::Planet ? kPlanets : s == Set::Spectral ? kSpectrals : s == Set::Voucher ? kVouchers : 0;
}

}  // namespace run
