// docs/options-menu.md step 8 and settings-menu.md 5.6: a v1 or v2 profile loads with its progress kept; the usage counts ignore a seeded run, the high scores don't.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "../profile.h"

int main() {
    // A version 1 profile, as the old build wrote it: the fields up to allUnlocked, its sum over them.
    prof::Book old;
    old.fresh();
    old.p.stats[prof::kWins] = 7, old.p.deckWins[0] = 3, old.p.allUnlocked = true;
    old.p.version = 1;
    uint8_t v1[sizeof(prof::Profile)];
    memset(v1, 0xee, sizeof(v1));  // what follows a v1 file on the card is junk to the new layout
    memcpy(v1, &old.p, prof::kV1Size);
    const uint32_t sum = save::sum(v1 + 12, prof::kV1Size - 12);
    memcpy(v1 + 8, &sum, 4);
    prof::Book b;
    assert(b.read(v1));
    assert(b.p.version == prof::kVersion && b.dirty);  // written back as v2
    assert(b.p.stats[prof::kWins] == 7 && b.p.deckWins[0] == 3 && b.p.allUnlocked && b.discovered(prof::kDeck, 0));
    assert(b.p.bestHand == 0 && b.p.winStreak == 0 && b.p.jokerUsage[0] == 0 && b.p.handUsage[run::kHighCard] == 0);
    assert(!b.p.highContrast);
    v1[20] ^= 1;
    assert(!prof::Book{}.read(v1));  // a broken sum still fails

    // A version 2 profile (options-menu): its stats kept, speed 1 and contrast off (settings-menu 2.4)
    {
        prof::Book two;
        two.fresh();
        two.p.version = 2, two.p.bestHand = 1234, two.p.handUsage[run::kFlush] = 9, two.p.gameSpeed = 0xee, two.p.highContrast = true;
        uint8_t v2b[sizeof(prof::Profile)];
        memset(v2b, 0xee, sizeof(v2b));
        memcpy(v2b, &two.p, prof::kV2Size);
        const uint32_t s2 = save::sum(v2b + 12, prof::kV2Size - 12);
        memcpy(v2b + 8, &s2, 4);
        prof::Book t;
        assert(t.read(v2b) && t.dirty && t.p.version == prof::kVersion);
        assert(t.p.bestHand == 1234 && t.p.handUsage[run::kFlush] == 9 && !t.p.highContrast && t.p.gameSpeed == 1);
        prof::Book f;
        f.fresh();
        assert(f.p.gameSpeed == 1);  // Game Speed 1, not 0.5
    }
    // A version 7 profile loads with its achievements kept
    {
        prof::Book seven;
        seven.fresh();
        seven.p.version = 7, seven.p.achievements = 0x1234, seven.p.unusedV8 = 5;
        uint8_t v7b[sizeof(prof::Profile)];
        memset(v7b, 0xee, sizeof(v7b));
        memcpy(v7b, &seven.p, prof::kV7Size);
        const uint32_t s7 = save::sum(v7b + 12, prof::kV7Size - 12);
        memcpy(v7b + 8, &s7, 4);
        prof::Book t;
        assert(t.read(v7b) && t.dirty && t.p.version == prof::kVersion && t.p.achievements == 0x1234 && t.p.unusedV8 == 0);
    }
    // A version 8 profile from the language build, language 0 or not: everything kept, the byte cleared, not rewritten
    for (uint8_t lang : {uint8_t(0), uint8_t(10)}) {
        prof::Book eight;
        eight.fresh();
        eight.p.achievements = 0xbeef, eight.p.gameSpeed = 3, eight.p.highContrast = true, eight.p.skin[2] = 4, eight.p.unusedV8 = lang;
        uint8_t v8b[sizeof(prof::Profile)];
        memcpy(v8b, &eight.p, sizeof(v8b));
        const uint32_t s8 = save::sum(v8b + 12, int(sizeof(v8b)) - 12);
        memcpy(v8b + 8, &s8, 4);
        prof::Book t;
        assert(t.read(v8b) && !t.dirty && t.p.version == 8 && t.p.achievements == 0xbeef && t.p.gameSpeed == 3 && t.p.highContrast && t.p.skin[2] == 4 && t.p.unusedV8 == 0);
    }
    // docs/challenges.md 9.2: a v3 profile loads with both challenge fields 0, the rest kept
    {
        prof::Book three;
        three.fresh();
        three.p.version = 3, three.p.gameSpeed = 2, three.p.highContrast = true, three.p.challengesUnlocked = 0xee, three.p.challengesDone = 0xeeeeeeee;
        uint8_t v3b[sizeof(prof::Profile)];
        memset(v3b, 0xee, sizeof(v3b));
        memcpy(v3b, &three.p, prof::kV3Size);
        const uint32_t s3 = save::sum(v3b + 12, prof::kV3Size - 12);
        memcpy(v3b + 8, &s3, 4);
        prof::Book t;
        assert(t.read(v3b) && t.dirty && t.p.version == prof::kVersion && t.p.gameSpeed == 2 && t.p.highContrast);
        assert(!t.p.challengesUnlocked && !t.p.challengesDone);
        // docs/challenges-menu.md 7: one that had already won with 5 decks loads with 5 challenges open
        for (int d = 0; d < 5; d++) three.p.deckWins[d] = 1;
        memcpy(v3b, &three.p, prof::kV3Size);
        const uint32_t s4 = save::sum(v3b + 12, prof::kV3Size - 12);
        memcpy(v3b + 8, &s4, 4);
        prof::Book o;
        assert(o.read(v3b) && o.p.challengesUnlocked == 5 && !o.p.challengesDone && o.toastCount == 1);
        // the progress shown: a deck won at several stakes counts once
        prof::Book n;
        assert(n.decksWon() == 0);
        n.p.deckWins[2] = 7, assert(n.decksWon() == 1);
        for (int d = 0; d < 4; d++) n.p.deckWins[d] = 1;
        assert(n.decksWon() == 4), n.p.deckWins[14] = 0x80, assert(n.decksWon() == 5);
    }
    // 9.1: the unlock. 4 decks won: still locked; the 5th: 5 and a toast; 3 challenges won: 8; all 20: 20; Unlock All: 20 shown only.
    {
        prof::Book u;
        u.fresh();
        run::Run w{};
        w.ante = 9;
        for (int d = 0; d < 4; d++) w.deck = run::Deck(d), u.won(w), u.won(w);
        assert(!u.p.challengesUnlocked && u.challenges() == 0);
        u.toastCount = 0, w.deck = run::DK_05, u.won(w);
        assert(u.p.challengesUnlocked == 5 && u.toastCount >= 1 && u.toasts[u.toastCount - 1].kind == prof::kDeck && u.toasts[u.toastCount - 1].id == 15);
        for (int c = 0; c < 3; c++) w.challenge = run::Challenge(c), u.wonChallenge(w);
        assert(u.p.challengesUnlocked == 8 && __builtin_popcount(u.p.challengesDone) == 3);
        for (int c = 0; c < 20; c++) w.challenge = run::Challenge(c), u.wonChallenge(w);
        assert(u.p.challengesUnlocked == 20);
        prof::Book a;
        a.fresh(), a.p.allUnlocked = true;
        assert(a.challenges() == 20 && a.p.challengesUnlocked == 0);
    }
    {   // docs/sound.md 6: a v4 profile gets the default volumes, not silence; a v5 one keeps its own
        prof::Book w;
        w.fresh();
        assert(w.p.volume[0] == 50 && w.p.volume[1] == 100 && w.p.volume[2] == 100);
        w.p.version = 4, w.p.challengesDone = 9, w.p.gameSpeed = 2, w.p.volume[0] = w.p.volume[1] = w.p.volume[2] = 0;
        uint8_t old[sizeof(prof::Profile)];
        memcpy(old, &w.p, prof::kV4Size);
        const uint32_t s = save::sum(old + 12, prof::kV4Size - 12);
        memcpy(old + 8, &s, 4);
        prof::Book r;
        assert(r.read(old) && r.dirty && r.p.version == prof::kVersion && r.p.challengesDone == 9 && r.p.gameSpeed == 2);
        assert(r.p.volume[0] == 50 && r.p.volume[1] == 100 && r.p.volume[2] == 100);
        r.p.volume[0] = 0, r.p.volume[1] = 35, r.bytes(old);
        prof::Book again;
        assert(again.read(old) && again.p.volume[0] == 0 && again.p.volume[1] == 35 && again.p.volume[2] == 100);
    }
    {   // docs/customize-deck.md: a v5 profile gets the default faces whatever its padding held; v6 keeps its choices, bar one that doesn't exist
        prof::Book w;
        w.fresh();
        w.p.version = 5, w.p.volume[1] = 35, memset(w.p.skin, 0xee, 4);
        uint8_t old[sizeof(prof::Profile)];
        memset(old, 0xee, sizeof(old));
        memcpy(old, &w.p, prof::kV5Size);
        const uint32_t s = save::sum(old + 12, prof::kV5Size - 12);
        memcpy(old + 8, &s, 4);
        prof::Book r;
        assert(r.read(old) && r.dirty && r.p.version == prof::kVersion && r.p.volume[1] == 35);
        for (int i = 0; i < 4; i++) assert(r.p.skin[i] == 0), r.p.skin[i] = uint8_t(i + 4);  // 7 is one too many
        r.bytes(old);
        prof::Book again;
        assert(again.read(old) && !again.dirty && again.p.skin[0] == 4 && again.p.skin[2] == 6 && again.p.skin[3] == 0);
    }
    // the current version's round trip
    uint8_t v2[sizeof(prof::Profile)];
    b.p.bestHand = 300, b.p.itemUsage[prof::itemAt(prof::kPlanet) + 3] = 2, b.p.gameSpeed = 3, b.p.highContrast = true;
    b.bytes(v2);
    prof::Book c;
    assert(c.read(v2) && c.p.bestHand == 300 && c.p.itemUsage[25] == 2 && !c.dirty && c.p.gameSpeed == 3 && c.p.highContrast);

    // Seeded: high scores and streaks stay, usage counts still go up.
    run::Run r{};
    c.off = true;
    c.bestScore(1000), c.best(c.p.mostMoney, 99), c.used(prof::kTarot, 0), c.redeemed(5), c.playedHand(run::kPair);
    assert(c.p.bestHand == 300 && c.p.mostMoney == 0 && c.p.itemUsage[0] == 1 && c.p.voucherUsage[5] == 1 && c.p.handUsage[run::kPair] == 1);
    c.off = false;
    r.ante = 9, c.won(r), c.won(r);
    assert(c.p.currentStreak == 2 && c.p.winStreak == 2);
    r.ante = 3, c.abandoned(r);
    assert(c.p.currentStreak == 0 && c.p.winStreak == 2);
    // A Legendary Joker owned (from SP_17) is unlocked and discovered, as card.lua:234.
    prof::Book l;
    l.fresh();
    const int canio = prof::jokerAt(run::J_146);
    assert(l.locked(prof::kJoker, canio) && !l.discovered(prof::kJoker, canio));
    run::Run s{};
    s.jokers.list[0].id = run::J_146, s.jokers.count = 1;
    l.check(s);
    assert(!l.locked(prof::kJoker, canio) && l.discovered(prof::kJoker, canio));
    // docs/achievements.md: a v6 profile keeps its progress and starts with none earned, whatever its padding held.
    {
        prof::Book o;
        o.fresh(), o.p.stats[prof::kWins] = 4, o.p.skin[1] = 2, o.p.version = 6;
        uint8_t v6[sizeof(prof::Profile)];
        memset(v6, 0xee, sizeof(v6));
        memcpy(v6, &o.p, prof::kV6Size);
        const uint32_t s6 = save::sum(v6 + 12, prof::kV6Size - 12);
        memcpy(v6 + 8, &s6, 4);
        prof::Book n;
        assert(n.read(v6) && n.dirty && n.p.version == prof::kVersion && n.p.stats[prof::kWins] == 4 && n.p.skin[1] == 2 && n.p.achievements == 0);
        n.p.achievements = 1u << prof::ACH_14;
        uint8_t v7[sizeof(prof::Profile)];
        n.bytes(v7);
        prof::Book m;
        assert(m.read(v7) && m.earned(prof::ACH_14) && !m.earned(prof::ACH_01));
    }
    // check_for_unlock's conditions, and unlock_achievement's gates.
    {
        prof::Book a;
        a.fresh();
        run::Run q{};
        q.ante = 4, q.money = 400, q.deckSize = 20, a.check(q);
        assert(a.earned(prof::ACH_01) && !a.earned(prof::ACH_02) && a.earned(prof::ACH_09) && a.earned(prof::ACH_19) && !a.earned(prof::ACH_20));
        assert(a.toastCount >= 3 && a.toasts[a.toastCount - 1].kind == prof::kAchievementNote);
        const uint8_t toasts = a.toastCount;
        a.check(q), assert(a.toastCount == toasts);  // once
        q.ante = 8, q.deckSize = 80, q.handTypes.state[run::kPair].level = 10, a.p.stats[prof::kCardsPlayed] = 2500, a.check(q);
        assert(a.earned(prof::ACH_02) && a.earned(prof::ACH_20) && a.earned(prof::ACH_15) && a.earned(prof::ACH_07) && !a.earned(prof::ACH_08));
        // ACH_12: 5 Vouchers by ante 4, less the deck's own (the deck that starts with 3 Vouchers)
        run::Run v{};
        v.ante = 4, v.deck = run::DK_11, v.bought = 0x7f, a.check(v), assert(!a.earned(prof::ACH_12));
        v.bought = 0xff, a.check(v), assert(a.earned(prof::ACH_12));
        // a win: ACH_03, ACH_11 by round 12, no reroll, stakes by the best won
        run::Run w{};
        w.deck = run::DK_01, w.ante = 9, w.round = 12, w.stake = 4, w.timesRerolled = 1, a.won(w);
        assert(a.earned(prof::ACH_03) && a.earned(prof::ACH_11) && !a.earned(prof::ACH_21) && a.earned(prof::ACH_04) && a.earned(prof::ACH_05) && !a.earned(prof::ACH_06));
        // ACH_30: every deck at Gold before this win (G.PROGRESS is from the last set_profile_progress)
        for (uint8_t& d : a.p.deckWins) d = 0xff;
        a.p.deckWins[3] = 0x7f, w.deck = run::Deck(3), w.stake = 8, a.won(w), assert(a.earned(prof::ACH_06) && !a.earned(prof::ACH_30));
        a.won(w), assert(a.earned(prof::ACH_30));
        // SP_17: ACH_24. Discoveries: every Planet is ACH_25
        a.used(prof::kSpectral, run::SP_17), assert(a.earned(prof::ACH_24));
        for (int i = 0; i < 12; i++) a.discover(prof::kPlanet, i);
        assert(a.earned(prof::ACH_25) && !a.earned(prof::ACH_26));
        // Unlock All: nothing; seeded: nothing; a challenge only ACH_22 / ACH_23
        prof::Book u;
        u.fresh(), u.p.allUnlocked = true, u.check(q), assert(!u.p.achievements);
        u.p.allUnlocked = false, u.off = u.seeded = true, u.check(q), u.achieve(prof::ACH_22), assert(!u.p.achievements);
        u.seeded = false;  // off: a challenge run
        run::Run c{};
        c.challenge = 0, u.wonChallenge(c), assert(u.earned(prof::ACH_22) && !u.earned(prof::ACH_23));
        u.p.challengesDone = (1u << 19) - 1, c.challenge = 19, u.wonChallenge(c), assert(u.earned(prof::ACH_23));
        u.check(q), assert(!u.earned(prof::ACH_01));
    }
    // A hand: ACH_10 from the looks before the Jokers (J_068 may eat the Wilds), ACH_14, ACH_13, the chip scores.
    {
        prof::Book h;
        h.fresh();
        run::Run p{};
        const uint8_t ids[5] = {0, 1, 2, 3, 4};
        run::Enhancement looks[5];
        for (int i = 0; i < 5; i++) looks[i] = run::Enhancement::Wild;
        p.last.hand.type = run::kFlush, p.last.scoring = 0x1f, p.last.total = 9999;
        h.played(p, ids, 5), assert(!h.earned(prof::ACH_10));  // the cards themselves aren't Wild now
        p.last.blocked = true, h.played(p, ids, 5, looks), assert(!h.earned(prof::ACH_10));  // debuff_hand
        p.last.blocked = false, h.played(p, ids, 5, looks), assert(h.earned(prof::ACH_10) && !h.earned(prof::ACH_16));
        p.last.hand.type = run::kStraightFlush, p.last.hand.royal = true, p.last.total = 1000000, h.played(p, ids, 5, looks);
        assert(h.earned(prof::ACH_14) && h.earned(prof::ACH_16) && h.earned(prof::ACH_17) && !h.earned(prof::ACH_18));
        p.cards[1].enhancement = p.cards[3].enhancement = run::Enhancement::Glass, p.last.destroyed = 0x2;
        h.played(p, ids, 5), assert(!h.earned(prof::ACH_13));
        p.last.destroyed = 0xa, h.played(p, ids, 5), assert(h.earned(prof::ACH_13));
    }
    puts("profile ok");
}
