// The "Done when" tables of docs/shop-and-consumables.md.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../run.h"
#include "../save.h"
#include "../tutorial.h"
using namespace run;

static luarng::Seeds seeds;
static std::string show(const Offer& o) {
    if (o.set == Set::Card) return std::string(1, "23456789TJQKA"[o.card.rank - 2]) + "HCDS"[o.card.suit] + (o.card.enhancement != Enhancement::None ? std::string(" ") + kEnhancementNames[int(o.card.enhancement)] : "");
    return itemName(o.set, o.set == Set::Joker ? int(o.joker.id) : int(o.id));
}
// The expected names, from the generated tables: "name $price" when a price is given, joined by ", ".
static std::string T(int id) { return itemName(Set::Tarot, id); }
static std::string P(HandType t) { return itemName(Set::Planet, planetOf(t)); }
static std::string S(int id) { return itemName(Set::Spectral, id); }
static std::string J(JokerId id) { return jokerName(id); }
static std::string list(std::initializer_list<std::string> l, std::initializer_list<int> prices = {}) {
    std::string s;
    auto p = prices.begin();
    for (const std::string& n : l) s += (s.empty() ? "" : ", ") + n + (p != prices.end() ? " $" + std::to_string(*p++) : "");
    return s;
}
static std::string shelf(const Run& r) {
    std::string s;
    for (int i = 0; i < r.shelfCount; i++) s += (i ? ", " : "") + show(r.shelf[i]) + " $" + std::to_string(r.cost(r.shelf[i]));
    return s;
}
static std::string opened(Run& r, int which) {
    std::string s;
    r.unpack(which, seeds);
    for (int i = 0; i < r.offerCount; i++) s += (i ? ", " : "") + show(r.offers[i]);
    r.closePack(false, nullptr, 0);
    return s;
}
static Run shop(int money = 100, std::initializer_list<JokerId> jokers = {}) {
    seeds.set("TEST");
    Run r;
    r.begin(seeds), r.money = money;
    for (JokerId id : jokers) r.gain(id, seeds);
    r.openShop(seeds);
    return r;
}
static Offer offer(JokerId id, Edition e = Edition::None) { Offer o; o.set = Set::Joker, o.joker = Jokers().fresh(id), o.joker.edition = e; return o; }
static Offer offer(Set set, int id) { Offer o; o.set = set, o.id = uint8_t(id); return o; }
static uint8_t hand[kMaxHand];
static int held = 0;
static bool use(Run& r, Set set, int id, std::vector<uint8_t> picked = {}) {
    if (!r.canUse(set, id, held, picked.data(), int(picked.size()), false)) return false;
    r.use(set, id, hand, held, picked.data(), int(picked.size()), seeds);
    return true;
}
static void deal(Run& r, int n) { r.shuffle(RK_2078, seeds), held = 0; while (held < n) hand[held++] = r.pile[--r.deckLeft]; }

// docs/challenges-menu.md 9 and challenges.md 9: what each challenge starts with, its bosses, and its rules in play.
enum { CH_01, CH_02, CH_03, CH_04, CH_05, CH_06, CH_07, CH_08, CH_09, CH_10, CH_11, CH_12, CH_13, CH_14, CH_15, CH_16, CH_17, CH_18, CH_19, CH_20 };  // kChallengeDefs order
static Run challenge(int c) { seeds.set("CHALL"); Run r; r.challenge = Challenge(c), r.begin(seeds); return r; }
static void challenges() {
    for (int c = 0; c < 20; c++) {
        const Run r = challenge(c);
        const ChallengeDef& d = kChallengeDefs[c];
        // money, hands, discards, hand size, Joker slots (Negatives add one), Jokers, consumables, Vouchers, cards: the
        // standard start, changed by the challenge's modifiers and starting items in the generated table
        int want[9] = {START_dollars, START_hands, START_discards, START_hand_size, START_joker_slots, 0, 0, 0, __builtin_popcount(d.ranks) * 4};
        for (auto& m : d.mods) if (m[0] < 6 && m[0] != 4) want[(const int[]){1, 2, 3, 4, 0, 0}[m[0]]] = m[1];  // 4: consumable slots
        for (int i = 0; i < 5; i++) if (d.jokers[i] != 255) want[5]++, want[4] += (d.jokerFlags[i] & 7) == int(Edition::Negative);
        for (int i : d.items) want[6] += i != 0;
        for (int v : d.vouchers) want[7] += v >= 0;
        if (c == CH_02) want[8] = 52;  // its missing low ranks come back as extra face cards
        const int got[9] = {r.money, r.hands, r.discards, r.handSize(), r.jokerSlots(), r.jokers.count, r.itemCount, __builtin_popcount(r.bought), r.deckSize};
        for (int k = 0; k < 9; k++) if (got[k] != want[k]) printf("challenge %d field %d: %d, not %d\n", c + 1, k, got[k], want[k]), assert(false);
        assert(r.stake == 1 && r.deckLeft == r.deckSize && r.startSize == r.deckSize && r.itemSlots() == 2);
        for (int i = 0; i < r.jokers.count; i++) {
            const Joker& j = r.jokers.list[i];
            assert(kJokerSales[j.id].order - 1 == d.jokers[i] && int(j.edition) == (d.jokerFlags[i] & 7) && j.eternal == bool(d.jokerFlags[i] & 8) && j.pinned == bool(d.jokerFlags[i] & 16));
        }
        for (int i = 0; i < r.itemCount; i++) assert(int(r.items[i].set) == d.items[i] >> 5 && r.items[i].id == (d.items[i] & 31));
        for (int v : d.vouchers) assert(v < 0 || r.redeemed(Voucher(v)));
        int ranks[15] = {}, stone = 0, glass = 0, red = 0;
        for (int i = 0; i < r.idsUsed; i++) {
            const Card& x = r.cards[i];
            ranks[x.rank]++, stone += x.isStone(), glass += x.enhancement == Enhancement::Glass, red += x.seal == Seal::Red;
            assert(x.age == i && !x.gone && (!x.isStone() || (x.rank >= kJack && x.rank <= kKing)));
        }
        for (int n = 2; n <= kAce; n++) assert(ranks[n] == (c == CH_02 ? n < 4 || n == kAce ? 0 : n >= kJack ? 8 : 4 : c == CH_06 && n > 9 ? 0 : 4));
        assert(stone == (c == CH_09 ? 12 : 0) && glass == (c == CH_14 ? 52 : 0) && red == (c == CH_10 ? 52 : 0));
        for (int times = 0; times < 300; times++) {  // no banned boss, early or at the finishers' ante
            Run b = r;
            b.ante = times % 2 ? 8 : 3 + times % 4, b.pickBoss(seeds);
            assert(!b.bans(kBanBlind, b.boss));
        }
    }
    static uint8_t bytes[save::kMax];
    save::Head head;
    // CH_04: the pinned Joker stays leftmost, a saved run comes back with it.
    Run r = challenge(CH_04);
    r.gain(J_001, seeds), r.gain(J_046, seeds);
    { Joker t = r.jokers.list[0]; r.jokers.list[0] = r.jokers.list[2], r.jokers.list[2] = t; }
    r.jokersChanged();
    assert(r.jokers.list[0].id == J_021 && r.jokers.list[0].pinned && !r.sellJoker(0));
    assert(save::write(bytes, r, seeds, 7, {}) > 0);
    Run back;
    assert(save::read(bytes, back, seeds, 7, head) && back.challenge == CH_04 && back.jokers.list[0].pinned && back.rule(kNoReward) < 0);
    {  // The biggest run there can be saves whole (4 card blocks: title and icon + kMax), and its streams go on as if never saved.
        Run big = r;
        luarng::Seeds full = seeds, again;
        full.set("BIGSAVE1");
        char key[40];
        for (int i = 0; i < luarng::Seeds::kKeys; i++) snprintf(key, sizeof key, "stream%d_long_enough_%d", i, i), full.roll(key);
        while (big.jokers.add(J_001)) {}
        big.idsUsed = kMaxCards;
        const int n = save::write(bytes, big, full, 7, {});
        assert(full.count == luarng::Seeds::kKeys && big.jokers.count == kMaxJokers && n > 0 && n <= save::kMax && (256 + save::kMax + 8191) / 8192 == 4);
        assert(save::read(bytes, back, again, 7, head) && again.count == full.count && back.idsUsed == kMaxCards);
        for (int i = 0; i < luarng::Seeds::kKeys; i += 37) {
            snprintf(key, sizeof key, "stream%d_long_enough_%d", i, i);
            assert(again.roll(key) == full.roll(key) && again.count == full.count);
        }
        assert(again.roll("a_new_one") == full.roll("a_new_one"));
        assert(!save::read(bytes, back, again, 8, head));  // another layout (kLayout) doesn't load
        big.noteCount = 1, big.notes[0] = {"who", "what", 0}, big.last.beatCount = 1, big.last.beats[0].say = "say", big.jokers.list[0].stored.say = "say";
        assert(save::write(bytes, big, full, 7, {}) > 0 && save::read(bytes, back, again, 7, head));
        assert(!back.noteCount && !back.notes[0].who && !back.last.beatCount && !back.last.beats[0].say && !back.jokers.list[0].stored.say);  // pointers don't outlive a build
        bytes[100] ^= 1, assert(!save::read(bytes, back, again, 7, head));  // a damaged save doesn't load
    }
    // CH_01, CH_06, CH_19: what a round pays.
    r = challenge(CH_01), r.money = 50;
    for (int b = 0; b < 3; b++) r.blind = b, assert(r.reward() == 0);
    assert(!r.interest() && !r.handsPay());
    r = challenge(CH_06), r.money = 50, assert(!r.interest() && !r.handsPay() && r.reward() == 3);
    r.gain(J_081, seeds), assert(r.now(r.jokers.list[2], 'M') == 0), r.deckSize--, assert(r.now(r.jokers.list[2], 'M') == 4);
    r = challenge(CH_19), assert(r.reward() == 0), r.blind = kBig, assert(r.reward() == 0), r.blind = kBoss, assert(r.reward() == 5);
    // CH_03: chips stop at the money.
    r = challenge(CH_03), r.money = 7, r.play(seeds), deal(r, 8), r.playCards(hand, 5, seeds), assert(r.last.chips == 7 && r.last.total == 7 * r.last.mult);
    {  // k_again_ex before each repeat, at who gave it: a Red Seal at the card, the retriggering Joker at the Joker (gap-audit C5)
        r = challenge(CH_03), r.money = 1000000, r.gain(J_036, seeds), r.play(seeds), deal(r, 8);
        for (int i = 0; i < 5; i++) r.cards[hand[i]].seal = Seal::Red;
        r.playCards(hand, 5, seeds);
        int seal = 0, hack = 0;
        for (int i = 0; i < r.last.beatCount; i++)
            if (const run::Beat& b = r.last.beats[i]; b.kind == run::Beat::Say && b.say == k_again_ex) seal += !b.joker, hack += b.joker;
        int scoring = __builtin_popcount(r.last.scoring), low = 0;
        for (int i = 0; i < 5; i++) low += (r.last.scoring >> i & 1) && r.cards[hand[i]].rankOf() >= 2 && r.cards[hand[i]].rankOf() <= 5;
        assert(seal == scoring && hack == low);
    }
    // CH_05: 1 in 4, on its own stream; a face-down card turns up by the next round.
    r = challenge(CH_05), r.play(seeds);
    luarng::Seeds same = seeds;
    int down = 0;
    for (int i = 0; i < 4000; i++) { const bool d = r.drawnFaceDown(r.cards[0], false, seeds); assert(d == (same.roll(RK_1698) < 0.25)), down += d; }
    assert(down > 900 && down < 1100);
    r.cards[3].faceDown = true, r.defeat(seeds), assert(!r.cards[3].faceDown);
    // CH_07: a card less for each $5, rounded down.
    r = challenge(CH_07);
    for (auto [money, size] : {std::pair{0, 10}, {4, 10}, {5, 9}, {14, 8}, {-3, 11}, {-5, 11}, {-6, 12}, {50, 0}}) r.money = money, assert(r.handSize() == size);
    // CH_10: what scored is debuffed for good, and only that; the Red Seal still counts in that hand.
    r = challenge(CH_10), r.play(seeds), deal(r, 8), r.playCards(hand, 5, seeds);
    for (int i = 0; i < 5; i++) assert(r.cards[hand[i]].alwaysDebuffed == bool(r.last.scoring >> i & 1));
    assert(r.last.scoring);
    // CH_11: Ante 4's boss makes every Joker Eternal and leaves no slots; Ante 3's does nothing.
    for (int ante : {3, 4}) {
        r = challenge(CH_11), r.gain(J_001, seeds), r.gain(J_046, seeds), r.ante = ante, r.blind = kBoss, r.play(seeds), r.defeat(seeds);
        assert(r.jokers.list[0].eternal == (ante == 4) && r.jokers.list[1].eternal == (ante == 4) && r.jokerSlots() == (ante == 4 ? 0 : 5) && r.jokerRoom() == (ante == 3) && r.ante == ante + 1);
    }
    {  // ...but not a Perishable one, nor one that can't be Eternal (J_050)
        r = challenge(CH_11), r.gain(J_001, seeds), r.gain(J_050, seeds), r.gain(J_046, seeds), r.jokers.list[r.jokers.count - 1].perishable = true;
        r.ante = 4, r.blind = kBoss, r.play(seeds), r.defeat(seeds);
        int eternal = 0, ice = 0;
        for (int i = 0; i < r.jokers.count; i++) eternal += r.jokers.list[i].eternal, ice += r.jokers.list[i].id == J_050 && !r.jokers.list[i].eternal;
        assert(eternal == r.jokers.count - 2 && ice == 1);
    }
    {  // An expired Perishable J_018 stops working at once, after the first blind of an ante too (card.lua:2279)
        r = challenge(CH_03), r.gain(J_018, seeds);
        Joker& f = r.jokers.list[r.jokers.count - 1];
        f.perishable = true, f.rounds = 1, r.blind = kSmall, r.play(seeds), assert(r.owned.fourFingers);
        r.defeat(seeds), assert(r.jokers.list[r.jokers.count - 1].expired && !r.owned.fourFingers);
    }
    {  // Scores past 32 bits show whole (gap-audit C1)
        char b[32];
        assert(!strcmp(formatNumber(b, luarng::floor(3000000000.7)), "3,000,000,000") && !strcmp(formatNumber(b, 98765432109.0), "98,765,432,109"));
    }
    // CH_12: every purchase puts $1 on what is still for sale.
    r = challenge(CH_12), r.money = 100, r.openShop(seeds);
    const int cost = r.cost(r.shelf[1]), pack = r.packCost(1);
    assert(r.buy(0, seeds) && r.cost(r.shelf[0]) == cost + 1 && r.packCost(1) == pack + 1);
    r.openPack(0, seeds), r.closePack(true, nullptr, 0), assert(r.packCost(1) == pack + 2);
    // CH_18: a discard costs $1, even into debt.
    r = challenge(CH_18), r.money = 0, r.play(seeds), deal(r, 8), r.useDiscard(seeds, hand, 3), assert(r.money == -1 && r.discards == 5);
    // CH_08: every Joker made is Eternal.
    r = challenge(CH_08);
    for (int i = 0; i < 30; i++) assert(r.makeJoker(0, RK_1850, Place::Slots, seeds).eternal);
    // CH_20: no room for a Joker, ever. CH_14 and CH_20: packs and Tags keep to the bans.
    r = challenge(CH_20), assert(!r.jokerRoom() && !r.canUse(Set::Tarot, TA_21, 0, nullptr, 0, false));
    for (int c : {int(CH_14), int(CH_20)})
        for (int times = 0; times < 500; times++) {
            if (times % 50 == 0) r = challenge(c);
            r.ante = 2, r.rollTags(seeds);
            for (const HeldTag& t : r.blindTags) assert(!r.bans(kBanTag, t.id));
            const int which = r.rollPack(seeds);
            assert(!r.bans(kBanPack, int(packDef(which).kind)));
            r.unpack(which, seeds);
            for (int i = 0; i < r.offerCount; i++) if (const Offer& o = r.offers[i]; o.set < Set::Card) assert(!r.banned(o.set, o.set == Set::Joker ? int(o.joker.id) : int(o.id)));
            r.closePack(false, nullptr, 0);
        }
}

int main() {
    {   // a refused press changes nothing: no money, no card, no random number (the button is grey: no text says why)
        Run r = shop(0);
        static unsigned char run0[sizeof(Run)], seeds0[sizeof(seeds)];
        memcpy(run0, &r, sizeof r), memcpy(seeds0, &seeds, sizeof seeds);
        uint8_t h[kMaxHand]; int n = 0;
        assert(r.shelfCount && r.voucherCount && !r.canBuy(0) && !r.canBuy(0, true) && !r.buy(0, seeds) && !r.buy(0, seeds, true));
        assert(!r.reroll(seeds) && !r.redeem(0, seeds) && !r.openPack(0, seeds) && !r.useItem(0, h, n, nullptr, 0, seeds) && !r.takeOffer(0, h, n, nullptr, 0, seeds));
        assert(!memcmp(run0, &r, sizeof r) && !memcmp(seeds0, &seeds, sizeof seeds));
    }
    {   // docs/tutorial.md phase 5: the parts come in the order of the guide; skipping the second blind's means no second hand's
        tut::State s;
        const tut::Moment blinds{true, false, false, 0}, hand{false, true, false, 0}, shop{false, false, true, 1}, blinds2{true, false, false, 1};
        auto run = [&](const tut::Moment& m) { const tut::Part p = tut::next(s, m); if (p != tut::kNone) s.begin(p), s.finished |= 1 << p; return p; };
        assert(run(blinds) == tut::kSmallBlind && run(blinds) == tut::kNone);
        for (int p = tut::kFirstHand; p <= tut::kFirstHand4; p++) assert(run(hand) == p);
        assert(run(hand) == tut::kNone && run(shop) == tut::kShop && run(blinds2) == tut::kBigBlind && run(hand) == tut::kSecondHand);
        assert(!s.complete && tut::next(s, hand) == tut::kNone && s.complete);
        tut::State k;
        k.begin(tut::kFirstHand), k.skip(tut::kFirstHand), assert(k.firstHandDone && tut::next(k, hand) == tut::kNone);
        k.begin(tut::kBigBlind), k.skip(tut::kBigBlind), assert(tut::next(k, hand) == tut::kNone && !k.complete);
        assert(tut::kSteps[tut::kFirst[tut::kShop] + 1].act == tut::kBuy && tut::kSteps[tut::kFirst[tut::kSecondHand] - 1].act == tut::kSelectBlind);
        puts("tutorial ok");
    }
    {   // docs/tutorial.md phase 8: the tutorial run (the game's tutorial seed, forced voucher, Tags and shelf, +$3 packs)
        seeds.set(RK_0888);
        Run r;
        r.forcedVoucher = VO_13, r.forcedTags[0] = TG_14, r.forcedTags[1] = TG_15, r.forcedShop = 2, r.packSurcharge = true;
        r.begin(seeds), r.money = 100;
        assert(r.boss == BL_14 && r.blindTags[0].id == TG_14 && r.blindTags[1].id == TG_15 && r.voucher == VO_13);
        r.openShop(seeds);
        assert(shelf(r) == list({T(TA_04), J(J_001)}, {3, 2}) && r.packCost(0) == 7 && r.packCost(1) == 7);
        assert(packDef(r.packs[0]).kind == PackKind::Buffoon && packDef(r.packs[1]).kind == PackKind::Standard);
        r.reroll(seeds);
        assert(shelf(r) == list({T(TA_20), P(kTwoPair)}, {3, 3}));
        r.reroll(seeds);
        assert(shelf(r) == list({J(J_035), J(J_030)}, {4, 4}));
    }
    // Phase 1: the lists. Phase 2: first rolls.
    int rarities[5] = {}, entries[5] = {};
    for (const JokerSale& s : kJokerSales) rarities[s.rarity]++;
    assert(rarities[1] == 61 && rarities[2] == 64 && rarities[3] == 20 && rarities[4] == 5);
    double total = 0;
    for (int i = 0; i < kPacks; i++) entries[int(packDef(i).kind)]++, total += packDef(i).weight;
    assert(entries[0] == 8 && entries[3] == 4 && std::fabs(total - 22.42) < 1e-9);
    seeds.set("TEST");
    assert(seeds.roll("cdt1") == 0.53903145348408921 && seeds.roll("rarity1sho") == 0.088540025256201638 && seeds.roll("Joker1sho1") == 0.57635654251944279);
    assert(seeds.roll("Tarotsho1") == 0.53329670815900343 && seeds.roll("shop_pack1") == 0.97678433987887159 && seeds.roll("Voucher1") == 0.48817153410547998);

    // Phase 15: seed TEST, everything unlocked, nothing bought.
    Run r = shop();
    assert(r.voucher == VO_17 && r.blindTags[0].id == TG_07 && r.blindTags[1].id == TG_22);
    assert(shelf(r) == list({J(J_050), T(TA_12)}, {5, 3}));
    assert(r.packs[0] == kBuffoonPack && packDef(r.packs[1]).kind == PackKind::Spectral && packDef(r.packs[1]).size == 0);
    assert(r.reroll(seeds) && shelf(r) == list({J(J_058), J(J_090)}, {4, 6}));
    assert(r.reroll(seeds) && shelf(r) == list({T(TA_20), P(kFlush)}, {3, 3}));
    assert(opened(r, kBuffoonPack) == list({J(J_092), J(J_088)}));
    assert(opened(r, kSpectralPack) == list({S(SP_15), S(SP_06)}));
    assert(opened(r, 0) == list({T(TA_03), T(TA_18), T(TA_17)}));
    assert(opened(r, 8) == list({P(kPair), P(kStraightFlush), P(kStraight)}));
    assert(opened(r, kSpectralPack) == list({S(SP_07), S(SP_01)}));
    assert(opened(r, 16) == list({"3D " + std::string(kEnhancementNames[int(Enhancement::Wild)]), "QS", "KH"}));

    // Phase 3: prices.
    for (auto [base, quarter, half] : {std::array{1, 1, 1}, {3, 2, 1}, {4, 3, 2}, {6, 4, 3}, {8, 6, 4}, {10, 7, 5}}) {
        Run p;
        assert(p.price(base) == base);
        p.bought = 1u << VO_03; assert(p.price(base) == quarter);
        p.bought |= 1u << VO_04; assert(p.price(base) == half);
    }
    Offer blue = offer(J_123);
    blue.free = true;
    assert(r.cost(blue) == 0 && r.sellValue(blue.joker) == 5);
    r = shop(20), r.shelf[0] = offer(J_143), r.shelf[1] = offer(Set::Planet, 0), r.packs[1] = 8;
    assert(r.cost(r.shelf[1]) == 3 && r.packCost(1) == 4 && r.buy(0, seeds) && r.money == 12);
    assert(r.cost(r.shelf[0]) == 0 && r.packCost(1) == 0 && r.sellValue(Consumable{Set::Planet, 0, false, 0, 0}) == 1);
    r = shop(0, {J_020});
    assert(r.canPay(20) && !r.canPay(21) && (r.money = -25, r.canPay(0)));

    // Phase 5: buying.
    r = shop(100, {J_001, J_001, J_001, J_001, J_001});
    r.shelf[0] = offer(J_046), r.shelf[1] = offer(J_006, Edition::Negative);
    assert(!r.buy(0, seeds) && r.money == 100 && r.buy(1, seeds) && r.jokers.count == 6 && r.jokerSlots() == 6);
    r = shop(50), r.gainItem(Set::Tarot, TA_18), r.gainItem(Set::Tarot, TA_19), r.shelf[0] = offer(Set::Tarot, TA_10);
    assert(!r.buy(0, seeds) && r.buy(0, seeds, true) && r.money == 67 && r.itemCount == 2);
    r = shop(10), r.shelf[0] = offer(Set::Tarot, TA_10);
    assert(r.buy(0, seeds, true) && r.money == 14);
    r = shop(10, {J_070}), r.shelf[0] = Offer(), r.shelf[0].set = Set::Card, r.gather();
    assert(r.buy(0, seeds) && r.deckSize == 53 && r.deckLeft == 53 && r.pile[0] == 52 && r.jokers.list[0].stored.xmult == 1.25);

    // Phase 6: rerolls.
    r = shop();
    for (int want : {5, 6, 7, 8}) assert(r.rerollCost == want && r.reroll(seeds));
    r = shop(), r.reroll(seeds), assert(r.rerollCost == 6);
    r.gain(J_030, seeds), assert(r.rerollCost == 0), r.reroll(seeds), assert(r.rerollCost == 6);
    r.drop(0), assert(r.rerollCost == 6);
    r = shop(), r.reroll(seeds), r.reroll(seeds), r.reroll(seeds), r.vouchers[0] = VO_07;
    assert(r.redeem(0, seeds) && r.rerollCost == 6);
    seeds.set("TEST"), r = Run(), r.begin(seeds), r.money = 9, r.gainTag({TG_20}), r.openShop(seeds);
    for (int want : {0, 1, 2}) assert(r.rerollCost == want && r.reroll(seeds));

    // Phase 7: using consumables.
    r = shop(), assert(!use(r, Set::Tarot, TA_01));
    r.lastSet = Set::Tarot, r.lastUsed = TA_18, r.gainItem(Set::Tarot, TA_01);
    int none = 0;
    assert(r.useItem(0, hand, none, nullptr, 0, seeds) && r.itemCount == 1 && r.items[0].id == TA_18 && !use(r, Set::Tarot, TA_01));
    r = shop(0, {J_055}), use(r, Set::Planet, 0);
    assert(std::fabs(r.jokers.list[0].stored.xmult - 1.1) < 1e-12 && r.handTypes.state[kPair].level == 2 && r.crossed(Set::Planet, 9));
    r = shop(), r.gainItem(Set::Tarot, TA_05), r.gainItem(Set::Tarot, TA_18);
    assert(r.useItem(0, hand, none, nullptr, 0, seeds) && r.itemCount == 2);  // in its own slot

    // Phase 8: Tarots.
    r = shop(), deal(r, 8);
    auto card = [&](int i, int rank, Suit s, Enhancement e = Enhancement::None, Edition ed = Edition::None, Seal seal = Seal::None, int chips = 0) {
        Card& c = r.cards[hand[i]];
        c.rank = uint8_t(rank), c.suit = s, c.enhancement = e, c.edition = ed, c.seal = seal, c.permanentChips = chips;
    };
    card(0, kKing, kSpades), card(1, kAce, kHearts), use(r, Set::Tarot, TA_12, {hand[0], hand[1]});
    assert(r.cards[hand[0]].rank == kAce && r.cards[hand[1]].rank == 2);
    card(2, kKing, kSpades, Enhancement::Glass, Edition::Foil, Seal::Red, 15), use(r, Set::Tarot, TA_17, {hand[2]});
    const Card& stone = r.cards[hand[2]];
    assert(stone.isStone() && stone.edition == Edition::Foil && stone.seal == Seal::Red && stone.permanentChips == 15);
    card(3, 2, kSpades), card(4, kKing, kHearts, Enhancement::Glass, Edition::Foil, Seal::Red), use(r, Set::Tarot, TA_14, {hand[3], hand[4]});
    const Card &a = r.cards[hand[3]], &b = r.cards[hand[4]];
    assert(a.rank == kKing && a.suit == kHearts && a.enhancement == b.enhancement && a.seal == Seal::Red && a.age != b.age);
    for (auto [before, after] : {std::array{4, 8}, {30, 50}, {-5, -5}}) r.money = before, use(r, Set::Tarot, TA_10), assert(r.money == after);
    r.noteCount = 0, use(r, Set::Tarot, TA_10), assert(r.noteCount == 0);  // no note, and no fall into the k_nope_ex of the odds Tarot
    assert(!use(r, Set::Tarot, TA_14, {hand[0]}) && use(r, Set::Tarot, TA_13, {hand[0], hand[1]}) && held == 6 && r.deckSize == 50);

    // Phase 9: Spectral cards.
    r = shop(0, {J_001, J_123, J_046}), r.jokers.list[0].eternal = r.jokers.list[1].eternal = true;
    r.jokers.list[0].edition = r.jokers.list[1].edition = Edition::Foil, use(r, Set::Spectral, SP_13);
    assert(r.jokers.count == 3 && r.jokers.list[2].edition == Edition::Polychrome);
    r = shop(0, {J_001, J_046}), use(r, Set::Spectral, SP_09), assert(r.handSize() == 7);
    use(r, Set::Spectral, SP_09), assert(r.handSize() == 5 && r.jokerSlots() == 7);
    r = shop(-5), use(r, Set::Spectral, SP_06), assert(r.money == 0 && kJokerSales[r.jokers.list[0].id].rarity == kRare);
    r = shop(0, {J_001, J_046}), r.jokers.list[0].edition = r.jokers.list[1].edition = Edition::Negative, use(r, Set::Spectral, SP_11);
    assert(r.jokers.count == 2 && r.jokers.list[0].id == r.jokers.list[1].id && r.jokers.list[1].edition == Edition::None);
    r = shop(0, {J_070, J_146}), deal(r, 3), use(r, Set::Spectral, SP_10), assert(r.money == 20 && !held && r.deckSize == 49);
    deal(r, 8), use(r, Set::Spectral, SP_16, {hand[0]}), assert(held == 10 && r.jokers.list[0].stored.xmult == 1.5);
    use(r, Set::Spectral, SP_03), assert(held == 13 && r.deckSize == 54);
    use(r, Set::Spectral, SP_18), assert(r.handTypes.state[kFlushFive].level == 2);

    // Phase 10: packs.
    r = shop(), r.gainItem(Set::Tarot, TA_10), r.packs[0] = kMegaArcana, r.openPack(0, seeds), deal(r, 8);
    assert(r.choices == 2 && r.useItem(0, hand, held, nullptr, 0, seeds) && r.choices == 2);
    r.offers[0] = offer(Set::Tarot, TA_15), assert(r.takeOffer(0, hand, held, nullptr, 0, seeds) && r.choices == 1);
    r.closePack(true, hand, held), assert(r.deckLeft == 52 && r.pack == Run::kNoPack);

    // Phase 11: vouchers.
    r = shop(), r.buy(0, seeds), r.vouchers[0] = VO_01, assert(r.redeem(0, seeds) && r.shelfCount == 3 && r.voucher == kNoVoucher);
    r = shop(), r.vouchers[0] = VO_27, r.redeem(0, seeds), assert(r.ante == 0 && r.handsEach() == 3);

    // Phase 12: Tags, in the order you got them: Foil, Uncommon, Negative.
    for (int i = 0, seen = 0; seen < 5; i++) {
        seeds.set(("T" + std::to_string(i)).c_str()), r = Run(), r.begin(seeds);
        for (Tag t : {TG_04, TG_01, TG_03}) r.gainTag({t});
        r.openShop(seeds);
        const Joker &first = r.shelf[0].joker, &second = r.shelf[1].joker;
        assert(kJokerSales[first.id].rarity == kUncommon && r.cost(r.shelf[0]) == 0);
        if (r.shelf[1].set != Set::Joker) { assert(r.tagCount == 1); continue; }
        if (first.edition != Edition::Foil || second.edition != Edition::Negative) continue;  // one came with its own
        assert(r.cost(r.shelf[1]) == 0 && !r.tagCount), seen++;
    }
    seeds.set("TEST"), r = Run(), r.begin(seeds), r.gainTag({TG_18}), r.gainTag({TG_08}), r.gainTag({TG_17}), r.openShop(seeds);
    assert(r.voucherCount == 3 && r.cost(r.shelf[0]) == 0 && r.packCost(1) == 0 && !r.tagCount);
    seeds.set("TEST"), r = Run(), r.deck = DK_06, r.begin(seeds);
    assert(r.itemCount == 2 && r.itemSlots() == 3);
    for (int c = 0; c < kChallengeCount; c++) {  // no challenge offers what it bans
        seeds.set("BANS"), r = Run(), r.challenge = Challenge(c), r.begin(seeds), r.openShop(seeds), r.money = 5000;
        for (int times = 0; times < 60; times++, r.reroll(seeds))
            for (int i = 0; i < r.shelfCount; i++) {
                const Offer& o = r.shelf[i];
                assert(!r.banned(o.set, o.set == Set::Joker ? int(o.joker.id) : int(o.id)));
                assert(o.set != Set::Joker || r.rule(kNoShopJokers) < 0);
            }
    }

    challenges();

    // The boss that shrinks with the deck counts from the deck the run started with: 40 cards in the deck without faces, 52 in the others.
    for (Deck d : {DK_09, DK_01}) {
        seeds.set("EROSION");
        Run r;
        r.deck = d, r.begin(seeds), r.gain(J_081, seeds);
        const Joker& e = r.jokers.list[0];
        assert(r.deckSize == (d == DK_09 ? 40 : 52) && r.now(e, 'M') == 0);
        r.play(seeds), deal(r, 8), r.playCards(hand, 1, seeds);
        const double plain = r.last.mult;
        r.deckSize--, assert(r.now(e, 'M') == 4), r.playCards(hand, 1, seeds), assert(r.last.mult == plain + 4);
    }

    // The boss that debuffs every card lets go once a Joker is sold; Perishable and Rental at the end of a round; the Joker that copies a consumable when the shop closes.
    r = shop(0, {J_001, J_105}), r.next(), r.blind = kBoss, r.boss = BL_08, r.play(seeds);
    assert(r.cards[0].debuffed && r.sellJoker(0) && !r.cards[0].debuffed && r.jokers.list[0].stored.xmult == 1.25);
    r.jokers.list[0].rental = r.jokers.list[0].perishable = true, r.jokers.list[0].rounds = 1, r.money = 5, r.defeat(seeds);
    assert(r.money == 2 && r.jokers.list[0].debuffed);
    assert(r.noteCount == 3 && !strcmp(r.notes[0].what, k_reset) && r.notes[1].money == -3 && !r.notes[1].what && !strcmp(r.notes[2].what, k_disabled_ex));  // its effect, Rental, Perishable
    r.jokers.list[0].perishable = true, r.jokers.list[0].expired = false, r.jokers.list[0].rounds = 3, r.jokers.list[0].debuffed = false, r.defeat(seeds);
    assert(r.notes[r.noteCount - 1].num && !strcmp(r.notes[r.noteCount - 1].what, v_a_remaining) && r.notes[r.noteCount - 1].money == 200);
    r = shop(0, {J_150}), r.gainItem(Set::Tarot, TA_18), r.leaveShop(seeds);
    assert(r.itemCount == 2 && r.items[1].negative && r.itemSlots() == 3 && !r.exists[0][J_050]);
    // The Voucher that pays x1.5 for each held Planet of the hand played.
    double totals[2];
    for (int with : {0, 1}) {
        r = shop(), r.bought = 1u << VO_12;
        for (int i = 0; i < 3; i++) r.gainItem(Set::Planet, with && i < 2 ? planetOf(kHighCard) : planetOf(kFlush));
        r.next(), r.play(seeds), deal(r, 8), r.playCards(hand, 1, seeds);
        totals[with] = r.last.mult;
    }
    assert(totals[1] == totals[0] * 2.25);

    // Phase 14: a run loaded back goes on as it would have, the pack being opened included.
    static uint8_t bytes[save::kMax];
    auto onwards = [&] {
        std::string s = shelf(r);
        r.openPack(1, seeds);
        for (int i = 0; i < r.offerCount; i++) s += show(r.offers[i]);
        r.closePack(true, nullptr, 0);
        for (int i = 0; i < 5; i++) r.money = 50, r.reroll(seeds), s += shelf(r);
        r.leaveShop(seeds);
        return s + std::to_string(r.jokers.made);
    };
    r = shop(100, {J_070, J_150}), r.reroll(seeds);
    assert(save::write(bytes, r, seeds, 7, {.opening = 1}) < int(sizeof(Run)));  // the cards not given out stay off the card
    const std::string went = onwards();
    seeds.set("OTHER"), r = Run();
    save::Head head;
    assert(!save::read(bytes, r, seeds, 8, head));  // another build's
    bytes[3000] ^= 1, assert(!save::read(bytes, r, seeds, 7, head)), bytes[3000] ^= 1;
    assert(save::read(bytes, r, seeds, 7, head) && head.opening == 1 && onwards() == went);
    puts("shop ok");
}
