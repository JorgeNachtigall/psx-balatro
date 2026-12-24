// The shop, consumables, packs, vouchers and Tags: Run's other half. Follows docs/shop-and-consumables.md phase by
// phase. Nothing is drawn here; tests/shop_test.cpp and tools/compare_shop.py check it on the host.
#pragma once
#include "run.h"

namespace run {

// A stream's name, built from its parts.
struct Key {
    char s[luarng::Seeds::kName] = {};
    Key(const char* a) { *this + a; }
    Key& operator+(const char* b) { int n = luarng::len(s); luarng::copy(s + n, b, int(sizeof(s)) - n); return *this; }
    Key& operator+(int v) { char d[8]; return *this + formatNumber(d, v, false); }
    operator const char*() const { return s; }
};
constexpr const char* kSetNames[] = {RK_0557, RK_0892, RK_0719, RK_0856, RK_0994, RK_0265, ""};

inline const char* itemName(Set set, int id) {
    switch (set) {
        case Set::Joker: return jokerName(id);
        case Set::Tarot: return kTarotNames[id];
        case Set::Planet: return kPlanetNames[id];
        case Set::Spectral: return kSpectralNames[id];
        case Set::Voucher: return kVoucherNames[id];
        default: return "";
    }
}

// --- Limits that vouchers, decks and Jokers change ---------------------------------------------------------------
inline int Run::jokerSlots() const {
    int n = mod(kModJokerSlots, START_joker_slots) - slotsLost + DK_05_joker_slot * (deck == DK_05) + DK_12_joker_slot * (deck == DK_12) + redeemed(VO_24);
    for (int i = 0; i < jokers.count; i++) n += jokers.list[i].edition == Edition::Negative;
    return n;
}
inline int Run::itemSlots() const {
    int n = mod(kModConsumableSlots, START_consumable_slots) + redeemed(VO_09) + DK_07_consumable_slot * (deck == DK_07) + usingNegative;
    for (int i = 0; i < itemCount; i++) n += items[i].negative;
    return n;
}
inline int Run::handsEach() const {
    const int n = mod(kModHands, kHandsPerRound) + DK_02_hands * (deck == DK_02) + VO_13_extra * redeemed(VO_13) + VO_14_extra * redeemed(VO_14) - VO_27_extra * redeemed(VO_27) +
                  DK_05_hands * (deck == DK_05) + J_111_extra_h_plays * jokers.working(J_111);
    return n < 1 ? 1 : n;
}
inline int Run::discardsEach() const {
    const int n = mod(kModDiscards, kDiscardsPerRound) + DK_01_discards * (deck == DK_01) - (stake >= 5) + VO_15_extra * redeemed(VO_15) + VO_16_extra * redeemed(VO_16) - VO_28_extra * redeemed(VO_28) +
                  jokers.working(J_088) + J_125_d_size * jokers.working(J_125);
    return n < 0 ? 0 : n;
}

// --- Phase 3: prices ---------------------------------------------------------------------------------------------
inline int Run::price(int base, Edition e, bool free, bool rental) const {
    constexpr int kExtra[] = {0, 2, 3, 5, 5};
    if (free) return 0;
    if (rental) return 1;
    const int off = redeemed(VO_04) ? VO_04_extra : redeemed(VO_03) ? VO_03_extra : 0;
    const int cost = (2 * (base + kExtra[int(e)] + inflation) + 1) * (100 - off) / 200;
    return cost < 1 ? 1 : cost;
}
inline int Run::sellValue(const Joker& j) const {
    const int half = price(kJokerSales[j.id].cost, j.edition, false, j.rental) / 2;
    return (half < 1 ? 1 : half) + j.extra;
}
inline int Run::itemCost(Set set, bool negative) const {
    return price(set == Set::Spectral ? SP_01_cost : set == Set::Planet ? PL_01_cost : TA_01_cost, negative ? Edition::Negative : Edition::None, set == Set::Planet && jokers.own(J_143));
}
inline int Run::sellValue(const Consumable& c) const {
    const int half = itemCost(c.set, c.negative) / 2;
    return (half < 1 ? 1 : half) + c.extra;
}
inline int Run::cost(const Offer& o) const {
    if (o.free) return 0;
    if (o.set == Set::Joker) return price(kJokerSales[o.joker.id].cost, o.joker.edition, false, o.joker.rental);
    if (o.set == Set::Card) return price(1, o.card.edition, false);
    return itemCost(o.set, false);
}
inline int Run::packCost(int i) const {
    const PackDef p = packDef(packs[i]);
    const bool free = packsFree || (p.kind == PackKind::Celestial && jokers.own(J_143));
    return price(p.cost, Edition::None, free) + (packSurcharge && !free ? 3 : 0);
}
inline bool Run::canPay(int cost) const { return !cost || cost <= money + J_020_extra * jokers.working(J_020); }

// --- Phase 4: creating a random card -------------------------------------------------------------------------------
inline bool Run::bans(int set, int id) const {  // get_current_pool's banned_keys
    if (challenge >= kChallengeCount) return false;
    const ChallengeDef& c = kChallengeDefs[challenge];
    const int key = set << 8 | (set == int(Set::Joker) ? kJokerSales[id].order - 1 : id);  // the table's Jokers are in collection order
    for (int i = 0; i < c.bans; i++) if (kChallengeBans[c.banAt + i] == key) return true;
    return false;
}
inline bool Run::banned(Set set, int id) const { return bans(int(set), id); }
// Crossed out: still in its list, but can't be picked. Locked ones too (get_current_pool), but not Legendaries.
inline bool Run::crossed(Set set, int id) const {
    if ((exists[int(set)][id] && !jokers.own(J_121)) || banned(set, id)) return true;
    if (set == Set::Joker && kJokerSales[id].rarity != kLegendary && isLocked(kJokerSales[id].order - 1)) return true;
    if (set == Set::Voucher && isLocked(150 + id)) return true;
    switch (set) {
        case Set::Joker: {
            if ((id == J_038 && extinct) || (id == J_061 && !extinct)) return true;
            const Enhancement needs = kJokerSales[id].needs;
            if (needs == Enhancement::None) return false;
            for (int i = 0; i < idsUsed; i++) if (!cards[i].gone && cards[i].enhancement == needs) return false;
            return true;
        }
        case Set::Planet: return kHandDefs[kPlanetHands[id]].secret && !handTypes.state[kPlanetHands[id]].played;
        case Set::Spectral: return id == SP_17 || id == SP_18;
        case Set::Voucher:
            for (int i = 0; i < voucherCount; i++) if (vouchers[i] == id) return true;
            return redeemed(Voucher(id)) || (id % 2 && !redeemed(Voucher(id - 1)));
        default: return false;
    }
}
// A pick that rolls again, each time from a new stream, while it lands on something crossed out.
template <class F> int Run::choose(int n, F out, const char* key, int fallback, luarng::Seeds& seeds) {
    int left = 0;
    for (int i = 0; i < n; i++) left += !out(i);
    int at = seeds.roll(key, 0, n - 1);
    if (!left) return fallback;
    for (int times = 2; out(at); times++) at = seeds.roll(Key(key) + RK_1034 + times, 0, n - 1);
    return at;
}
inline Edition Run::rollEdition(const char* key, luarng::Seeds& seeds, double m, bool noNegative) const {
    const double rate = redeemed(VO_06) ? VO_06_extra : redeemed(VO_05) ? VO_05_extra : GAME_edition_rate, x = seeds.roll(key);
    return x > 1 - 0.003 * m && !noNegative ? Edition::Negative : x > 1 - 0.006 * rate * m ? Edition::Polychrome
         : x > 1 - 0.02 * rate * m ? Edition::Holographic : x > 1 - 0.04 * rate * m ? Edition::Foil : Edition::None;
}
inline Joker Run::newJoker(JokerId id, luarng::Seeds& seeds) {
    Joker j = jokers.fresh(id);
    j.since = handsTotal;
    if (id == J_060) pickWanted(j, kHandTypes, seeds);
    exists[int(Set::Joker)][id] = true;
    return j;
}
// rarity 0: rolled. place: where it goes; only those for sale or in a pack get stickers.
inline Joker Run::makeJoker(int rarity, const char* source, Place place, luarng::Seeds& seeds) {
    const bool legendary = rarity == kLegendary;
    if (!rarity || legendary) {
        const double x = seeds.roll(Key(RK_2210) + ante + source);
        if (!legendary) rarity = x > 0.95 ? kRare : x > 0.7 ? kUncommon : kCommon;
    }
    uint8_t pool[kJokerIds];
    int n = 0;
    for (int order = 1; order <= kJokerIds; order++)
        for (int i = 0; i < kJokerIds; i++) if (kJokerSales[i].order == order && kJokerSales[i].rarity == rarity) pool[n++] = uint8_t(i);
    Key key = Key(RK_0557) + rarity;
    if (!legendary) key + source + ante;
    const int at = choose(n, [&](int i) { return crossed(Set::Joker, pool[i]); }, key, -1, seeds);
    Joker j = newJoker(at < 0 ? J_001 : JokerId(pool[at]), seeds);
    const JokerSale& sale = kJokerSales[j.id];
    if (rule(kAllEternal) >= 0) j.eternal = true;  // create_card: unconditional, the ones that can't be are banned
    if (place != Place::Slots) {
        const bool shelf = place == Place::Shelf;
        const double x = seeds.roll(Key(shelf ? RK_1646 : RK_2130) + ante);  // even when no sticker is possible
        if (stake >= 4 && x > 0.7) j.eternal = sale.eternal;
        else if (stake >= 7 && x > 0.4 && x <= 0.7) j.perishable = sale.perishable && !j.eternal;
        if (stake >= 8) j.rental = seeds.roll(Key(shelf ? RK_2359 : RK_2131) + ante) > 0.7;
    }
    j.edition = rollEdition(Key(RK_1629) + source + ante, seeds);
    return j;
}
inline int Run::makeItem(Set set, const char* source, luarng::Seeds& seeds, bool soulCheck) {
    int id = -1;
    const bool again = jokers.own(J_121);
    const bool* spectral = exists[int(Set::Spectral)];
    auto rare = [&] { return seeds.roll(Key(RK_2341) + kSetNames[int(set)] + ante) > 0.997; };
    if (soulCheck && !banned(Set::Spectral, SP_17)) {
        if (set != Set::Planet && (!spectral[SP_17] || again) && rare()) id = SP_17;
        if (set != Set::Tarot && (!spectral[SP_18] || again) && rare()) id = SP_18;
    }
    if (id >= 0) return exists[int(Set::Spectral)][id] = true, -1 - id;  // not of `set`: below 0 is a Spectral card
    const int fallback = set == Set::Tarot ? int(TA_12) : set == Set::Planet ? planetOf(kHighCard) : int(SP_03);
    id = choose(setSize(set), [&](int i) { return crossed(set, i); }, Key(kSetNames[int(set)]) + source + ante, fallback, seeds);
    exists[int(set)][id] = true;
    return id;
}
inline Card Run::makeCard(bool enhanced, const char* source, luarng::Seeds& seeds) {
    Card c;
    if (enhanced) {
        c.enhancement = Enhancement(1 + choose(8, [&](int) { return false; }, Key(RK_0417) + source + ante, 0, seeds));
    }
    const int front = seeds.roll(Key(RK_1712) + source + ante, 0, kDeckSize - 1);
    for (int id = 0; id < kDeckSize; id++) if (sortId(id) == front) c.suit = Suit(id / 13), c.rank = uint8_t(id % 13 + 2);
    c.age = jokers.made++;
    return c;
}
// The card is gone from where it was: it can be offered again, unless you still have one, debuffed or not.
inline void Run::forget(Set set, int id) {
    for (int i = 0; i < jokers.count && set == Set::Joker; i++) if (jokers.list[i].id == id) return;
    for (int i = 0; i < itemCount; i++) if (items[i].set == set && items[i].id == id) return;
    if (set < Set::Card) exists[int(set)][id] = false;
}
inline void Run::forget(Offer& o) {
    if (o.set != Set::None) forget(o.set, o.set == Set::Joker ? int(o.joker.id) : int(o.id));
    o = Offer();
}

// --- What you own ----------------------------------------------------------------------------------------------------
inline bool Run::gain(const Joker& j) {
    if (!jokers.add(j)) return false;
    exists[int(Set::Joker)][j.id] = true;
    if (j.id == J_030) freeRerolls++, recount();
    jokersChanged();
    return true;
}
inline void Run::drop(int i) {
    const Joker j = jokers.list[i];
    jokers.remove(i);
    if (j.id == J_030 && !j.debuffed) freeRerolls--, recount();
    forget(Set::Joker, j.id);
    jokersChanged();
}
inline bool Run::gainItem(Set set, int id, bool negative) {
    if (itemCount == kMaxItems) return false;
    items[itemCount++] = {set, uint8_t(id), negative, 0, jokers.made++};
    exists[int(set)][id] = true;
    askBoss = true;
    if (!scoring) asked();
    return true;
}
// What Jokers and seals make: one Tarot or Spectral card, if there is room.
inline bool Run::giveItem(Set set, const char* source, luarng::Seeds& seeds) {
    if (!itemRoom()) return false;
    return gainItem(set, makeItem(set, source, seeds, false));
}
// A new card for the run: its id, or -1 if there can't be more. Not in the hand or the pile yet.
inline int Run::addCard(const Card& c) {
    int id = 0;
    while (id < idsUsed && !cards[id].spare) id++;  // the lowest spare id: seeded order goes by age, not id
    if (id == kMaxCards) return -1;
    cards[id] = c, cards[id].gone = cards[id].spare = false, cards[id].debuffed = bossDebuffs(c), deckSize++;
    if (id == idsUsed) idsUsed++;
    return id;
}
inline void Run::toBottom(int id) {
    for (int i = deckLeft++; i > 0; i--) pile[i] = pile[i - 1];
    pile[0] = uint8_t(id);
}
// The Joker that grows per card sold, told of every sale.
inline void Run::sold() {
    for (int i = 0; i < jokers.count; i++)
        if (Joker& j = jokers.list[i]; j.id == J_105 && !j.debuffed) j.stored.xmult += J_105_extra, noteNum(jokerName(J_105), v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);
}
inline bool Run::sellJoker(int i, luarng::Seeds* seeds) {
    if (i >= jokers.count || jokers.list[i].eternal) return false;
    noteCount = 0;
    const int worth = sellValue(jokers.list[i]);
    money += worth;  // no note: the money box pops it (ease_dollars), and the sale-counting Joker's note doesn't wait behind it
    if (facing(BL_08)) leafGone = true, note(kBlindDefs[BL_08].name, k_disabled_ex);
    // Its own sale, before it goes: through a copying Joker too, but the one that duplicates when sold only as itself.
    const Jokers::Resolved r = jokers.resolve(i);
    const JokerId id = r.index >= 0 ? jokers.list[r.index].id : kJokerIds;
    if (id == J_077 && blind == kBoss) disableBoss(jokerName(J_077));
    if (id == J_094) gainTag({TG_18}), note(jokerName(J_094), kTagNames[TG_18]);
    if (const Joker& j = jokers.list[i]; seeds && j.id == J_137 && !j.debuffed && j.uses >= J_137_extra && jokers.count > 1 && jokers.count <= jokerSlots()) {
        int nth = seeds->roll(RK_1799, 0, jokers.count - 2);
        Joker copy = jokers.list[nth + (nth >= i)];
        copy.age = jokers.made++, copy.leaving = false;
        if (copy.id == J_137) copy.uses = 0;
        if (Joker unused = copy; copy.id == J_060) pickWanted(unused, kHandTypes, *seeds);
        if (copy.edition == Edition::Negative) copy.edition = Edition::None;
        drop(i), gain(copy), note(jokerName(J_137), k_duplicated_ex), sold();  // CL:2371: the one sold says it
        return true;
    }
    if (const Joker& j = jokers.list[i]; seeds && j.id == J_137 && !j.debuffed && j.uses >= J_137_extra) note(jokerName(J_137), jokers.count > 1 ? k_no_room_ex : k_no_other_jokers);
    drop(i), sold();
    return true;
}
inline bool Run::sellItem(int i) {
    if (i >= itemCount) return false;
    noteCount = 0;
    const Consumable c = items[i];
    money += sellValue(c);
    for (itemCount--; i < itemCount; i++) items[i] = items[i + 1];
    forget(c.set, c.id), sold();
    return true;
}

// --- Phases 5, 6 and 12: the shelf, rerolls, and the Tags that change them -----------------------------------------------
inline int Run::takeTag(Tag t) {
    for (int i = 0; i < tagCount; i++)
        if (tags[i].id == t) {
            if (firedCount < kMaxTags) fired[firedCount++] = t;
            for (tagCount--; i < tagCount; i++) tags[i] = tags[i + 1];
            return true;
        }
    return false;
}
inline Offer Run::makeOffer(luarng::Seeds& seeds) {
    Offer o;
    for (int i = 0; i < tagCount; i++) {
        const Tag t = tags[i].id;
        if (t != TG_01 && t != TG_02) continue;
        int rares = 0;
        for (int k = 0; k < jokers.count; k++) rares += kJokerSales[jokers.list[k].id].rarity == kRare;
        takeTag(t);
        if (t == TG_02 && rares >= 20) { i--, rareWasted = true; continue; }  // wasted
        o.set = Set::Joker, o.joker = makeJoker(t == TG_02 ? kRare : kUncommon, t == TG_02 ? RK_2251 : RK_2474, Place::Shelf, seeds), o.free = true;
        return o;
    }
    const bool noJokers = rule(kNoShopJokers) >= 0;
    const double weights[5] = {noJokers ? 0. : double(GAME_joker_rate), redeemed(VO_18) ? VO_18_extra : redeemed(VO_17) ? VO_17_extra : GAME_tarot_rate,
                               redeemed(VO_20) ? VO_20_extra : redeemed(VO_19) ? VO_19_extra : GAME_planet_rate, redeemed(VO_25) ? double(VO_25_extra) : 0., deck == DK_08 ? double(DK_08_spectral_rate) : 0.};
    constexpr Set kSets[5] = {Set::Joker, Set::Tarot, Set::Planet, Set::Card, Set::Spectral};
    double x = seeds.roll(Key(RK_1382) + ante) * (weights[0] + weights[1] + weights[2] + weights[3] + weights[4]), from = 0;
    const bool enhanced = redeemed(VO_26) && seeds.roll(RK_1787) > 0.6;
    int k = 0;
    while (k < 4 && !(x > from && x <= from + weights[k])) from += weights[k++];
    o.set = kSets[k];
    if (o.set == Set::Joker) o.joker = makeJoker(0, RK_2316, Place::Shelf, seeds);
    else if (o.set != Set::Card) o.id = uint8_t(makeItem(o.set, RK_2316, seeds, false)), o.age = jokers.made++;
    else {
        o.card = makeCard(enhanced, RK_2316, seeds);
        if (redeemed(VO_26) && seeds.roll(RK_1787) > 0.8) {
            const double y = seeds.roll(RK_1787);
            o.card.edition = y > 1 - 0.15 ? Edition::Polychrome : y > 0.5 ? Edition::Holographic : Edition::Foil;
        }
    }
    return o;
}
// Fills every empty place, then lets the edition Tags at the new Jokers, left to right.
inline void Run::fillShelf(luarng::Seeds& seeds) {
    const int places = 2 + redeemed(VO_01) + redeemed(VO_02);
    while (shelfCount < places) {
        Offer& o = shelf[shelfCount++];
        if (!forcedShop) { o = makeOffer(seeds); continue; }
        o = {};  // plain, normal price, no rolls
        if (forcedShop-- == 2) o.set = Set::Tarot, o.id = TA_04, o.age = jokers.made++;
        else o.set = Set::Joker, o.joker = newJoker(J_001, seeds);
    }
    for (int i = 0; i < shelfCount; i++) {
        if (shelf[i].set != Set::Joker || shelf[i].joker.edition != Edition::None) continue;
        for (int t = 0; t < tagCount; t++) {
            const Tag id = tags[t].id;
            if (id != TG_03 && id != TG_04 && id != TG_05 && id != TG_06) continue;
            shelf[i].joker.edition = id == TG_03 ? Edition::Negative : id == TG_04 ? Edition::Foil : id == TG_05 ? Edition::Holographic : Edition::Polychrome;
            shelf[i].free = true, takeTag(id);
            break;
        }
    }
}
// calculate_reroll_cost
inline void Run::recount(bool paid) {
    if (freeRerolls < 0) freeRerolls = 0;
    if (freeRerolls) { rerollCost = 0; return; }
    rerollUp += paid;
    rerollCost = (d6 ? 0 : START_reroll_cost - VO_07_extra * (redeemed(VO_07) + redeemed(VO_08))) + rerollUp;
}
inline int Run::rollPack(luarng::Seeds& seeds) {
    const bool noBuffoon = bans(kBanPack, int(PackKind::Buffoon)), noStandard = bans(kBanPack, int(PackKind::Standard));
    if (!buffoonGiven && !noBuffoon) { buffoonGiven = true; return kBuffoonPack; }
    auto weight = [&](int i) {
        const PackDef p = packDef(i);
        return (p.kind == PackKind::Buffoon && noBuffoon) || (p.kind == PackKind::Standard && noStandard) ? 0 : p.weight;
    };
    double total = 0, at = 0;
    for (int i = 0; i < kPacks; i++) total += weight(i);
    const double x = seeds.roll(Key(RK_2322) + ante) * total;
    for (int i = 0; i < kPacks; i++) {
        if (!weight(i)) continue;
        at += weight(i);
        if (at >= x) return i;
    }
    return kPacks - 1;
}
inline void Run::openShop(luarng::Seeds& seeds) {
    noteCount = 0;
    if (takeTag(TG_20)) d6 = true, recount();
    shelfCount = 0, fillShelf(seeds);
    voucherCount = 0;
    if (voucher != kNoVoucher) vouchers[voucherCount++] = voucher, exists[int(Set::Voucher)][voucher] = true;
    packsFree = false;
    for (int i = 0; i < 2; i++) packs[i] = uint8_t(rollPack(seeds));
    while (voucherCount < kMaxVouchers && takeTag(TG_08)) {
        const int v = rollVoucher(RK_0996, seeds);
        vouchers[voucherCount++] = Voucher(v), exists[int(Set::Voucher)][v] = true;
    }
    if (takeTag(TG_17)) {
        packsFree = true;
        for (int i = 0; i < shelfCount; i++) shelf[i].free = true;
    }
}
inline bool Run::reroll(luarng::Seeds& seeds) {
    if (!canPay(rerollCost)) return false;
    noteCount = 0;
    money -= rerollCost;
    const bool free = freeRerolls > 0;
    if (free) freeRerolls--;
    recount(!free);
    timesRerolled++;
    for (int i = shelfCount; i > 0; i--) forget(shelf[i - 1]);
    shelfCount = 0, fillShelf(seeds);
    for (int i = 0; i < jokers.count; i++)
        if (Joker& j = jokers.list[i]; j.id == J_096 && !j.debuffed) j.stored.mult += J_096_extra, noteNum(jokerName(J_096), v_a_mult, int(j.stored.mult) * 100, i);  // CL:2404: its total
    return true;
}
// Whether the i-th card can be bought. now: bought to be used at once, which needs no room.
inline bool Run::canBuy(int i, bool now) const {
    const Offer& o = shelf[i];
    if (!canPay(cost(o))) return false;
    if (now) return o.set != Set::Joker && o.set != Set::Card && canUse(o.set, o.id, 0, nullptr, 0, false);
    if (o.set == Set::Joker) return jokerRoom() || (o.joker.edition == Edition::Negative && jokers.count < kMaxJokers);
    if (o.set == Set::Card) return cardRoom();
    return itemRoom();
}
inline bool Run::buy(int i, luarng::Seeds& seeds, bool now) {
    if (i >= shelfCount || !canBuy(i, now)) return false;
    noteCount = 0;
    const Offer o = shelf[i];
    const int paid = cost(o);
    for (shelfCount--; i < shelfCount; i++) shelf[i] = shelf[i + 1];
    shelf[shelfCount] = Offer();
    money -= paid, cardsPurchased++;
    if (o.set == Set::Joker) gain(o.joker);
    else if (o.set == Set::Card) toBottom(addCard(o.card)), cardsJoined(1);
    else if (!now) gainItem(o.set, o.id), items[itemCount - 1].age = o.age;
    inflation += rule(kInflationRule) >= 0;
    if (now) { int none = 0; use(o.set, o.id, nullptr, none, nullptr, 0, seeds); }
    return true;
}
inline void Run::leaveShop(luarng::Seeds& seeds) {
    packSurcharge = false;  // the tutorial's, for the first shop only
    noteCount = 0;
    for (int i = 0; i < jokers.count; i++) {
        Jokers::Resolved r = jokers.resolve(i);
        if (r.index < 0 || jokers.list[r.index].id != J_150 || !itemCount) continue;
        const int had = itemCount;  // a second consumable-copying Joker can pick the first one's copy
        const int nth = seeds.roll(RK_2137, 0, had - 1);
        for (int k = 0; k < had; k++) {  // by creation number
            int before = 0;
            for (int m = 0; m < had; m++) before += items[m].age < items[k].age;
            if (before == nth) { if (gainItem(items[k].set, items[k].id, true)) items[itemCount - 1].extra = items[k].extra, note(jokerName(J_150), k_duplicated_ex, 0, i); break; }  // CL:2413
        }
    }
    while (shelfCount) forget(shelf[--shelfCount]);
    while (voucherCount) forget(Set::Voucher, vouchers[--voucherCount]);
    next();
}

// --- Phase 7: using a consumable -----------------------------------------------------------------------------------------
// Whether it can be used now. count: cards in hand, 0 where none is dealt. picked: the n selected, in screen order.
inline bool Run::canUse(Set set, int id, int count, const uint8_t* picked, int n, bool owned) const {
    auto plain = [&] { for (int i = 0; i < jokers.count; i++) if (jokers.list[i].edition == Edition::None) return true; return false; };
    if (set == Set::Tarot) {
        if (const int most = kTarotDefs[id].select) return n >= (id == TA_14 ? TA_14_min_highlighted : 1) && n <= most;
        if (id == TA_01 && (lastSet == Set::None || (lastSet == Set::Tarot && lastUsed == TA_01))) return false;
        if (id == TA_01 || id == TA_05 || id == TA_03) return owned || itemRoom();
        if (id == TA_21) return jokerRoom();
        if (id == TA_11) return plain();
    }
    if (set == Set::Spectral) {
        if (id == SP_05) return n == 1 && cards[picked[0]].edition == Edition::None;
        if (kSpectralDefs[id].select) return n == 1;
        if (id <= SP_03 || id == SP_10 || id == SP_07 || id == SP_08) return count > 1;
        if (id == SP_06 || id == SP_17) return jokerRoom();
        if (id == SP_09 || id == SP_13) return plain();
        if (id == SP_11) return jokers.count && jokerRoom();
    }
    return true;
}
inline bool Run::useItem(int i, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds) {
    if (i >= itemCount || !canUse(items[i].set, items[i].id, count, picked, n, true)) return false;
    noteCount = 0;
    const Consumable c = items[i];
    for (itemCount--; i < itemCount; i++) items[i] = items[i + 1];
    usingNegative = c.negative;
    use(c.set, c.id, hand, count, picked, n, seeds);
    usingNegative = false;
    return true;
}
// Cards a consumable destroys. The face-destroyed Joker counts every face; the glass-broken one only hears of the card-destroying Tarot's.
inline void Run::destroyHeld(const uint8_t* ids, int n, bool hanged, uint8_t* hand, int& count) {
    int faces = 0, glasses = 0;
    for (int k = 0; k < n; k++) {
        Card& c = cards[ids[k]];
        faces += c.isFace(owned), glasses += hanged && c.enhancement == Enhancement::Glass;
        c.gone = true, deckSize--;
        for (int i = 0; i < count; i++) if (hand[i] == ids[k]) { for (count--; i < count; i++) hand[i] = hand[i + 1]; break; }
    }
    for (int i = 0; i < jokers.count; i++) {
        Joker& j = jokers.list[i];
        const double grows = j.debuffed ? 0 : j.id == J_146 ? faces : j.id == J_120 ? J_120_extra * glasses : 0;
        if (grows) j.stored.xmult += grows, noteNum(jokerName(j.id), v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);
    }
}
inline void Run::use(Set set, int id, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds) {
    tarotsUsed += set == Set::Tarot;
    auto changed = [&](Card& c) { c.debuffed = bossDebuffs(c); };
    auto roll = [&](const char* key, int of) { return seeds.roll(key, 0, of - 1); };
    constexpr Suit kSuits[4] = {kSpades, kHearts, kDiamonds, kClubs};
    // The k-th Joker by creation number, among those `ok` lets through; by a roll on `key`.
    auto pickJoker = [&](const char* key, auto ok) {
        int options = 0;
        for (int i = 0; i < jokers.count; i++) options += ok(jokers.list[i]);
        const int nth = roll(key, options);
        for (int i = 0; i < jokers.count; i++) {
            int before = 0;
            for (int k = 0; k < jokers.count; k++) before += ok(jokers.list[k]) && jokers.list[k].age < jokers.list[i].age;
            if (ok(jokers.list[i]) && before == nth) return i;
        }
        return 0;
    };
    auto plain = [](const Joker& j) { return j.edition == Edition::None; };
    auto edition = [&](const char* key) {  // guaranteed, and never Negative
        const double x = seeds.roll(key);
        return x > 1 - 0.006 * 25 ? Edition::Polychrome : x > 1 - 0.02 * 25 ? Edition::Holographic : Edition::Foil;
    };
    auto join = [&](const Card& c) { if (const int made = count < kMaxHand ? addCard(c) : -1; made >= 0) hand[count++] = uint8_t(made); };
    if (set == Set::Planet) planetsUsed |= 1 << id;
    if (set == Set::Planet) handTypes.addLevels(kPlanetHands[id], 1);  // shown by the hand box alone (m_levelUp), no note
    if (set == Set::Tarot) {
        const Enhancement makes = kTarotDefs[id].makes;
        for (int i = 0; i < n; i++) {
            Card& c = cards[picked[i]];
            if (makes != Enhancement::None) setEnhancement(c, makes);
            if (id == TA_12) c.rank = c.rank == kAce ? 2 : c.rank + 1, changed(c);
            if (id == TA_18 || id == TA_19 || id == TA_20 || id == TA_22) c.suit = id == TA_18 ? kDiamonds : id == TA_19 ? kClubs : id == TA_20 ? kHearts : kSpades, changed(c);
        }
        switch (id) {
            case TA_01: if (itemRoom()) gainItem(lastSet, lastUsed); break;
            case TA_03: for (int i = 0; i < TA_03_planets; i++) giveItem(Set::Planet, RK_2191, seeds); break;
            case TA_05: for (int i = 0; i < TA_05_tarots; i++) giveItem(Set::Tarot, RK_1638, seeds); break;
            case TA_10: if (money > 0) { const int more = money < TA_10_extra ? money : TA_10_extra; money += more; } break;  // no note: use_consumeable only eases the dollars
            case TA_11:
                if (seeds.chance(RK_2517, TA_11_extra, luck)) {
                    Joker& j = jokers.list[pickJoker(RK_2517, plain)];
                    j.edition = edition(RK_2517), note(jokerName(j.id), kEditionNames[int(j.edition)], 0, int(&j - jokers.list));
                } else note(kTarotNames[TA_11], k_nope_ex);
                break;
            case TA_13: destroyHeld(picked, n, true, hand, count); break;
            case TA_14: {
                const uint16_t age = cards[picked[0]].age;
                cards[picked[0]] = cards[picked[1]], cards[picked[0]].age = age;
                break;
            }
            case TA_15: {
                int worth = 0;
                for (int i = 0; i < jokers.count; i++) worth += sellValue(jokers.list[i]);
                worth = worth > TA_15_extra ? TA_15_extra : worth;
                money += worth;  // no note, as the money-doubling Tarot
                break;
            }
            case TA_21: gain(makeJoker(0, RK_1850, Place::Slots, seeds)); break;
            default: break;
        }
    }
    if (set == Set::Spectral) {
        if (kSpectralDefs[id].seal != Seal::None) cards[picked[0]].seal = kSpectralDefs[id].seal;
        switch (id) {
            case SP_01: case SP_02: case SP_03: {
                const uint8_t out = hand[pickCard(hand, count, seeds, RK_2208)];
                destroyHeld(&out, 1, false, hand, count);
                const char* key = id == SP_01 ? RK_1669 : id == SP_02 ? RK_1732 : RK_1793;
                const int more = id == SP_01 ? SP_01_extra : id == SP_02 ? SP_02_extra : SP_03_extra;
                for (int i = 0; i < more; i++) {
                    Card c;
                    c.rank = uint8_t(id == SP_01 ? kJack + roll(key, 3) : id == SP_02 ? int(kAce) : 2 + roll(key, 9));
                    c.suit = kSuits[roll(key, 4)];
                    constexpr Enhancement kNotStone[7] = {Enhancement::Bonus, Enhancement::Mult, Enhancement::Wild, Enhancement::Glass, Enhancement::Steel,
                                                          Enhancement::Gold, Enhancement::Lucky};
                    c.enhancement = kNotStone[roll(RK_2351, 7)], c.age = jokers.made++;
                    join(c);
                }
                cardsJoined(more);
                break;
            }
            case SP_05: cards[picked[0]].edition = edition(RK_1086); break;
            case SP_06: gain(makeJoker(kRare, RK_2537, Place::Slots, seeds)), money = 0; break;
            case SP_07: { const Suit s = kSuits[roll(RK_2330, 4)]; for (int i = 0; i < count; i++) cards[hand[i]].suit = s, changed(cards[hand[i]]); break; }
            case SP_08: {
                const int rank = 2 + roll(RK_2091, 13);
                for (int i = 0; i < count; i++) cards[hand[i]].rank = uint8_t(rank), changed(cards[hand[i]]);
                handSizeChange--;
                break;
            }
            case SP_09: {
                Joker& j = jokers.list[pickJoker(RK_1628, plain)];
                j.edition = Edition::Negative, handSizeChange -= ectoplasms++, note(jokerName(j.id), kEditionNames[int(Edition::Negative)], 0, int(&j - jokers.list));
                break;
            }
            case SP_10: {
                uint8_t order[kMaxHand];
                for (int i = 0; i < count; i++) {  // oldest first
                    int at = i;
                    for (; at > 0 && cards[order[at - 1]].age > cards[hand[i]].age; at--) order[at] = order[at - 1];
                    order[at] = hand[i];
                }
                luarng::pseudoshuffle(order, count, seeds.pseudoseed(RK_1791));
                destroyHeld(order, count < SP_10_extra_destroy ? count : SP_10_extra_destroy, false, hand, count);
                money += SP_10_extra_dollars;  // no note, as with the Tarot that doubles money
                break;
            }
            case SP_11: {
                const int chosen = pickJoker(RK_1072, [](const Joker&) { return true; });
                Joker copy = jokers.list[chosen];
                for (int i = 0; i < jokers.count; i++) jokers.list[i].leaving = i != chosen && !jokers.list[i].eternal;
                sweep();
                copy.age = jokers.made++, copy.leaving = false;
                if (Joker unused = copy; copy.id == J_060) pickWanted(unused, kHandTypes, seeds);  // the copy rolls too, then takes the hand of the first
                if (copy.edition == Edition::Negative) copy.edition = Edition::None;
                gain(copy), note(jokerName(copy.id), k_copied_ex, 0, jokers.count - 1);
                break;
            }
            case SP_13: {
                const int chosen = pickJoker(RK_1763, plain);
                jokers.list[chosen].edition = Edition::Polychrome, note(jokerName(jokers.list[chosen].id), kEditionNames[int(Edition::Polychrome)], 0, chosen);
                for (int i = 0; i < jokers.count; i++) jokers.list[i].leaving = i != chosen && !jokers.list[i].eternal;
                sweep();
                break;
            }
            case SP_16:
                for (int i = 0; i < SP_16_extra; i++) { Card c = cards[picked[0]]; c.age = jokers.made++, join(c); }
                cardsJoined(SP_16_extra);
                break;
            case SP_17: gain(makeJoker(kLegendary, RK_2340, Place::Slots, seeds)); break;
            case SP_18: for (int t = 0; t < kHandTypes; t++) handTypes.addLevels(HandType(t), 1); break;  // the hand box shows it
            default: break;
        }
    }
    for (int i = 0; i < jokers.count && set == Set::Planet; i++)
        if (Joker& j = jokers.list[i]; j.id == J_055 && !j.debuffed) j.stored.xmult += J_055_extra, noteNum(jokerName(J_055), v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);
    for (int i = 0; i < jokers.count && set == Set::Tarot; i++)  // CL:2722: its mult, the Tarots used this run
        if (const Joker& j = jokers.list[i]; j.id == J_086 && !j.debuffed) noteNum(jokerName(J_086), v_a_mult, tarotsUsed * 100, i);
    if (set != Set::Spectral) lastSet = set, lastUsed = uint8_t(id);
    forget(set, id);
}

// --- Phase 10: booster packs ----------------------------------------------------------------------------------------------
inline bool Run::openPack(int i, luarng::Seeds& seeds) {
    if (packs[i] >= kPacks || !canPay(packCost(i))) return false;
    noteCount = 0;
    money -= packCost(i), cardsPurchased++;
    const int which = packs[i];
    packs[i] = kNoPack;
    unpack(which, seeds);
    return true;
}
inline void Run::unpack(int which, luarng::Seeds& seeds) {
    const PackDef p = packDef(which);
    pack = uint8_t(which), choices = p.choose, offerCount = 0;
    for (int i = 0; i < jokers.count; i++)
        if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && jokers.list[r.index].id == J_085 && itemRoom() &&
            seeds.chance(Key(RK_1741) + ante, J_085_extra, luck)) giveItem(Set::Tarot, RK_1740, seeds), note(jokerName(J_085), k_plus_tarot);
    inflation += rule(kInflationRule) >= 0;
    for (int i = 0; i < p.cards; i++) {
        Offer& o = offers[offerCount++] = Offer();
        auto item = [&](Set set, const char* source) {
            const int id = makeItem(set, source, seeds, true);
            o.set = id < 0 ? Set::Spectral : set, o.id = uint8_t(id < 0 ? -1 - id : id), o.age = jokers.made++;
        };
        switch (p.kind) {
            case PackKind::Arcana:
                if (redeemed(VO_10) && seeds.roll(RK_2082) > 0.8) item(Set::Spectral, RK_1080);
                else item(Set::Tarot, RK_1079);
                break;
            case PackKind::Celestial: {
                int most = kHandTypes;
                for (int t = 0; t < kHandTypes && !i && redeemed(VO_11); t++) {
                    const HandState& h = handTypes.state[t];
                    if (h.visible && h.played > (most == kHandTypes ? 0 : handTypes.state[most].played)) most = t;
                }
                if (most == kHandTypes) { item(Set::Planet, RK_2175); break; }
                o.set = Set::Planet, o.id = uint8_t(planetOf(HandType(most))), exists[int(Set::Planet)][o.id] = true;
                break;
            }
            case PackKind::Spectral: item(Set::Spectral, RK_2350); break;
            case PackKind::Buffoon: o.set = Set::Joker, o.joker = makeJoker(0, RK_1255, Place::Pack, seeds); break;
            case PackKind::Standard: {
                const bool enhanced = seeds.roll(Key(RK_2370) + ante) > 0.6;
                o.set = Set::Card, o.card = makeCard(enhanced, RK_2360, seeds);
                o.card.edition = rollEdition(Key(RK_2361) + ante, seeds, 2, true);
                if (seeds.roll(Key(RK_2368) + ante) > 1 - 0.02 * 10) {
                    const double s = seeds.roll(Key(RK_2369) + ante);
                    o.card.seal = s > 0.75 ? Seal::Red : s > 0.5 ? Seal::Blue : s > 0.25 ? Seal::Gold : Seal::Purple;
                }
                break;
            }
        }
    }
}
inline bool Run::canTake(int i, int count, const uint8_t* picked, int n) const {
    const Offer& o = offers[i];
    if (o.set == Set::Joker) return jokerRoom() || (o.joker.edition == Edition::Negative && jokers.count < kMaxJokers);
    if (o.set == Set::Card) return cardRoom();
    return canUse(o.set, o.id, count, picked, n, false);
}
// Takes the i-th card. The pack is over once `choices` is 0: then call closePack.
inline bool Run::takeOffer(int i, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds) {
    if (!choices || i >= offerCount || !canTake(i, count, picked, n)) return false;
    noteCount = 0;
    const Offer o = offers[i];
    for (offerCount--; i < offerCount; i++) offers[i] = offers[i + 1];
    if (o.set == Set::Joker) gain(o.joker);
    else if (o.set == Set::Card) toBottom(addCard(o.card)), cardsJoined(1);
    else use(o.set, o.id, hand, count, picked, n, seeds);
    choices--;
    return true;
}
// Back to where it was opened. skipped: by choice, with cards still to take.
inline void Run::closePack(bool skipped, const uint8_t* hand, int count) {
    for (int i = 0; i < jokers.count && skipped; i++)
        if (Joker& j = jokers.list[i]; j.id == J_063 && !j.debuffed) j.stored.mult += J_063_extra, note(jokerName(J_063), kPlus3Mult, 0, i);
    for (int i = 0; i < count; i++) toBottom(hand[i]);  // draw_card to G.deck keeps wheel_flipped (cardarea.lua:38): still counted face down until drawn or the round ends
    while (offerCount) forget(offers[--offerCount]);
    pack = kNoPack, choices = 0;
}

// --- Phase 11: vouchers ------------------------------------------------------------------------------------------------------
inline int Run::rollVoucher(const char* key, luarng::Seeds& seeds) {
    return choose(kVouchers, [&](int i) { return crossed(Set::Voucher, i); }, key, VO_23, seeds);
}
inline int Run::rollAnteVoucher(luarng::Seeds& seeds) { return rollVoucher(Key(RK_0994) + ante, seeds); }
inline bool Run::redeem(int i, luarng::Seeds& seeds) {
    if (i >= voucherCount || !canPay(price(VO_01_cost))) return false;
    noteCount = 0;
    money -= price(VO_01_cost), cardsPurchased++;
    const Voucher v = vouchers[i];
    for (voucherCount--; i < voucherCount; i++) vouchers[i] = vouchers[i + 1];
    bought |= 1u << v, voucher = kNoVoucher;
    forget(Set::Voucher, v);
    if (v == VO_01 || v == VO_02) fillShelf(seeds);
    if (v == VO_07 || v == VO_08) rerollCost = rerollCost > VO_07_extra ? rerollCost - VO_07_extra : 0;
    if (v == VO_27 || v == VO_28) ante--;
    hands = handsEach(), discards = discardsEach();
    inflation += rule(kInflationRule) >= 0;
    return true;
}

// --- Phase 12: Tags, and what a run starts with ----------------------------------------------------------------------------------
inline void Run::rollTags(luarng::Seeds& seeds) {
    for (int i = 0; i < 2; i++) {
        if (forcedTags[i] >= 0) { blindTags[i] = {Tag(forcedTags[i])}; continue; }
        const int t = choose(kTags, [&](int t) {
            return (kTagDefs[t].minAnte && ante < kTagDefs[t].minAnte) || bans(kBanTag, t);
        }, Key(RK_0890) + ante, TG_14, seeds);
        // shortcut: as with the hand-type Joker, a PC seed gives another hand; the game picks from an unordered table
        Joker any;
        pickWanted(any, kHandTypes, seeds, RK_2087);
        blindTags[i] = {Tag(t), any.wants};
    }
}
inline void Run::gainTag(HeldTag t) {
    int copies = 1;
    while (t.id != TG_18 && takeTag(TG_18)) copies++;
    while (copies--) if (tagCount < kMaxTags) tags[tagCount++] = t;
}
// The Tags that pay at once. The money-doubling Tag goes after the others, as in the game.
inline void Run::instantTags(luarng::Seeds& seeds) {
    noteCount = 0;
    auto pays = [&](Tag t, int amount) { money += amount, note(kTagNames[t], nullptr, amount); };
    while (takeTag(TG_22)) pays(TG_22, TG_22_skip_bonus * skips);
    while (takeTag(TG_15)) pays(TG_15, TG_15_dollars_per_discard * unusedDiscards);
    while (takeTag(TG_14)) pays(TG_14, TG_14_dollars_per_hand * handsTotal);
    while (takeTag(TG_24)) pays(TG_24, money < 0 ? 0 : money > TG_24_max ? TG_24_max : money);
    while (takeTag(TG_21)) for (int i = 0; i < TG_21_spawn_jokers && jokerRoom(); i++) gain(makeJoker(kCommon, RK_2444, Place::Slots, seeds)), note(kTagNames[TG_21], k_plus_joker);
    for (int i = 0; i < tagCount; i++)
        if (tags[i].id == TG_23) handTypes.addLevels(tags[i].hand, TG_23_levels), takeTag(TG_23), i = -1;  // the hand box shows it (main.cpp showLevelUp)
}
// On the blind select screen: the first Tag that rerolls the Boss or opens a pack. True if a pack is now open.
inline bool Run::blindTag(luarng::Seeds& seeds) {
    for (int i = 0; i < tagCount; i++) {
        const Tag t = tags[i].id;
        const int which = t == TG_11 ? kMegaArcana : t == TG_12 ? kMegaCelestial : t == TG_10 ? kMegaStandard
                        : t == TG_13 ? kMegaBuffoon : t == TG_16 ? kSpectralPack : t == TG_09 ? kNoPack : -1;
        if (which < 0) continue;
        takeTag(t);
        if (t == TG_09) { rerolledBoss = true, pickBoss(seeds), i = -1; continue; }
        unpack(which, seeds);
        return true;
    }
    return false;
}
// The boss-reroll Vouchers, $10 on the blind select screen.
inline bool Run::canRerollBoss() const { return canPay(VO_29_extra) && (redeemed(VO_30) || (redeemed(VO_29) && !rerolledBoss)); }
inline bool Run::rerollBoss(luarng::Seeds& seeds) {
    if (!canRerollBoss()) return false;
    money -= VO_29_extra, rerolledBoss = true, pickBoss(seeds);
    return true;
}
inline void Run::begin(luarng::Seeds& seeds) {
    auto own = [&](auto... v) { ((bought |= 1u << v), ...); };
    struct Start { uint32_t vouchers; struct { Set set; uint8_t id; } items[2]; };
    static constexpr Start kStart[kDeckCount] = TABLE_DECK_START;  // the deck's starting vouchers and consumables
    if (deck == DK_03) money += DK_03_dollars;
    if (deck >= 0) {
        bought |= kStart[deck].vouchers;
        for (auto [set, id] : kStart[deck].items) if (set != Set::None) gainItem(set, id);
    }
    if (deck == DK_14) plasma = true;
    if (deck == DK_12) handSizeChange += DK_12_hand_size;
    scaling = stake >= 6 ? 3 : stake >= 3 ? 2 : 1;  // the two scaling stakes
    for (int id = 0; id < kDeckSize; id++) {
        Card& c = cards[id];
        if (deck == DK_09 && c.rank >= kJack && c.rank <= kKing) c.gone = true, deckSize--;
        if (deck == DK_10) c.suit = c.suit == kClubs ? kSpades : c.suit == kDiamonds ? kHearts : c.suit;
        if (deck == DK_15) {  // P_CARDS's keys sort as sortId does. shortcut: rolled in id order, not the Lua's pairs() order
            const int k = seeds.roll(RK_1641, 0, kDeckSize - 1);
            for (int f = 0; f < kDeckSize; f++) if (sortId(f) == k) c.suit = Suit(f / 13), c.rank = uint8_t(f % 13 + 2);
        }
    }
    startSize = deckSize;
    if (challenge < kChallengeCount) {  // Game:start_run's challenge branch: its Jokers, consumables, Vouchers and deck
        const ChallengeDef& c = kChallengeDefs[challenge];
        money = mod(kModDollars, money);
        idsUsed = 0;
        for (int at = 0; at < kDeckSize; at++)  // in the order the game sorts them, copies side by side
            for (int id = 0; id < kDeckSize; id++)
                if (sortId(id) == at && c.ranks >> (id % 13) & 1)
                    for (int copies = challengeFace(c, id % 13); copies >= 0; copies--) cards[idsUsed] = challengeCard(c, id), cards[idsUsed].age = uint16_t(idsUsed), idsUsed++;
        deckSize = startSize = idsUsed;
        for (int i = 0; i < 5; i++)
            for (int id = 0; id < kJokerIds; id++)
                if (kJokerSales[id].order - 1 == c.jokers[i]) {
                    Joker j = newJoker(JokerId(id), seeds);
                    j.edition = Edition(c.jokerFlags[i] & 7), j.eternal = c.jokerFlags[i] & 8, j.pinned = c.jokerFlags[i] & 16;
                    gain(j);
                }
        for (uint8_t it : c.items) if (it) gainItem(Set(it >> 5), it & 31);
        for (int8_t v : c.vouchers) if (v >= 0) own(v);
        chipsCapped = rule(kChipsDollarCap) >= 0, debuffPlayed = rule(kDebuffPlayedCards) >= 0;
    }
    hands = handsEach(), discards = discardsEach();
    gather(), luarng::pseudoshuffle(pile, deckLeft, seeds.pseudoseed(RK_2329));  // what a Tag's pack deals before the first blind
    recount();
    pickBoss(seeds);
    voucher = forcedVoucher != kNoVoucher ? forcedVoucher : Voucher(rollAnteVoucher(seeds));
    rollTags(seeds);
    pickTargets(seeds, true);
}

}  // namespace run
