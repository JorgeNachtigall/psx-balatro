// Host test of the run's rules (`make test`).
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "../run.h"
using namespace run;

static luarng::Seeds seeds;

static bool beat(Run& r) {
    r.play(seeds);
    assert(r.states[r.blind] == BlindState::Current);
    r.hands = 0, r.discards = 0, r.score = r.target();
    assert(r.beaten());
    bool won = r.defeat(seeds);
    r.cashOut(seeds);
    r.next();
    assert(r.hands == 4 && r.discards == 3 && r.score == 0 && !r.beaten());
    return won;
}

static void structure() {
    Run r;
    r.pickBoss(seeds);
    assert(r.states[0] == BlindState::Select && r.states[1] == BlindState::Upcoming);
    assert(!beat(r) && r.ante == 1 && r.blind == kBig && r.money == 7);
    assert(r.states[0] == BlindState::Defeated && r.states[1] == BlindState::Select && r.states[2] == BlindState::Upcoming);
    // Skipping: a Tag, no money, no round.
    assert(r.skip(seeds) && r.tagCount == 1 && r.money == 7 && r.round == 1 && r.blind == kBoss);
    assert(r.states[1] == BlindState::Skipped && r.states[2] == BlindState::Select);
    // The Boss can't be skipped.
    assert(!r.skip(seeds) && r.blind == kBoss && r.tagCount == 1);
    assert(!beat(r) && r.ante == 2 && r.blind == kSmall);
    assert(r.states[0] == BlindState::Select && r.states[1] == BlindState::Upcoming && r.states[2] == BlindState::Upcoming);
    // Only the Boss of ante 8 wins; after it the run goes on (endless).
    int wins = 0;
    while (r.ante < 12) {
        int ante = r.ante, blind = r.blind;
        bool won = beat(r);
        assert(won == (ante == 8 && blind == kBoss));
        wins += won;
    }
    assert(wins == 1);
}

static void targets() {
    // kBlindAmountGame: the game's get_blind_amount run by tools/texts.lua, apart from setup.h's route
    for (int s = 0; s < 3; s++) for (int a = 0; a < 13; a++) assert(anteBase(a, s + 1) == kBlindAmountGame[s][a]);
    assert(anteBase(-3, 1) == 100 && anteBase(1000, 1) > 1e308);
    Run r;
    r.boss = BL_14;
    assert(r.target(kSmall) == 300 && r.target(kBig) == 450 && r.target(kBoss) == 600);
    r.boss = BL_19;
    assert(r.target(kBoss) == 300);
    r.ante = 2, r.boss = BL_26;
    assert(r.target(kBoss) == 3200);
    r.ante = 8, r.boss = BL_09;
    assert(r.target(kBoss) == 300000);
    r.plasma = true;
    assert(r.target(kBoss) == 600000);

    auto shows = [](double v, const char* s, bool commas = true, bool sci = false) {
        char b[24];
        return !strcmp(formatNumber(b, v, commas, sci), s);
    };
    assert(shows(0, "0") && shows(450, "450") && shows(3200, "3,200") && shows(1200000000, "1,200,000,000"));
    assert(shows(3200, "3200", false) && shows(99999999999.0, "99,999,999,999") && shows(1.8e11, "1.800e11"));
    assert(shows(7200000, "7.200e6", true, true) && shows(9.9999e12, "1.000e13") && shows(2.7e260, "2.700e260"));
    assert(shows(anteBase(1000, 1), "inf"));
}

static void bossPicks() {
    for (int n = 0; n < 300; n++) {
        char seed[9] = "1";
        snprintf(seed, sizeof seed, "B%d", n + 1);
        seeds.set(seed);
        Run r;
        bool seen[kBlindIds] = {};
        for (r.ante = 1; r.ante <= 16; r.ante++) {
            r.pickBoss(seeds);
            const BlindDef& d = kBlindDefs[r.boss];
            assert(d.boss && d.finisher == (r.ante % 8 == 0) && (d.finisher || d.minAnte <= r.ante));
            if (r.ante > 8) continue;
            assert(!seen[r.boss]);  // 8 antes always have an unused boss to offer
            seen[r.boss] = true;
        }
    }
}

// A run standing in the Boss round of the given boss.
static Run facing(BlindId b) {
    Run r;
    r.blind = kBoss, r.boss = b;
    r.play(seeds);
    return r;
}

static void effects() {
    const int h2 = 0, hK = 11, hA = 12, c2 = 13, d2 = 26, sJ = 39 + 9;
    const uint8_t five[5] = {h2, hK, hA, c2, d2};  // three 2s: (30 + 2 + 2 + 2) x 3
    auto score = [&](BlindId b, int n = 5) { Run r = facing(b); r.playCards(five, n, seeds); return r.score; };
    assert(score(BL_26) == 108 && score(BL_13) == 102 && score(BL_03) == 102 && score(BL_29) == 102 && score(BL_12) == 108);
    assert(score(BL_23) == 108 && score(BL_23, 4) == 0);
    const uint8_t king[1] = {hK};
    Run p = facing(BL_22);
    p.playCards(king, 1, seeds);
    assert(p.score == 5);  // a debuffed card still makes the hand
    p = facing(BL_23);
    p.playCards(king, 1, seeds);
    assert(p.last.blocked && !p.last.chips && !p.last.mult && p.hands == 3 && p.handTypes.state[kHighCard].played == 1);

    // The boss's rule only holds in its own round.
    Run r;
    r.boss = BL_13;
    r.play(seeds);
    assert(!r.cards[h2].debuffed);

    // BL_21: cards played in the first two rounds of the ante, forgotten once the Boss is beaten.
    r = Run();
    r.play(seeds), r.playCards(five, 3, seeds), r.defeat(seeds), r.next(), r.skip(seeds);
    r.boss = BL_21;
    assert(!r.cards[h2].debuffed);
    r.play(seeds);
    assert(r.cards[h2].debuffed && r.cards[hA].debuffed && !r.cards[c2].debuffed);
    r.playCards(five, 5, seeds);
    assert(r.score == 102 && !r.cards[c2].debuffed);
    r.defeat(seeds);
    for (const Card& c : r.cards) assert(!c.playedThisAnte && !c.debuffed);

    assert(facing(BL_19).hands == 1 && facing(BL_27).discards == 0 && facing(BL_27).hands == 4);
    assert(facing(BL_16).drawCount(0) == 7 && facing(BL_14).drawCount(0) == 8);
    r = facing(BL_24);
    assert(r.drawCount(0) == 8);
    r.useDiscard(seeds);
    assert(r.discards == 2 && r.drawCount(7) == 3);
    r.deckLeft = 2;
    assert(r.drawCount(7) == 2);
    r = facing(BL_25);
    r.playCards(five, 5, seeds);
    assert(r.money == -1);

    r = facing(BL_15);
    assert(r.drawnFaceDown(r.cards[h2], false, seeds));
    r.useDiscard(seeds);
    assert(!r.drawnFaceDown(r.cards[h2], false, seeds));
    r = facing(BL_10);
    assert(!r.drawnFaceDown(r.cards[h2], false, seeds) && r.drawnFaceDown(r.cards[h2], true, seeds));
    r = facing(BL_17);
    assert(r.drawnFaceDown(r.cards[sJ], false, seeds) && r.drawnFaceDown(r.cards[hK], false, seeds) && !r.drawnFaceDown(r.cards[hA], false, seeds));
    r = facing(BL_28);
    int down = 0;
    for (int i = 0; i < 7000; i++) down += r.drawnFaceDown(r.cards[h2], false, seeds);
    assert(down > 850 && down < 1150);

    // pickCard reaches every card; sortId is a permutation.
    int hits[5] = {}, total = 0;
    for (int i = 0; i < 500; i++) hits[r.pickCard(five, 5, seeds, RK_1774)]++;
    for (int h : hits) assert(h > 50);
    for (int c = 0; c < 52; c++) total += sortId(c);
    assert(total == 51 * 26);
}

static void cards() {
    Run r;
    bool age[kDeckSize] = {};
    double total = 0;
    for (int i = 0; i < kDeckSize; i++) {
        const Card& c = r.cards[i];
        assert(c.rank == i % 13 + 2 && c.suit == i / 13 && !age[c.age]);
        age[c.age] = true;
        total += c.chips();
    }
    assert(total == 4 * (54 + 30 + 11));
    assert(r.cards[12].chips() == 11 && r.cards[11].chips() == 10 && r.cards[8].chips() == 10 && r.cards[0].chips() == 2);
    auto face = [&](int id) { return r.cards[id].isFace(r.owned); };
    assert(!face(8) && face(9) && face(11) && !face(12));

    // Changing the enhancement keeps permanent chips only, and asks the boss again.
    r = facing(BL_21);
    Card& c = r.cards[5];
    c.playedThisAnte = c.debuffed = true, c.permanentChips = 15;
    r.setEnhancement(c, Enhancement::Glass);
    assert(c.enhancement == Enhancement::Glass && c.permanentChips == 15 && !c.playedThisAnte && !c.debuffed);
    r = facing(BL_13);
    assert(r.cards[5].debuffed);
    r.setEnhancement(r.cards[5], Enhancement::Steel);
    assert(r.cards[5].debuffed);  // still a Heart

}

static void levels() {
    struct { HandType t; double chips2, mult2, chips10, mult10; } want[] = {
        {kStraightFlush, 140, 12, 460, 44}, {kStraight, 60, 7, 300, 31}, {kFlush, 50, 6, 170, 22},
        {kPair, 25, 3, 145, 11}, {kHighCard, 15, 2, 95, 10}};
    for (auto& w : want) {
        Hands h;
        const HandState& s = h.state[w.t];
        assert(s.level == 1 && s.chips == kHandDefs[w.t].chips && s.mult == kHandDefs[w.t].mult);
        h.addLevels(w.t, 1);
        assert(s.level == 2 && s.chips == w.chips2 && s.mult == w.mult2);
        h.addLevels(w.t, 8);
        assert(s.level == 10 && s.chips == w.chips10 && s.mult == w.mult10);
    }
    Hands h;
    h.addLevels(kHighCard, -1);
    const HandState& s = h.state[kHighCard];
    assert(s.level == 0 && s.chips == 0 && s.mult == 1);
    h.addLevels(kHighCard, -5);
    assert(s.level == 0);
    for (int t = 0; t < kHandTypes; t++) assert(h.state[t].visible == (t > kFiveOfAKind) && !h.state[t].played);
}

// "9H KS:wild 2D:stone:d": cards with their modifiers, in order.
static int parse(const char* s, Card* out) {
    int n = 0;
    for (; *s; n++) {
        Card& c = out[n] = Card();
        c.rank = strchr("23456789TJQKA", *s) - "23456789TJQKA" + 2, c.suit = Suit(strchr("HCDS", s[1]) - "HCDS"), c.age = n;
        for (s += 2; *s == ':';) {
            if (!strncmp(s, ":wild", 5)) c.enhancement = Enhancement::Wild, s += 5;
            else if (!strncmp(s, ":stone", 6)) c.enhancement = Enhancement::Stone, s += 6;
            else if (!strncmp(s, ":bonus", 6)) c.enhancement = Enhancement::Bonus, s += 6;
            else if (!strncmp(s, ":mult", 5)) c.enhancement = Enhancement::Mult, s += 5;
            else if (!strncmp(s, ":glass", 6)) c.enhancement = Enhancement::Glass, s += 6;
            else if (!strncmp(s, ":steel", 6)) c.enhancement = Enhancement::Steel, s += 6;
            else if (!strncmp(s, ":goldseal", 9)) c.seal = Seal::Gold, s += 9;
            else if (!strncmp(s, ":gold", 5)) c.enhancement = Enhancement::Gold, s += 5;
            else if (!strncmp(s, ":lucky", 6)) c.enhancement = Enhancement::Lucky, s += 6;
            else if (!strncmp(s, ":foil", 5)) c.edition = Edition::Foil, s += 5;
            else if (!strncmp(s, ":holo", 5)) c.edition = Edition::Holographic, s += 5;
            else if (!strncmp(s, ":poly", 5)) c.edition = Edition::Polychrome, s += 5;
            else if (!strncmp(s, ":red", 4)) c.seal = Seal::Red, s += 4;
            else if (!strncmp(s, ":d", 2)) c.debuffed = true, s += 2;
            else assert(!"modifier");
        }
        if (*s == ' ') s++;
    }
    return n;
}
static Detected hand(const char* s, Owned own = {}) {
    Card cards[5];
    const Card* p[5];
    int n = parse(s, cards);
    for (int i = 0; i < n; i++) p[i] = &cards[i];
    return detect(p, n, own);
}

static void detection() {
    const Owned none, four{.fourFingers = true}, gap{.shortcut = true}, smeared{.smeared = true};
    constexpr int kRoyal = kHandTypes;  // a Straight Flush named kRoyalFlushName
    struct { const char* cards; Owned own; int type; const char* scoring; } want[] = {
        {"9H 9H 9H 9H 2H", none, kFourOfAKind, "1234"},
        {"9H 9H 9H 4H 2H", none, kFlush, "12345"},
        {"AS 2H 3C 4D 5S", none, kStraight, "12345"},
        {"QS KH AC 2D 3S", none, kHighCard, "3"},
        {"2H 5S:wild 9H KH 3H", none, kFlush, "12345"},
        {"2H 5S:wild:d 9H KH 3H", none, kHighCard, "4"},
        {"2H:d 5H:d 9H KH 3H", none, kFlush, "12345"},
        {"2H 5H:stone 9H KH 3H", none, kHighCard, "4"},
        {"5S 6S 7S 8H KS", four, kStraightFlush, "12345"},
        {"5S 6H 7C 8D 8S", four, kStraight, "12345"},
        {"AS KS QS JS 3H", four, kRoyal, "1234"},
        {"AS KS QS JS 3S", four, kStraightFlush, "12345"},
        {"2S 4H 6C 8D TS", gap, kStraight, "12345"},
        {"2S 5H 6C 7D 8S", gap, kHighCard, "5"},
        {"JS KH AC 2D 4S", gap, kHighCard, "3"},
        {"2H 5D 9H KD 3H", smeared, kFlush, "12345"},
        // Every type, and hands of fewer than five cards.
        {"7H 7H 7H 7H 7H", none, kFlushFive, "12345"},
        {"7H 4H 7H 4H 7H", none, kFlushHouse, "12345"},
        {"7H 7S 7H 7D 7C", none, kFiveOfAKind, "12345"},
        {"8S 9S TS JS QS", none, kStraightFlush, "12345"},
        {"TS JS QS KS AS", none, kRoyal, "12345"},
        {"KH 2C KD 2S KS", none, kFullHouse, "12345"},
        {"TS 4C TD 6H TH", none, kThreeOfAKind, "135"},
        {"AH AD QC 4H 4C", none, kTwoPair, "1245"},
        {"KS 9S 9D 6H 3D", none, kPair, "23"},
        {"9D 9S", none, kPair, "12"}, {"9D 9S 9H 9C", none, kFourOfAKind, "1234"}, {"2D", none, kHighCard, "1"},
        {"5S 6S 7S 8S", none, kHighCard, "4"}, {"5H 6S 7S 8S", four, kStraight, "1234"},
        {"KD:stone 2C", none, kHighCard, "2"}, {"TS KH JC QD", none, kHighCard, "2"}, {"9C 9H:stone 4D", none, kHighCard, "1"},
    };
    for (auto& w : want) {
        Detected d = hand(w.cards, w.own);
        int mask = 0;
        for (const char* c = w.scoring; *c; c++) mask |= 1 << (*c - '1');
        if (strcmp(d.name(), w.type == kRoyal ? kRoyalFlushName : kHandNames[w.type]) || d.cards != mask) printf("%s: %s %x\n", w.cards, d.name(), d.cards), assert(false);
    }
    assert(hand("9H 9H 9H 4H 2H").has(kThreeOfAKind) && hand("5S 6H 7C 8D 8S", four).has(kPair));
    assert(hand("KH 2C KD 2S KS").has(kTwoPair) && !hand("9H 9D 9S 9C 2H").has(kTwoPair) && hand("9H 9D 9S 9C 2H").has(kPair));
    assert(hand("7H 7S 7H 7D 7C").has(kFourOfAKind));

    Card c;
    parse("QH:wild:d", &c);
    assert(!c.isSuit(kHearts, SuitCheck::Normal, none) && c.isSuit(kSpades, SuitCheck::IgnoreDebuff, none));
    assert(!c.isSuit(kSpades, SuitCheck::Flush, none) && c.isSuit(kHearts, SuitCheck::Flush, none));
    assert(!c.isFace(none) && c.isFace(none, true));
    parse("2H:stone", &c);
    assert(!c.isFace(none) && c.isFace({.pareidolia = true}) && !c.rankOf());
}

static void scoring() {
    // Puts the cards in slots 0.. of a fresh run and plays them.
    auto play = [](Run r, const char* s) {
        const uint8_t ids[5] = {0, 1, 2, 3, 4};
        r.play(seeds);
        r.playCards(ids, parse(s, r.cards), seeds);
        return r;
    };
    auto is = [](const Run& r, double chips, double mult, double total) {
        return r.last.chips == chips && r.last.mult == mult && r.last.total == total && r.score == total;
    };
    Run r = play({}, "KS 9S 9D 6H 3D");
    assert(is(r, 28, 2, 56) && r.last.scoring == 0b00110 && r.hands == 3 && r.handsPlayed == 1);
    const HandState& pair = r.handTypes.state[kPair];
    assert(pair.played == 1 && pair.playedThisRound == 1 && r.cards[0].playedThisAnte && !r.cards[5].playedThisAnte);
    r.next();
    assert(pair.played == 1 && pair.playedThisRound == 0);

    Run splash, capped, levelled;
    splash.jokers.add(J_052), splash.jokersChanged();
    r = play(splash, "KS 9S 9D 6H 3D");
    assert(is(r, 47, 2, 94) && r.last.hand.type == kPair);  // J_052 scores every card, same hand
    assert(is(play({}, "TS JS QS KS AS"), 151, 8, 1208));
    capped.chipsCapped = true, capped.money = 20;
    assert(is(play(capped, "9C 9D"), 20, 2, 40));
    capped.money = -3;
    assert(is(play(capped, "9C 9D"), 0, 2, 0));
    levelled.handTypes.addLevels(kPair, 2);
    assert(is(play(levelled, "9C 9D"), 58, 4, 232));
    assert(is(play({}, "9S:d 9D"), 19, 2, 38));
    r = play({}, "9S 9D 2C:stone");  // the Stone Card scores too
    assert(is(r, 78, 2, 156) && r.last.scoring == 0b111);
    assert(!Run().handTypes.state[kFlushFive].visible && play({}, "7H 7H 7H 7H 7H").handTypes.state[kFlushFive].visible);

    // Two hands add up; numbers past 2^52 and infinity survive the floor.
    const uint8_t ids[1] = {12};
    r = {};
    r.play(seeds), r.playCards(ids, 1, seeds), r.playCards(ids, 1, seeds);
    assert(r.score == 32 && r.hands == 2 && r.handTypes.state[kHighCard].played == 2);
    r.handTypes.state[kHighCard].mult = 1e200, r.playCards(ids, 1, seeds);
    assert(r.last.total == 16 * 1e200);
    r.handTypes.state[kHighCard].mult = 1.7e308, r.playCards(ids, 1, seeds);
    assert(r.score > 1.79e308 && r.beaten());
}

static void rolls() {
    struct { const char* seed; double hash, lucky1, lucky2, glass; int misprint1, misprint2; } want[] = {
        {"TEST", 0.40490660613522778, 0.17027163072591489, 0.26379776205595706, 0.90700316328222597, 4, 23},
        {"ABCD1234", 0.040357189049984754, 0.75738773139699611, 0.80548274587141266, 0.3490732126277456, 23, 16},
        {"7LB2WVPK", 0.17691054639954018, 0.43617508388709481, 0.24512050431832066, 0.38110260326712253, 13, 13}};
    luarng::Seeds s;
    for (auto& w : want) {
        s.set(w.seed);
        assert(s.hashed == w.hash && s.roll(RK_1998) == w.lucky1);
        // Other streams in between don't disturb this one.
        assert(s.roll(RK_1722) == w.glass && s.roll(RK_2018, 0, 23) == w.misprint1);
        assert(s.roll(RK_1998) == w.lucky2 && s.roll(RK_2018, 0, 23) == w.misprint2);
    }
    assert(luarng::pseudohash("glassTEST") == 0.22048058865271969);
    s.set("TEST");
    assert(s.pseudoseed(RK_1998) == 0.30649636214091391 && s.keys[0].v == 0.2080861181466);

    // 1 in 5 hits at 0.170 but not at 0.264; doubled luck, 2 in 5, hits both.
    s.set("TEST");
    assert(s.chance(RK_1998, 5, 1) && !s.chance(RK_1998, 5, 1));
    s.set("TEST");
    assert(s.chance(RK_1998, 5, 2) && s.chance(RK_1998, 5, 2));
    int hits = 0;
    for (int i = 0; i < 20000; i++) hits += s.chance(RK_1722, 4, 1);
    assert(hits > 4700 && hits < 5300);

    // Long names keep their own streams.
    double a = s.pseudoseed(RK_1793), b = s.pseudoseed("incantation_creatf");
    assert(a != b && s.keys[s.count - 2].v != s.keys[s.count - 1].v);
    {  // gap-audit A4: full, the lowest ante's streams go, so late streams never restart; a lasting one keeps its place
        luarng::Seeds f, g;
        f.set("ENDLESS1"), g.set("ENDLESS1");
        const double lasting = f.roll(RK_1998);
        char k[32];
        for (int ante = 1; ante <= 40; ante++) for (int n = 0; n < 30; n++) snprintf(k, sizeof k, "shop%d_%d", n, ante), f.roll(k);
        assert(f.count < luarng::Seeds::kKeys && luarng::Seeds::anteOf("cdt18") == 18 && luarng::Seeds::anteOf("rarity5sho") == 5 && luarng::Seeds::anteOf(RK_1998) == 0);
        g.roll(RK_1998);
        assert(f.roll(RK_1998) == g.roll(RK_1998) && lasting != f.roll(RK_1998));
        const double r1 = f.roll("cdt40"), r2 = f.roll("cdt40");  // a new name at ante 40 starts fresh and moves on
        assert(r1 != r2);
    }
    assert(luarng::selfTest() == 0);
}

static void jokers() {
    auto with = [](std::initializer_list<JokerId> ids) {
        Run r;
        for (JokerId id : ids) assert(r.jokers.add(id));
        r.jokersChanged();
        return r;
    };
    auto answers = [](const Run& r, int i) { return r.jokers.resolve(i); };
    Run r = with({J_123, J_006});
    assert(answers(r, 0).index == 1 && answers(r, 0).copy && answers(r, 1).index == 1 && !answers(r, 1).copy);
    r = with({J_123, J_138});
    assert(answers(r, 0).index == -1 && answers(r, 1).index == -1);
    r = with({J_006, J_123});
    assert(answers(r, 0).index == 0 && answers(r, 1).index == -1);
    r = with({J_006, J_138});
    assert(answers(r, 1).index == 0);
    assert(answers(with({J_138}), 0).index == -1 && answers(with({J_123}), 0).index == -1);
    r = with({J_123, J_123, J_006, J_138});  // chains
    assert(answers(r, 0).index == 2 && answers(r, 1).index == 2 && answers(r, 3).index == 2);
    r.jokers.list[2].debuffed = true;
    assert(answers(r, 0).index == -1 && answers(r, 2).index == -1);
    r = with({J_123, J_006});
    r.jokers.list[0].debuffed = true;
    assert(answers(r, 0).index == -1 && answers(r, 1).index == 1);

    // Owning: a debuffed Joker doesn't count, nor does copying one.
    r = with({J_123, J_052});
    assert(r.owned.splash && !r.owned.smeared);
    r.jokers.list[1].debuffed = true, r.jokersChanged();
    assert(!r.owned.splash);

    auto total = [&](std::initializer_list<JokerId> ids, const char* s) {
        const uint8_t slots[5] = {0, 1, 2, 3, 4};
        Run run = with(ids);
        run.play(seeds);
        run.playCards(slots, parse(s, run.cards), seeds);
        return run.last;
    };
    const char* pair = "9S 9D";  // 28 x 2
    assert(total({J_006}, pair).total == 28 * 10 && total({J_011}, pair).total == 78 * 2 && total({J_131}, pair).total == 28 * 4);
    assert(total({J_123, J_006}, pair).total == 28 * 18 && total({J_006, J_138}, pair).total == 28 * 18);
    // Left to right matters: (2 + 8) x 2, then 2 x 2 + 8.
    assert(total({J_006, J_131}, pair).total == 28 * 20 && total({J_131, J_006}, pair).total == 28 * 12);
    assert(total({J_007, J_008, J_133}, pair).total == 56);
    // What the hand contains, not what it is: a Flush holding three of a kind.
    assert(total({J_007, J_006, J_135}, "9H 9H 9H 4H 2H").total == 68 * ((4 + 12 + 8) * 2));
    assert(total({J_008, J_132, J_131}, "KH KD KS 2C 2S").total == 74 * (4 + 10) * 3 * 2);
    assert(total({J_018, J_009}, "5S 6H 7C 8D").total == 56 * 16);
    HandResult h = total({J_123, J_006}, pair);
    assert(h.beatCount == 4 && !h.beats[1].joker && h.beats[1].chips == 28 && h.beats[2].joker && h.beats[2].index == 0 && h.beats[2].mult == 10);
    assert(h.baseChips == 10 && h.baseMult == 2);

    Run full;
    for (int i = 0; i < kMaxJokers; i++) assert(full.jokers.add(J_006));
    assert(!full.jokers.add(J_006));
}

// Phase 6 of the guide and the bosses that act on hands, money, levels, draws and Jokers.
static void bosses() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4};
    auto start = [](BlindId b, int ante = 1) { Run r; r.ante = ante, r.blind = kBoss, r.boss = b; return r; };
    auto hand = [&](Run& r, const char* s) {
        uint8_t n = parse(s, r.cards);
        for (int i = 0; i < n; i++) r.cards[i].debuffed = r.bossDebuffs(r.cards[i]);
        r.playCards(ids, n, seeds);
        return r.last;
    };
    auto is = [](const HandResult& h, double chips, double mult, double total) { return h.chips == chips && h.mult == mult && h.total == total; };

    Run r = start(BL_11);
    r.play(seeds);
    assert(is(hand(r, "9C 9D"), 23, 1, 23) && r.triggered && is(hand(r, "9C"), 12, 1, 12));
    r = start(BL_02), r.handTypes.addLevels(kPair, 2), r.play(seeds);
    assert(is(hand(r, "9C 9D"), 43, 3, 129) && r.handTypes.state[kPair].level == 2 && r.last.level == 2);
    hand(r, "9C 9D"), hand(r, "9C 9D");
    assert(r.handTypes.state[kPair].level == 1 && !r.triggered);
    r = start(BL_23), r.play(seeds);
    assert(is(hand(r, "9C 9D"), 0, 0, 0) && r.triggered && r.handTypes.state[kPair].played == 1);

    r = start(BL_04), r.play(seeds);
    assert(!hand(r, "9C 9D").blocked && !hand(r, "KC").blocked && hand(r, "2C 2D").blocked && hand(r, "AC").blocked);
    r = start(BL_18), r.play(seeds);
    assert(!hand(r, "9C 9D").blocked && hand(r, "KC").blocked && !hand(r, "2C 2D").blocked && r.mouthHand == kPair);
    r.defeat(seeds), r.next();
    assert(r.mouthHand == kHandTypes);

    // BL_20's hand only moves when a Boss is beaten; ties go to the better one.
    r = start(BL_20), r.play(seeds), r.money = 30;
    hand(r, "9C 9D");
    assert(r.money == 30 && r.oxHand == kHighCard);
    assert(hand(r, "KC").total == 15 && r.money == 0);
    r.defeat(seeds);
    assert(r.oxHand == kPair);
    r = start(BL_20), r.money = -4, r.play(seeds), hand(r, "KC");
    assert(r.money == 0);

    // BL_14 takes two different held cards; nobody else does.
    uint8_t held[6] = {10, 11, 12, 13, 14, 15};
    r = start(BL_14), r.play(seeds);
    assert(r.hook(held, 6, seeds) == 4);
    for (int i = 1; i < 4; i++) assert(held[i] > held[i - 1]);
    assert(r.hook(held, 1, seeds) == 0 && start(BL_26).hook(held, 4, seeds) == 4);

    r = start(BL_06), r.play(seeds), r.drawn(held, 4, seeds);
    int forced = 0;
    for (const Card& c : r.cards) forced += c.forced;
    r.drawn(held, 4, seeds);
    for (const Card& c : r.cards) forced += c.forced;
    assert(forced == 2);  // the same single card both times

    // BL_07: always exactly one, never the same twice, and only after a hand.
    r = start(BL_07);
    for (JokerId id : {J_006, J_052, J_131}) r.jokers.add(id);
    r.play(seeds);
    for (int i = 0, was = -1; i < 50; i++) {
        r.heartReady = true, r.drawn(held, 4, seeds);
        int now = -1;
        for (int k = 0; k < 3; k++) if (r.jokers.list[k].debuffed) assert(now == -1), now = k;
        assert(now >= 0 && now != was && r.owned.splash == (now != 1));
        was = now;
        r.drawn(held, 4, seeds);
        assert(r.jokers.list[now].debuffed);
    }
    r.defeat(seeds);
    assert(r.owned.splash && !r.jokers.list[0].debuffed && !r.jokers.list[2].debuffed);

    r = start(BL_05);
    for (JokerId id : {J_006, J_007, J_008, J_009, J_010}) r.jokers.add(id);
    r.play(seeds);
    int sum = 0;
    for (int i = 0; i < 5; i++) assert(r.jokers.list[i].faceDown), sum += r.jokers.list[i].id;
    assert(sum == J_006 + J_007 + J_008 + J_009 + J_010);
    r.defeat(seeds);
    assert(!r.jokers.list[0].faceDown);

    r = Run(), r.money = 23, r.play(seeds), r.hands = 2, r.cashOut(seeds);
    assert(r.money == 23 + 3 + 2 + 4);
    r.money = 80, r.hands = 0, r.cashOut(seeds);
    assert(r.money == 88);
}

// Phase 7 of the guide: Jokers that act before the hand scores.
static void beforeJokers() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4};
    auto with = [](std::initializer_list<JokerId> list, BlindId boss = BL_00) {
        Run r;
        if (boss != BL_00) r.blind = kBoss, r.boss = boss;
        for (JokerId id : list) assert(r.jokers.add(id));
        r.jokersChanged(), r.play(seeds);
        return r;
    };
    auto hand = [&](Run& r, const char* s, Enhancement first = Enhancement::None) {
        int n = parse(s, r.cards);
        if (first != Enhancement::None) r.cards[0].enhancement = first;
        for (int i = 0; i < n; i++) r.cards[i].debuffed = r.bossDebuffs(r.cards[i]);
        r.playCards(ids, n, seeds);
        return r.last;
    };
    auto is = [](const HandResult& h, double chips, double mult) {
        double off = h.mult - mult;
        return h.chips == chips && off < 1e-9 && off > -1e-9;
    };
    auto stored = [](const Run& r, int i) { return r.jokers.list[i].stored; };
    // Seeds whose next `space` roll hits, or misses.
    auto space = [](bool hits) {
        char seed[9];
        for (int i = 1;; i++) {
            snprintf(seed, sizeof seed, "S%d", i), seeds.set(seed);
            if (seeds.chance(RK_2347, 4, 1) == hits) { seeds.set(seed); return; }
        }
    };

    Run r = with({J_045});
    space(true);
    assert(is(hand(r, "9S 9D"), 43, 3) && r.handTypes.state[kPair].level == 2 && r.last.level == 2);
    assert(r.last.beats[0].kind == Beat::LevelUp && r.last.baseChips == 10 && r.last.beats[0].chips == 25);
    r = with({J_045}), space(false);
    assert(is(hand(r, "9S 9D"), 28, 2) && r.handTypes.state[kPair].level == 1);
    r = with({J_123, J_045}), space(false);  // the copy rolls too, on the same stream
    double used = (hand(r, "9S 9D"), seeds.keys[0].v);
    space(false), seeds.roll(RK_2347), seeds.roll(RK_2347);
    assert(seeds.keys[0].v == used);
    r = with({J_045}, BL_23), seeds.set("S1"), hand(r, "9S 9D");
    assert(r.last.blocked && !seeds.count);  // a blocked hand asks nobody, so nothing rolls

    r = with({J_098});
    assert(is(hand(r, "KS KD 4S 4D"), 48, 4) && stored(r, 0).mult == 2);
    hand(r, "KS KD"), hand(r, "KS KD KH 4S 4D");
    assert(stored(r, 0).mult == 4);  // a Full House holds Two Pair
    r = with({J_123, J_098});
    assert(is(hand(r, "KS KD 4S 4D"), 48, 6) && stored(r, 1).mult == 2);  // the copy, asked first, doesn't grow...
    assert(r.last.beatCount == 1 + 4 + 2);                                // ...but both pay
    r = with({J_065});
    assert(is(hand(r, "9S 9D 4C 2H"), 32, 2) && hand(r, "9S 9D").chips == 32);
    r = with({J_049});
    assert(is(hand(r, "5S 6H 7C 8D 9S"), 80, 4) && is(hand(r, "9S"), 29, 1));

    r = with({J_058});
    assert(is(hand(r, "9S"), 14, 2) && is(hand(r, "9S"), 14, 3));
    r.useDiscard(seeds);
    assert(stored(r, 0).mult == 1);
    r.useDiscard(seeds), r.useDiscard(seeds);
    assert(stored(r, 0).mult == 0);
    r = with({J_058}, BL_14), hand(r, "9S"), hand(r, "9S");
    uint8_t held[3] = {10, 11, 12};
    r.hook(held, 3, seeds);
    assert(stored(r, 0).mult == 1);  // two cards, one discard
    r = with({J_058}, BL_23);
    assert(hand(r, "9S").blocked && stored(r, 0).mult == 0);

    r = with({J_044});
    assert(is(hand(r, "9S"), 14, 2) && is(hand(r, "9S 9D KC"), 28, 4));  // a face that doesn't score is fine
    assert(is(hand(r, "KS"), 15, 1) && stored(r, 0).mult == 0);
    r = with({J_044}, BL_22);
    assert(is(hand(r, "KS"), 5, 2));  // a debuffed King is no face

    r = with({J_075});
    assert(is(hand(r, "9S 9D"), 28, 2) && stored(r, 0).xmult == 1);
    assert(is(hand(r, "9S"), 14, 1.2) && is(hand(r, "9S"), 14, 1));  // level with Pair: grows; ahead of it: resets

    r = with({J_068});
    assert(is(hand(r, "9S 9D", Enhancement::Glass), 28, 2.2) && r.last.total == 61 && r.cards[0].enhancement == Enhancement::None);
    assert(r.last.beats[0].kind == Beat::Say && !strcmp(r.last.beats[0].say, v_a_xmult) && r.last.beats[0].amount > 1.09 && r.last.beats[0].kicks == 1);  // the eaten card shakes too
    r = with({J_068});
    assert(is(hand(r, "9S 9D KC:stone"), 38, 2.2));
    r = with({J_068}, BL_03);
    assert(is(hand(r, "9C:stone 9D"), 14, 1.1) && r.cards[0].debuffed && r.triggered);
    r = with({J_068}, BL_12);
    assert(is(hand(r, "9S 9D", Enhancement::Glass), 19, 2) && r.cards[0].enhancement == Enhancement::Glass);

    r = with({J_076, J_068});
    assert(is(hand(r, "KS KD"), 30, 2.4) && stored(r, 1).xmult == 1.2);
    assert(r.cards[0].enhancement == Enhancement::None && r.cards[1].enhancement == Enhancement::None);
    r = with({J_068, J_076});
    assert(is(hand(r, "KS KD"), 30, 2) && r.cards[0].enhancement == Enhancement::Gold && r.cards[1].enhancement == Enhancement::Gold);
    r = with({J_068, J_076, J_068});  // eaten, turned Gold, and not eaten again
    hand(r, "KS", Enhancement::Glass);
    assert(stored(r, 0).xmult == 1.1 && stored(r, 2).xmult == 1 && r.cards[0].enhancement == Enhancement::Gold);

    r = with({J_060, J_123, J_060}), r.jokers.list[0].wants = kPair, r.jokers.list[2].wants = kPair;
    hand(r, "9S 9D");
    assert(r.money == 4 + 12 && !r.pending);
    hand(r, "9S 9D 9C");  // contains a Pair, but isn't one
    assert(r.money == 16);
    bool got[kHandTypes] = {};
    for (int i = 0; i < 300; i++) {
        HandType was = r.jokers.list[0].wants;
        r.states[kSmall] = BlindState::Current, r.blind = kSmall, r.defeat(seeds);
        assert(r.jokers.list[0].wants != was);
        got[r.jokers.list[0].wants] = true;
    }
    for (int t = 0; t < kHandTypes; t++) assert(got[t] == (t > kFiveOfAKind));  // the secret hands are hidden

    r = with({J_051, J_138});
    r.cards[0].permanentChips = 5;
    hand(r, "9S:wild");
    assert(r.deckSize == 54 && r.last.addedCount == 2 && r.last.added[0] == 52 && r.last.added[1] == 53);
    assert(r.cards[52].rank == 9 && r.cards[52].suit == kSpades && r.cards[52].enhancement == Enhancement::Wild && r.cards[52].age > 51);
    hand(r, "9S");  // only the round's first hand
    assert(r.deckSize == 54);
    r.defeat(seeds), r.next();
    assert(r.deckLeft == 54 && r.deckSize == 54);
    r.play(seeds), hand(r, "9S 4D");  // only a single card
    assert(r.deckSize == 54);
    r = with({J_051}), r.idsUsed = r.deckSize = kMaxCards, hand(r, "9S");
    assert(r.deckSize == kMaxCards && !r.last.addedCount);
    r.cards[52].age = 52, r.cards[60].age = 60;
    const uint8_t twins[3] = {60, 7, 52};  // added cards come last, in the order they were made
    int hits[3] = {};
    for (int i = 0; i < 300; i++) hits[r.pickCard(twins, 3, seeds, RK_1774)]++;
    for (int h : hits) assert(h > 50);

    r = with({J_058, J_068}), r.jokers.list[0].debuffed = true;
    assert(is(hand(r, "9S"), 14, 1) && stored(r, 0).mult == 0);

    char b[24];
    auto shows = [&](double v, const char* s) { return !strcmp(formatNumber(b, v), s); };
    assert(shows(1.1, "1.1") && shows(2.25, "2.25") && shows(1 + 0.1 * 2, "1.2") && shows(0.05, "0.05"));
    assert(shows(12.5, "12.5") && shows(61.6, "61.6") && shows(123.4, "123") && shows(1234.5, "1,235") && shows(1.999, "2"));
}

// Phase 8 of the guide: what scoring cards give, retriggers, and the Jokers that answer each card.
static void scoringCards() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4};
    auto with = [](std::initializer_list<JokerId> list) {
        Run r;
        r.ancientSuit = kClubs, r.idolRank = kKing, r.idolSuit = kHearts;
        for (JokerId id : list) assert(r.jokers.add(id));
        r.jokersChanged(), r.play(seeds);
        return r;
    };
    auto hand = [&](Run& r, const char* s) { r.playCards(ids, parse(s, r.cards), seeds); return r.last; };
    {  // table B: J_065 at 0 chips and a 2-card hand still says "+0" (CL:3901)
        Run r = with({J_065});
        const HandResult& h = hand(r, "9C 9D");
        bool zero = false;
        for (int k = 0; k < h.beatCount; k++) zero |= h.beats[k].joker && h.beats[k].kind == Beat::Chips && h.beats[k].amount == 0;
        assert(zero && h.chips == 28);
    }
    {  // C: a Joker acting on a card names it, so both shake and the text goes over the card
        Run r = with({J_002});
        const HandResult& h = hand(r, "AD");
        bool on = false;
        for (int k = 0; k < h.beatCount; k++) on |= h.beats[k].joker && h.beats[k].kind == Beat::Mult && h.beats[k].alsoCard == 0;
        assert(on);
    }
    auto check = [&](std::initializer_list<JokerId> list, const char* s, double chips, double mult, int money = 0) {
        Run r = with(list);
        hand(r, s);
        if (r.last.chips != chips || r.last.mult != mult || r.money != 4 + money)
            printf("%s: %g x %g, $%d\n", s, r.last.chips, r.last.mult, r.money), assert(false);
    };
    // Moves a stream to just before a roll that hits (or misses) "1 in n".
    auto next = [](const char* key, int n, bool hits) {
        char seed[9];
        for (int i = 1;; i++) {
            snprintf(seed, sizeof seed, "S%d", i), seeds.set(seed);
            if (seeds.chance(key, n, 1) == hits) { seeds.set(seed); return; }
        }
    };

    // The guide's table.
    check({}, "9S 9D 4C:stone", 78, 2);
    check({}, "AS:glass:poly", 16, 3);
    check({J_056}, "9S:red", 28, 1);
    check({J_115, J_102}, "9S:red", 50, 1);
    check({J_078, J_104}, "KS", 15, 7);
    check({J_104, J_078}, "KS", 15, 12);
    seeds.set("TEST");
    check({}, "2S:lucky 3S:lucky 4S:lucky 5S:lucky 6S:lucky", 120, 28);
    seeds.set("ABCD1234");
    Run r = with({});
    r.luck = 2, hand(r, "2S:lucky:red 3S:lucky 4S:lucky 5S:lucky 6S:lucky:red");
    assert(r.last.chips == 128 && r.last.mult == 28);

    // Each modifier, and their order: chips, mult, money, x mult, then the edition.
    check({}, "9S:bonus", 44, 1), check({}, "9S:mult", 14, 5), check({}, "9S:glass", 14, 2);
    check({}, "9S:goldseal", 14, 1, 3), check({}, "9S:foil", 64, 1), check({}, "9S:holo", 14, 11);
    check({}, "9S:glass:holo", 14, 12);
    check({}, "9S:steel", 14, 1), check({}, "9S:gold", 14, 1), check({}, "9S:wild", 14, 1);
    check({}, "9S:glass:foil:red:d", 5, 1);  // debuffed: nothing at all
    r = with({});
    r.cards[0].permanentChips = 7, hand(r, "9S");  // parse() makes a fresh card, so set it again
    r.cards[0].permanentChips = 7, r.playCards(ids, 1, seeds);
    assert(r.last.chips == 21);

    // Each Joker, with a card it wants and one it doesn't.
    check({J_002}, "9S 9D", 28, 5), check({J_003}, "9H 9D", 28, 5), check({J_004}, "9S 9D", 28, 5), check({J_005}, "9C 9D", 28, 5);
    check({J_002}, "9S 9C:wild", 28, 5), check({J_113, J_002}, "9S 9H", 28, 5), check({J_002}, "9S 9D:d", 19, 2);
    check({J_118}, "9S 9D", 78, 2), check({J_119}, "9C 9D", 28, 9), check({J_116}, "9S 9D", 28, 2, 1);
    check({J_099}, "9C 9D", 28, 3), check({J_127}, "KH KS", 30, 4), check({J_127}, "9H", 14, 1);
    check({J_033}, "KS", 45, 1), check({J_033}, "AS", 16, 1), check({J_037, J_033}, "AS", 46, 1);
    check({J_078}, "AS KS KD", 25 + 5, 4);  // only the first face that scores
    check({J_078}, "KS:d KD", 20, 4);       // a debuffed King is no face
    check({J_147}, "QS", 15, 2), check({J_147}, "JS", 15, 1);
    check({J_041}, "AS", 36, 5), check({J_041}, "KS", 15, 1);
    for (const char* c = "A2358"; *c; c++) { char t[3] = {*c, 'S', 0}; Run f = with({J_031}); assert(hand(f, t).mult == 9); }
    for (const char* c = "4679TJQK"; *c; c++) { char t[3] = {*c, 'S', 0}; Run f = with({J_031}); assert(hand(f, t).mult == 1); }
    for (const char* c = "23456789TJQKA"; *c; c++) {
        char t[3] = {*c, 'S', 0};
        Run even = with({J_039}), odd = with({J_040}), plain = with({});
        assert(hand(even, t).mult == (strchr("2468T", *c) ? 5 : 1));
        assert(hand(odd, t).chips == hand(plain, t).chips + (strchr("A3579", *c) ? 31 : 0));
    }
    check({J_039, J_040, J_031}, "8C:stone", 55, 1);  // a Stone Card has no rank
    check({J_101}, "TS", 25, 5), check({J_101}, "4S", 19, 5), check({J_101}, "9S", 14, 1);
    check({J_106}, "9S:gold", 14, 1, 4), check({J_106}, "9S:goldseal", 14, 1, 3);
    check({J_026}, "8S", 13, 1);
    next(RK_1238, 2, true), check({J_117}, "9H", 14, 1.5);
    next(RK_1238, 2, false), check({J_117}, "9H", 14, 1);
    next(RK_1258, 2, true), check({J_042}, "KH", 15, 1, 2);
    next(RK_1258, 2, false), check({J_042}, "KH", 15, 1);
    // No roll unless the card fits.
    seeds.set("TEST"), check({J_117, J_042, J_026}, "9S 8S", 14, 1);
    assert(!seeds.count);
    check({J_123, J_117}, "9S", 14, 1), check({}, "9S:lucky:d", 5, 1);
    assert(!seeds.count);

    // Growth: J_056 is kept by the card, and a copy adds too; J_124 and J_091 grow once a trigger, the owner only.
    r = with({J_123, J_056}), hand(r, "9S:red");
    assert(r.last.chips == 5 + 9 + 19 && r.cards[0].permanentChips == 20);
    r = with({J_123, J_124}), hand(r, "2S:red");
    assert(r.jokers.list[1].stored.chips == 16 && r.last.chips == 5 + 4 + 32);
    r = with({J_091}), r.luck = 15, hand(r, "9S:lucky:red");  // both rolls always hit: still one growth a trigger
    assert(r.jokers.list[0].stored.xmult == 1.5 && r.last.mult == 41 * 1.5 && r.money == 44);
    r = with({J_091}), hand(r, "9S");
    assert(r.jokers.list[0].stored.xmult == 1);

    // Retriggers.
    check({J_109}, "KS", 25, 1), check({J_109}, "AS", 16, 1);
    check({J_036}, "5S", 15, 1), check({J_036}, "6S", 11, 1), check({J_123, J_036}, "2S", 11, 1);
    check({J_115}, "AS 9S 9D", 10 + 27 + 9, 2), check({J_115}, "9S:d 9D", 19, 2);
    r = with({J_028}), hand(r, "9S");
    assert(r.last.chips == 14);
    r.hands = 1, hand(r, "9S");
    assert(r.last.chips == 23);
    // J_093-style money stays pending until the hand is over; the cap sees only what you had.
    r = with({}), r.chipsCapped = true, r.money = 10, hand(r, "9S:goldseal");
    assert(r.last.chips == 10 && r.money == 13);

    // This round's targets: a card of the deck, and never the same suit twice running.
    seeds.set(RK_0888);
    Run a, b;
    a.begin(seeds), seeds.set(RK_0888), b.begin(seeds);
    assert(a.idolRank == b.idolRank && a.idolSuit == b.idolSuit && a.ancientSuit == b.ancientSuit);
    for (Card& c : a.cards) c.enhancement = Enhancement::Stone;
    a.cards[20].enhancement = Enhancement::None;  // the 9 of Clubs, the only card with a rank
    bool suits[4] = {};
    for (int i = 0; i < 200; i++) {
        Suit was = a.ancientSuit;
        a.pickTargets(seeds);
        assert(a.ancientSuit != was && a.idolRank == 9 && a.idolSuit == kClubs);
        suits[a.ancientSuit] = true;
    }
    for (bool seen : suits) assert(seen);
    a.cards[20].enhancement = Enhancement::Stone, a.pickTargets(seeds);
    assert(a.idolRank == kAce && a.idolSuit == kSpades);
    seeds.set("TEST"), r = with({}), r.ante = 12, r.pickTargets(seeds);
    assert(!strcmp(seeds.keys[0].name, "idol12") && !strcmp(seeds.keys[1].name, "anc12"));
}

// Phase 9 of the guide: the cards still in hand.
static void heldCards() {
    auto with = [](std::initializer_list<JokerId> list) {
        Run r;
        for (JokerId id : list) assert(r.jokers.add(id));
        r.jokersChanged(), r.play(seeds);
        return r;
    };
    // Played cards go in slots 0.., held ones in 10..
    auto play = [](Run& r, const char* played, const char* held) {
        const uint8_t ids[5] = {0, 1, 2, 3, 4}, rest[5] = {10, 11, 12, 13, 14};
        int n = parse(played, r.cards);
        r.playCards(ids, n, seeds, rest, parse(held, r.cards + 10));
        return r.last;
    };
    auto check = [&](std::initializer_list<JokerId> list, const char* played, const char* held, double mult, double total, int money = 4) {
        Run r = with(list);
        play(r, played, held);
        if (r.last.mult != mult || r.last.total != total || r.money != money)
            printf("%s | %s: x %g = %g, $%d\n", played, held, r.last.mult, r.last.total, r.money), assert(false);
    };
    // The guide's table.
    check({J_072, J_019}, "AS", "KH:steel:red 2H", 11.390625, 182);
    check({J_029}, "AS", "AH KS", 21, 336);
    check({J_029}, "AS", "3H KS 3C:d", 1, 16);
    check({}, "AS", "KH:foil:red", 1, 16);
    check({J_051}, "9S:steel", "", 1.5, 21);

    check({J_072}, "AS", "KH KS:d QH KC:stone", 1.5, 24);
    check({J_140, J_019}, "AS", "QH KS QC:d", 27, 432);
    check({J_140, J_123, J_019}, "AS", "QH", 40, 640);  // J_019 and its copy: three passes
    check({J_123, J_140, J_019, J_138}, "AS", "QH", 1 + 13 * 3 * 2, 79 * 16);  // J_138, by way of J_123
    check({J_029}, "AS", "AH AD:stone", 23, 368);   // only Aces: 11 x 2
    check({J_029}, "AS", "2C:stone 5H 5D:red", 21, 336);  // ties: the right one, here twice
    check({}, "AS", "9H:steel:d:red 9C:steel", 1.5, 24);
    check({J_072, J_140}, "AS", "KH QH", 14.5, 232), check({J_072, J_140}, "AS", "QH KH", 21, 336);
    check({J_072, J_019}, "KS KD", "AS", 2, 60);  // played Kings aren't held
    Run r = with({J_072});
    r.blind = kBoss, r.boss = BL_23, r.states[kBoss] = BlindState::Current;
    assert(play(r, "AS", "KH").total == 0);

    // J_082: a failed roll isn't repeated, and only faces roll.
    char seed[9];
    for (int i = 1, hits = 0, misses = 0; !hits || !misses; i++) {
        snprintf(seed, sizeof seed, "S%d", i), seeds.set(seed);
        const bool a = seeds.chance(RK_2133, 2, 1), b = seeds.chance(RK_2133, 2, 1);
        const double once = (seeds.set(seed), seeds.roll(RK_2133), seeds.keys[0].v);
        seeds.set(seed);
        check({J_082, J_019}, "AS", "KH 9H JD:d", 1, 16, 4 + (a ? 1 + b : 0));
        if (!a) assert(seeds.keys[0].v == once);
        (a ? hits : misses)++;
    }
    seeds.set("TEST"), check({J_082}, "AS", "9H", 1, 16);
    assert(!seeds.count);

    r = with({J_072}), play(r, "AS", "2H KH:steel");
    const Beat& steel = r.last.beats[1];
    assert(steel.held && !steel.joker && steel.index == 1 && r.last.beats[2].joker && r.last.beats[2].held && r.last.beats[2].alsoCard == 1);  // J_072's: over the King, which shakes
}

// Phase 10 of the guide: each Joker's own turn, and its edition.
static void jokerTurns() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4}, rest[5] = {10, 11, 12, 13, 14};
    auto with = [](std::initializer_list<JokerId> list, BlindId boss = BL_00) {
        Run r;
        if (boss != BL_00) r.blind = kBoss, r.boss = boss;
        for (JokerId id : list) assert(r.gain(id, seeds));
        r.play(seeds);
        return r;
    };
    auto play = [&](Run& r, const char* played, const char* held = "") {
        int n = parse(played, r.cards);
        for (int i = 0; i < n; i++) r.cards[i].debuffed |= r.bossDebuffs(r.cards[i]);
        r.playCards(ids, n, seeds, rest, parse(held, r.cards + 10));
        return r.last;
    };
    auto is = [&](Run r, const char* played, double chips, double mult, int money = 4, const char* held = "") {
        play(r, played, held);
        const double off = r.last.mult - mult;
        if (r.last.chips != chips || off > 1e-9 || off < -1e-9 || r.money != money)
            printf("%s | %s: %g x %g, $%d\n", played, held, r.last.chips, r.last.mult, r.money), assert(false);
    };
    // The guide's table. Jokers that depend on money or the boss are set up first.
    is(with({J_006, J_008, J_007}), "KH KC KD 2S 2D", 74, 34);
    is(with({J_123, J_006}), "9C 9D", 28, 18), is(with({J_123, J_138}), "9C 9D", 28, 2);
    Run r = with({J_092, J_019, J_019});
    r.jokers.list[1].debuffed = true, is(r, "AS", 16, 2.25);
    is(with({J_113, J_128}), "AC", 16, 2);
    seeds.set("TEST"), r = with({J_027, J_027}), is(r, "2S", 7, 28);
    is(with({J_093}), "9D:goldseal", 28, 1, 7);
    r = with({J_093, J_129}, BL_20), r.money = 20, is(r, "9C", 14, 1, 8);
    is(with({J_068}), "9S:glass 9D", 28, 2.2), is(with({J_068}), "9S 9D KC:stone", 38, 2.2);
    is(with({J_068, J_032}), "9S:steel 9D", 28, 2.64);  // eaten, but counted before that
    is(with({J_068}, BL_03), "9C:stone 9D", 14, 1.1);
    // The full trace, and with the last two Jokers swapped.
    r = with({J_078, J_006, J_131});
    r.jokers.list[1].edition = Edition::Holographic, r.jokers.list[2].edition = Edition::Polychrome;
    is(r, "KS:glass:red KH 3D", 40, 198, 4, "QC:steel 4D");
    r = with({J_078, J_131, J_006});
    r.jokers.list[2].edition = Edition::Holographic, r.jokers.list[1].edition = Edition::Polychrome;
    is(r, "KS:glass:red KH 3D", 40, 162, 4, "QC:steel 4D");

    // Editions: the copier's own, never the target's, and nothing on a debuffed Joker.
    r = with({J_123, J_006}), r.jokers.list[0].edition = Edition::Foil, is(r, "9C 9D", 78, 18);
    r = with({J_052}), r.jokers.list[0].edition = Edition::Foil, is(r, "AS", 66, 1);
    r.jokers.list[0].debuffed = true, is(r, "AS", 16, 1);

    is(with({J_001}), "AS", 16, 5), is(with({J_038}), "AS", 16, 16), is(with({J_061}), "AS", 16, 3), is(with({J_136}), "AS", 266, 1);
    assert(with({J_136}).handSize() == 6 && with({J_136, J_123}, BL_16).handSize() == 5);
    is(with({J_016}), "AS", 16, 21), is(with({J_016}), "AS 2S 4D 6C", 16, 1);
    is(with({J_023}), "AS", 16, 1), r = with({J_023}), r.discards = 0, is(r, "AS", 16, 16);
    is(with({J_022}), "AS", 106, 1), is(with({J_108}), "AS", 16, 1), r = with({J_108}), r.hands = 1, is(r, "AS", 16, 3);
    r = with({J_062}), play(r, "AS"), assert(r.last.mult == 1), play(r, "AS"), assert(r.last.mult == 3);
    r = with({J_001}), play(r, "AS"), r.jokers = {}, r.gain(J_025, seeds), r.hands = 99;
    for (int i = 1; i <= 12; i++) assert(play(r, "AS").mult == (i % 6 ? 1 : 4));
    is(with({J_048}), "AS", 16, 3), is(with({J_048}), "AS", 16, 3, 4, "2S 3C 4H:wild"), is(with({J_048}), "AS", 16, 1, 4, "2S 3H");
    is(with({J_048}), "AS", 16, 1, 4, "2S:stone"), is(with({J_048}), "AS", 16, 3, 4, "2S:d"), is(with({J_048}), "AS", 16, 1, 4, "2H:wild:d");
    is(with({J_051, J_048}), "AH", 16, 1);  // the copy is held too
    for (int n : {15, 16}) {
        r = with({J_141});
        for (int i = 0; i < n; i++) r.cards[20 + i].enhancement = Enhancement::Bonus;
        is(r, "AS", 16, n == 16 ? 3 : 1);
    }
    is(with({J_129}), "AS", 16, 1), is(with({J_129}, BL_11), "AS", 14, 1, 12), is(with({J_129, J_123}, BL_23), "AS", 0, 0, 12);
    is(with({J_129}, BL_03), "AC", 5, 1, 12), is(with({J_129}, BL_25), "AS", 16, 1, 3);
    r = with({J_034, J_052, J_001}), r.jokers.list[1].debuffed = true, is(r, "AS", 16, 14);
    r = with({J_043}), play(r, "AS"), assert(play(r, "AS").mult == 3);
    r = with({J_053}), r.deckLeft = 44, is(r, "AS", 104, 1);
    r = with({J_093}), r.money = -3, is(r, "AS", 16, 1, -3);
    is(with({J_145}), "AS", 16, 1), is(with({J_145}), "AS:goldseal", 16, 3, 7), r = with({J_145}), r.money = -7, is(r, "AS", 16, 1, -7);
    r = with({J_081}), r.deckSize = 49, is(r, "AS", 16, 13), is(with({J_081}), "AS", 16, 1);
    is(with({J_089}), "AS 2C:stone", 16 + 50 + 25, 1);
    is(with({J_017}), "AS", 16, 5), is(with({J_017, J_052, J_052, J_052, J_052}), "AS", 16, 1), is(with({J_017, J_017, J_052}), "AS", 16, 16);
    r = with({J_114}), r.skips = 2, is(r, "AS", 16, 1.5);
    r = Run(), r.skip(seeds);
    assert(r.skips == 1);
    is(with({J_037, J_122, J_052}), "2H 4D 6S 8C TH", 35, 3), is(with({J_122}), "8H 8D 8S 8C", 92, 21), is(with({J_122}), "8H 8D 8S 8H", 92, 7);
    is(with({J_122}), "8H 8D 8S:wild 8C:wild", 92, 21), is(with({J_122}), "8H 8D 8S 8C:d", 84, 21), is(with({J_122}), "8H 8D 8S 8C:wild:d", 84, 7);
    is(with({J_128}), "8C 8D", 26, 4), is(with({J_128}), "8H 8D", 26, 2), is(with({J_128}), "8C:wild", 13, 1);
    is(with({J_128}), "8C:wild 8D", 26, 4), is(with({J_128}), "8C:d 8D", 18, 2);
    is(with({J_092, J_001}), "AS", 16, 5), is(with({J_092, J_092, J_036}), "AS", 16, 2.25), is(with({J_123, J_092, J_036}), "AS", 16, 2.25);
    r = with({J_126, J_126});
    assert(r.luck == 4);
    r.jokers.list[0].debuffed = true, r.jokersChanged();
    assert(r.luck == 2);
}

// Phase 11 of the guide: the deck that balances chips and mult, destroyed cards, and Jokers that wear out.
static void finishing() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4};
    auto with = [](std::initializer_list<JokerId> list, BlindId boss = BL_00) {
        Run r;
        if (boss != BL_00) r.blind = kBoss, r.boss = boss;
        for (JokerId id : list) assert(r.gain(id, seeds));
        r.play(seeds);
        return r;
    };
    auto play = [&](Run& r, const char* s) {
        int n = parse(s, r.cards);
        for (int i = 0; i < n; i++) r.cards[i].debuffed |= r.bossDebuffs(r.cards[i]);
        r.playCards(ids, n, seeds);
        return r.last;
    };
    auto stored = [](const Run& r, int i) { return r.jokers.list[i].stored; };

    // The guide's table.
    Run r = with({});
    r.plasma = true;
    assert(play(r, "9C 9D").total == 225 && r.last.chips == 15 && r.last.mult == 15);
    assert(play(r, "8C").total == 49 && r.last.beats[r.last.beatCount - 1].kind == Beat::Balanced);
    const char* glasses = "2S:glass 2S:glass 2S:glass 2S:glass 2S:glass";
    r = with({J_120}), seeds.set("7LB2WVPK");
    assert(play(r, glasses).total == 87040 && r.last.destroyed == 2);
    assert(r.deckSize == 51 && r.idsUsed == 52 && r.cards[1].gone && !r.cards[0].gone && stored(r, 0).xmult == 1.75);
    r = with({J_054});
    assert(play(r, "6S").total == 11 && r.last.destroyed == 1 && r.deckSize == 51);
    r = with({J_050, J_129}, BL_23);
    assert(play(r, "9C 9D").total == 0 && stored(r, 0).chips == 95 && r.money == 12);

    // Glass rolls once per undebuffed scoring Glass Card, retriggered or not, and only then.
    auto rolls = [&](Run r, const char* s, int n) {
        seeds.set("TEST");
        for (int i = 0; i < n; i++) seeds.roll(RK_1722);
        const double want = n ? seeds.keys[0].v : 0;
        seeds.set("TEST"), play(r, s);
        assert(seeds.count == (n > 0) && (!n || seeds.keys[0].v == want));
    };
    rolls(with({J_102}), "9S:glass:red 9D:glass", 2), rolls(with({}), "9S:glass KD:glass", 1);
    rolls(with({}), "9S:glass:d", 0), rolls(with({J_068}), "9S:glass", 0), rolls(with({}, BL_23), "9S:glass", 0);
    r = with({J_126, J_126}), play(r, glasses);  // 4 in 4
    assert(r.last.destroyed == 31 && r.deckSize == 47);

    // J_054: alone, a 6, the first hand, and its own; a Stone Card has no rank.
    auto kept = [&](Run r, const char* s) { assert(!play(r, s).destroyed && r.deckSize == 52); };
    kept(with({J_054}), "6S 2D"), kept(with({J_054}), "7S"), kept(with({J_054}), "6S:stone"), kept(with({}), "6S");
    r = with({J_054}), play(r, "9S"), play(r, "6S");
    assert(!r.last.destroyed);
    r = with({J_123, J_054}), r.jokers.list[1].debuffed = true, kept(r, "6S");
    r = with({J_054, J_054}), play(r, "6S");
    assert(r.deckSize == 51);
    r = with({J_051, J_054}), play(r, "6S");  // the copy stays
    assert(r.deckSize == 52 && r.idsUsed == 53 && r.cards[0].gone && !r.cards[52].gone);

    // J_146 and J_120: owners only, for the next hand. A Glass 6 counts for both, however it went.
    r = with({J_037, J_123, J_146, J_120, J_054}), play(r, "6S:glass:d");
    assert(stored(r, 1).xmult == 1 && stored(r, 2).xmult == 1 && stored(r, 3).xmult == 1.75);  // debuffed: no face
    r = with({J_037, J_146, J_120, J_054}), play(r, "6S:glass");
    assert(r.last.mult == 2 && stored(r, 1).xmult == 2 && stored(r, 2).xmult == 1.75);
    assert(play(r, "AS").mult == 3.5);
    r = with({J_120, J_126, J_126}), r.jokers.list[0].debuffed = true, play(r, "9S:glass");
    assert(r.last.destroyed == 1 && stored(r, 0).xmult == 1);

    // A destroyed card is out of the deck: not counted, targeted or dealt, and the next id is a new one.
    r = with({J_081, J_126, J_126}), play(r, "9S:glass");
    assert(play(r, "AS").mult == 5);
    r = with({J_032});
    r.cards[40].enhancement = Enhancement::Steel, r.cards[40].gone = true;
    assert(play(r, "AS").mult == 1);
    for (Card& c : r.cards) c.gone = true;
    r.cards[30].gone = false, r.pickTargets(seeds);
    assert(r.idolRank == r.cards[30].rank && r.idolSuit == r.cards[30].suit);

    // J_050 pays 100 first, melts at 20 hands; J_102 lasts 10. Those after them keep their turn.
    r = with({J_050, J_001}), r.hands = 99;
    for (int i = 0; i < 20; i++) assert(play(r, "AS").chips == 116 - 5 * i && r.last.mult == 5);
    assert(r.jokers.count == 1 && r.jokers.list[0].id == J_001 && play(r, "AS").chips == 16);
    r = with({J_102, J_102, J_050}), r.hands = 99, r.jokers.list[1].debuffed = true;
    for (int i = 0; i < 10; i++) assert(play(r, "AS").chips == 5 + 22 + 100 - 5 * i);
    assert(r.jokers.count == 2 && r.jokers.list[0].uses == 10 && stored(r, 1).chips == 50);
    assert(r.last.jokers.count == 3 && r.last.totalAt == r.last.beatCount - 2);  // the screen still has all three
    assert(r.last.beats[r.last.totalAt].index == 0 && r.last.beats[r.last.totalAt + 1].index == 2);

    // CH_10's rule: what scored stays debuffed, after the Boss too.
    r = with({}, BL_03), r.debuffPlayed = true, play(r, "9S KD"), r.defeat(seeds);
    assert(!r.cards[0].debuffed && r.cards[1].debuffed && r.bossDebuffs(r.cards[1]));
    r.setEnhancement(r.cards[1], Enhancement::Gold);
    assert(!r.cards[1].debuffed);
}

// Phase 12 of the guide: what changes between hands. The guide has no table for it; these follow the game's code.
static void betweenHands() {
    const uint8_t ids[5] = {0, 1, 2, 3, 4};
    auto with = [](std::initializer_list<JokerId> list, BlindId boss = BL_00, bool start = true) {
        Run r;
        if (boss != BL_00) r.blind = kBoss, r.boss = boss;
        for (JokerId id : list) assert(r.gain(id, seeds));
        if (start) r.play(seeds);
        return r;
    };
    auto discard = [&](Run& r, const char* s) { r.useDiscard(seeds, ids, parse(s, r.cards)); };
    auto win = [&](Run& r, const char* held = "") { return r.defeat(seeds, ids, parse(held, r.cards)); };
    auto stored = [](const Run& r, int i) { return r.jokers.list[i].stored; };
    auto near = [](double a, double b) { return a - b < 1e-9 && b - a < 1e-9; };
    auto note = [](const Run& r, int i, const char* who, const char* what) {
        return i < r.noteCount && !strcmp(r.notes[i].who, who) && !strcmp(r.notes[i].what, what);
    };

    // Discards.
    Run r = with({J_144, J_123, J_144});
    r.jokers.list[2].debuffed = true;  // so its copy does nothing either
    discard(r, "9S 9D KC");
    assert(r.handTypes.state[kPair].level == 2 && note(r, 0, jokerName(J_144), k_upgrade_ex) && r.noteCount == 1 && !r.handTypes.state[kPair].played);
    discard(r, "9S 9D");
    assert(r.handTypes.state[kPair].level == 2 && !r.noteCount);  // only the first
    r = with({J_123, J_144}), discard(r, "9S");
    assert(r.handTypes.state[kHighCard].level == 3);
    r = with({J_144, J_058, J_148}, BL_14), r.jokers.list[1].stored.mult = 3;
    uint8_t held[4] = {10, 11, 12, 13};
    assert(r.hook(held, 4, seeds) == 2 && stored(r, 1).mult == 2 && r.jokers.list[2].uses == 21);
    assert(!r.discardsUsed && r.discards == 3);
    for (const HandState& h : r.handTypes.state) assert(h.level == 1);
    discard(r, "9S");  // BL_14 didn't use up the first one
    assert(r.handTypes.state[kHighCard].level == 2);

    r = with({J_103}), r.castleSuit = kHearts, discard(r, "2H 3H:d 4S 5S:wild KH:stone");
    assert(stored(r, 0).chips == 6 && r.noteCount == 2 && note(r, 1, jokerName(J_103), k_upgrade_ex) && r.notes[1].joker == 0);  // one a card
    r = with({J_130, J_123}), discard(r, "JS JH:d JC QH JD:stone");
    assert(stored(r, 0).xmult == 2 && stored(r, 1).xmult == 1);
    assert(r.noteCount == 2 && note(r, 0, jokerName(J_130), v_a_xmult) && r.notes[0].money == 150 && r.notes[1].money == 200);
    win(r);
    assert(stored(r, 0).xmult == 1 && note(r, 0, jokerName(J_130), k_reset));
    win(r);
    assert(!r.noteCount);
    r = with({J_148});
    for (int i = 0; i < 4; i++) discard(r, "2S 3S:d 4S 5S 7S");
    assert(r.jokers.list[0].uses == 3 && stored(r, 0).xmult == 1);
    discard(r, "2S 3S 4S 5S 7S");
    assert(r.jokers.list[0].uses == 21 && stored(r, 0).xmult == 2);
    r = with({J_100, J_001}), discard(r, "2S 3S 4S");
    assert(near(stored(r, 0).xmult, 1.97));
    for (int i = 0; i < 19; i++) discard(r, "2S 3S 4S 5S 7S");
    assert(r.jokers.count == 2 && near(stored(r, 0).xmult, 1.02));
    discard(r, "2S 3S 4S 5S 7S");
    assert(r.jokers.count == 1 && r.jokers.list[0].id == J_001 && r.noteCount == 2 && note(r, 1, jokerName(J_100), k_eaten_ex));  // 1.01, then eaten
    r = with({J_100}, BL_14), r.jokers.list[0].stored.xmult = 1.02;  // found by tools/compare.py
    uint8_t rest[2] = {10, 11};
    r.hook(rest, 2, seeds), parse("AS", r.cards), r.playCards(ids, 1, seeds);
    assert(near(r.last.mult, 1.01) && !r.jokers.count);
    r = with({J_103, J_148, J_100}), r.castleSuit = kSpades;
    for (int i = 0; i < 3; i++) r.jokers.list[i].debuffed = true;
    discard(r, "2S 3S");
    assert(!stored(r, 0).chips && r.jokers.list[1].uses == 23 && stored(r, 2).xmult == 2);

    // A blind starts. Selling: half the cost, edition included.
    r = with({J_021, J_123, J_001});
    assert(r.jokers.count == 2 && r.jokers.list[1].id == J_001 && stored(r, 0).mult == 10);
    assert(note(r, 1, jokerName(J_123), "Destroyed!"));
    r = with({J_001, J_021});
    assert(r.jokers.count == 2 && !stored(r, 1).mult);
    r = with({J_021, J_021, J_001});  // the second is gone before its turn
    assert(r.jokers.count == 2 && stored(r, 0).mult == 6 && r.jokers.list[1].id == J_001);
    r = with({J_021, J_001}, BL_05);
    assert(r.jokers.count == 1 && stored(r, 0).mult == 2);
    r = with({J_001}), r.jokers.list[0].edition = Edition::Polychrome;
    assert(r.sellValue(r.jokers.list[0]) == 3);
    bool lost[3] = {};
    for (int i = 0; i < 60; i++) {
        r = with({J_001, J_064, J_036, J_019});
        assert(r.jokers.count == 3 && note(r, 0, jokerName(J_064), v_a_xmult) && r.notes[0].num && r.notes[0].money == 150);
        for (int k = 0; k < 3; k++) if (r.jokers.list[k].id == J_064) assert(stored(r, k).xmult == 1.5);
        lost[!r.jokers.own(J_001) ? 0 : !r.jokers.own(J_036) ? 1 : 2] = true;
        assert(r.jokers.own(J_064));
    }
    assert(lost[0] && lost[1] && lost[2]);
    seeds.set("TEST"), r = with({J_064});
    assert(stored(r, 0).xmult == 1.5 && !seeds.count);  // nobody to destroy: no roll
    r = with({J_064, J_001}, BL_26);
    assert(r.jokers.count == 2 && stored(r, 0).xmult == 1);

    // The round ends.
    r = with({J_097});
    for (int i = 4; i > 0; i--) win(r), assert(stored(r, 0).mult == 4 * i);
    win(r);
    assert(!r.jokers.count && note(r, 0, jokerName(J_097), k_eaten_ex));
    auto left = [&](JokerId id, int lucky, int rounds) {
        int n = 0;
        for (int i = 0; i < rounds; i++) {
            r = with({id});
            for (int k = 0; k < lucky; k++) r.gain(J_126, seeds);
            win(r), n += r.jokers.own(id);
        }
        return n;
    };
    const int bananas = left(J_038, 0, 600);
    assert(bananas > 450 && bananas < 550 && left(J_038, 3, 50) == 0 && left(J_061, 0, 100) > 95);
    r = with({J_105}), r.jokers.list[0].stored.xmult = 2, win(r);
    assert(stored(r, 0).xmult == 2);
    r = with({J_105}, BL_26), r.jokers.list[0].stored.xmult = 2, win(r);
    assert(stored(r, 0).xmult == 1);

    // Gold Cards: $3 each time, only held and not debuffed. A Boss still debuffs them here.
    auto gold = [&](Run r, const char* s) { win(r, s); return r.money - 4; };
    assert(gold(with({}), "9S:gold KD:gold 2C") == 6 && gold(with({}), "9S:gold:red") == 6 && gold(with({}), "9S:gold:d") == 0);
    assert(gold(with({J_019, J_123, J_019}), "9S:gold:red") == 15);
    r = with({J_019}), r.money = 3, win(r, "9S:gold"), r.hands = 0, r.cashOut(seeds);
    assert(r.money == 9 + 3 + 1);  // interest sees it

    // J_070: J_051's copy counts at once, and twice with a J_123 on J_051.
    r = with({J_123, J_051, J_070}), parse("AS", r.cards), r.playCards(ids, 1, seeds);
    assert(r.last.mult == 1.5 && stored(r, 2).xmult == 1.5);
    // J_110: what the others sell for, a copy counting from its owner's place.
    r = with({J_123, J_110, J_001}), parse("AS", r.cards), r.playCards(ids, 1, seeds);
    assert(r.last.mult == 1 + 6 + 6 + 4);

    // J_103's suit follows the deck, on its own stream.
    seeds.set("TEST"), r = with({}, BL_00, false);
    for (Card& c : r.cards) c.enhancement = Enhancement::Stone;
    r.cards[20].enhancement = Enhancement::None, r.pickTargets(seeds);
    assert(r.castleSuit == kClubs && !strcmp(seeds.keys[2].name, "cas1"));
}

// The last 23 Jokers (docs/jokers-waiting.md), one block per shared piece.
static void lastJokers() {
    seeds.set("TEST");
    auto with = [](std::initializer_list<JokerId> list, BlindId boss = BL_00) {
        Run r;
        if (boss != BL_00) r.blind = kBoss, r.boss = boss;
        for (JokerId id : list) assert(r.gain(id, seeds));
        r.play(seeds);
        return r;
    };
    for (int id = 0; id < kJokerIds; id++) assert(!waiting(JokerId(id)));

    // 2.2: hand size at once, discards now and each round, hands from the next round.
    Run r = with({J_087, J_111, J_125, J_080, J_088});
    assert(r.handSize() == 8 + 1 + 2 - 1 + 5 && r.discards == 3 + 1 + 3 && r.hands == 3);
    r.drop(4);
    assert(r.discards == 6);
    r.jokers.list[2].debuffed = true, r.jokersChanged();
    assert(r.discards == 3 && r.handSize() == 16);
    r.jokers.list[2].debuffed = false, r.jokersChanged();
    assert(r.discards == 6);
    r = with({J_080});
    for (int size = 4; size >= 1; size--) r.endRound(nullptr, 0, seeds), assert(r.jokers.list[0].stored.chips == size);
    r.endRound(nullptr, 0, seeds);
    assert(r.jokers.count == 0 && r.handSize() == 8);

    // 2.3: cash out rows and interest.
    r = with({J_090, J_074, J_035, J_073, J_139});
    r.planetsUsed = 0b101;
    assert(r.jokerPay(0) == 4 && r.jokerPay(1) == 1 && r.jokerPay(2) == 6 && r.jokerPay(3) == 4 && r.jokerPay(4) == 2);
    r.discardsUsed = 1;
    assert(r.jokerPay(2) == 0);
    r.jokers.list[0].debuffed = true;
    assert(r.jokerPay(0) == 0);
    r = with({J_074}, BL_14), r.endRound(nullptr, 0, seeds);
    assert(r.jokerPay(0) == 3);
    r = with({J_084, J_084}), r.money = 25;
    assert(r.interest() == 15);

    // 2.5: blind start.
    r = with({J_047});
    assert(r.discards == 0 && r.hands == 7);
    {  // F2: the blind start's note survives the first deal
        const int notes = r.noteCount;
        uint8_t none[kMaxJokers];
        assert(notes > 0 && r.firstDrawn(none, seeds) == 0 && r.noteCount == notes);
    }
    r = with({J_123, J_047});
    assert(r.hands == 10);
    r = with({J_067});
    assert(r.jokers.count == 3 && r.jokers.list[1].id != J_067);
    r = with({J_067, J_001, J_001, J_001});
    assert(r.jokers.count == 5);
    r = with({J_024});
    assert(r.deckSize == 53 && r.cards[r.idsUsed - 1].isStone() && r.jokers.list[0].stored.xmult == 1);
    r = with({J_070, J_024});
    assert(r.jokers.list[0].stored.xmult == 1.25);

    // 2.6 + 2.7: discards pay, J_095 destroys.
    const uint8_t ids[3] = {0, 1, 2};
    r = with({J_057});
    int had = r.money;
    parse("KS QS JS", r.cards), r.discarded(ids, 3, seeds);
    assert(r.money == had + 5);
    r = with({J_083, J_123, J_083}), r.mailRank = kAce, had = r.money;
    parse("AS AH 2C", r.cards), r.discarded(ids, 3, seeds);
    assert(r.money == had + 3 * 10 && r.noteCount == 6 && r.notes[3].joker == 0 && r.notes[4].joker == 1 && r.notes[5].money == 5);  // card by card
    r = with({J_095, J_146}), had = r.money;
    parse("KS", r.cards), r.discarded(ids, 1, seeds);
    assert(r.money == had + 3 && r.cards[0].gone && r.deckSize == 51 && r.jokers.list[1].stored.xmult == 2);
    r.discardsUsed = 1, parse("QS", r.cards + 1), r.discarded(ids + 1, 1, seeds);
    assert(!r.cards[1].gone);

    // 2.4: a Joker's own sale.
    r = with({J_094});
    assert(r.sellJoker(0) && r.tagCount == 1 && r.tags[0].id == TG_18);
    r = with({J_137, J_001});
    r.jokers.list[1].edition = Edition::Negative;
    r.endRound(nullptr, 0, seeds), r.endRound(nullptr, 0, seeds);
    assert(r.jokers.list[0].uses == 2 && r.sellJoker(0, &seeds));
    assert(r.jokers.count == 2 && r.jokers.list[1].id == J_001 && r.jokers.list[1].edition == Edition::None);
    assert(r.noteCount == 1 && !strcmp(r.notes[0].who, jokerName(J_137)) && !strcmp(r.notes[0].what, k_duplicated_ex));  // the one sold says it; the sale itself has no note
    r = with({J_137, J_001});
    assert(r.sellJoker(0, &seeds) && r.jokers.count == 1 && !r.noteCount);  // not ready yet
    r = with({J_137}), r.endRound(nullptr, 0, seeds), r.endRound(nullptr, 0, seeds);
    assert(r.sellJoker(0, &seeds) && r.noteCount == 1 && !strcmp(r.notes[0].what, k_no_other_jokers));

    // 2.1: disabling the boss.
    r = with({J_077}, BL_26);
    const double wall = r.target();
    assert(r.sellJoker(0) && r.bossDisabled && r.target() == wall / 2);
    r = with({}, BL_27);
    assert(r.discards == 0 && r.gain(J_149, seeds) && r.bossDisabled && r.discards == 3);
    r = with({J_149}, BL_19);
    assert(r.hands == 4 && !r.facing(BL_19));
    r = with({J_149, J_047}, BL_27);
    assert(r.discards == 0 && r.hands == 7);
    r = with({J_047, J_149}, BL_27);
    assert(r.discards == 3);
    r = with({J_149});
    assert(!r.bossDisabled);
    r.next();

    // 2.8: J_107.
    r = with({J_107, J_107}), r.score = r.target() / 4 - 1;
    assert(!r.saved());
    r.score = r.target() / 4, had = r.money;
    assert(r.saved() && r.savedRound);
    r.defeat(seeds);
    const int expect = had + r.hands + r.interest();  // no blind reward
    r.cashOut(seeds);
    assert(r.jokers.count == 1 && r.money == expect);

    // 2.9: J_112.
    r = with({J_112});
    uint8_t made[kMaxJokers];
    assert(r.firstDrawn(made, seeds) == 1 && r.cards[made[0]].seal != Seal::None && r.deckSize == 53);
    assert(r.firstDrawn(made, seeds) == 0);
}

int main() {
    lastJokers();
    betweenHands();
    finishing();
    jokerTurns();
    heldCards();
    scoringCards();
    beforeJokers();
    bosses();
    jokers();
    rolls();
    scoring();
    detection();
    seeds.set(RK_0888);
    cards();
    levels();
    structure();
    targets();
    bossPicks();
    effects();
    {   // card ids: a destroyed card's id comes back once spare (gather, between rounds), never while a living card has it
        Run r;
        for (int i = 0; i < 10; i++) r.cards[i].gone = true, r.deckSize--;
        Card c = freshCard(0);
        c.rank = kAce;
        assert(r.addCard(c) == kDeckSize);  // not spare yet (the screen may still show it): a new id
        r.gather();
        for (int i = 0; i < 10; i++) assert(r.cards[i].spare);
        assert(r.addCard(c) == 0 && !r.cards[0].gone && !r.cards[0].spare && r.cards[0].rank == kAce);
        auto pileOk = [&] {  // the draw pile holds each living card once, and nothing else
            bool seen[kMaxCards] = {};
            for (int k = 0; k < r.deckLeft; k++) assert(!r.cards[r.pile[k]].gone && !seen[r.pile[k]]), seen[r.pile[k]] = true;
            assert(r.deckLeft == r.deckSize);
        };
        r.gather(), pileOk();
        while (r.addCard(c) >= 0) {}  // the limit is cards at once
        assert(r.idsUsed == kMaxCards && r.deckSize == kMaxCards && !r.cardRoom());
        for (int round = 0; round < 50; round++) {  // far more cards over the run than ids
            for (int i = round % 7; i < kMaxCards; i += 7) if (!r.cards[i].gone) r.cards[i].gone = true, r.deckSize--;
            assert(r.addCard(c) == -1);  // destroyed this round: not given again yet
            r.gather();
            while (r.cardRoom()) assert(r.addCard(c) >= 0);
            assert(r.deckSize == kMaxCards && r.idsUsed == kMaxCards);
            r.gather(), pileOk();
        }
    }
    puts("run ok");
}
