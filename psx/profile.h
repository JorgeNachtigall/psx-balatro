// The player's progress, kept apart from any run (docs/progression-and-collection.md): what's unlocked, discovered and
// seen, wins per deck and stake, career stats, and the unlocks still to announce. Its own one-block file on the card,
// so a broken run save never loses it. Run stays pure: MainScene calls the hooks after the matching m_run call.
#pragma once
#include "run.h"
#include "save.h"
#include "setup.h"

namespace prof {

// Collection kinds, each by collection order (Jokers by kJokerSales[].order - 1, the rest by their enums).
enum Kind : uint8_t { kJoker, kTarot, kPlanet, kSpectral, kVoucher, kBooster, kEdition, kDeck, kBlind, kTag, kKinds };
constexpr int kKindSize[kKinds] = {run::kJokerIds, run::kTarots, run::kHandTypes, run::kSpectrals, run::kVouchers, run::kPacks,
                                    run::kEditionCount, run::kDeckCount, kBlindIds, run::kTags};
constexpr int kindAt(int k) { return k ? kindAt(k - 1) + kKindSize[k - 1] : 0; }
constexpr int kItems = kindAt(kKinds);
// What can be locked: Jokers, Vouchers, Decks (the first two as Run::locked lays them out).
constexpr int lockAt(Kind k) { return k == kJoker ? 0 : k == kVoucher ? 150 : 182; }
constexpr int kLocks = 197;
enum Stat : uint8_t {
    kCardsPlayed, kCardsDiscarded, kHandsPlayed, kFaceCardsPlayed, kCardsSold, kJokersSold, kShopDollarsSpent, kShopRerolls,
    kVouchersBought, kTarotsBought, kPlanetsBought, kPlayingCardsBought, kTarotReadingUsed, kPlanetariumUsed, kRounds, kWins,
    kLosses, kDollarsEarned, kSingleHandStreak, kInterestStreak, kBlankRedeems, kStats
};
struct Note { uint8_t kind, id; };
// fetch_achievements (common_events.lua:1643), in its order: bit a of Profile::achievements (ACHIEVEMENTS_EARNED).
constexpr uint8_t kAchievementNote = 255;  // Note::kind of a toast for achievement Note::id (the game's achievement alert)

// Written as it lies in memory with a version. New fields go at the end, and read() takes the older, shorter layouts.
struct Profile {
    char magic[4];
    uint32_t version, sum;  // sum: FNV over what follows
    uint8_t locked[(kLocks + 7) / 8];
    uint8_t discovered[(kItems + 7) / 8], seen[(kItems + 7) / 8];
    uint8_t deckWins[15];   // bit s - 1: won at stake s
    uint8_t jokerWin[150];  // the highest stake won with it in the slots, 0 none
    uint32_t stats[kStats];
    Note pending[8];        // unlocks still to show as a full panel (9.B)
    uint8_t pendingCount;
    bool allUnlocked;       // the b_unlock_all option
    // version 2, docs/options-menu.md 1.4: G.PROFILES[...].high_scores and the *_usage tables
    double bestHand;                  // high_scores.hand
    uint32_t bestRound, bestAnte, mostMoney, winStreak, currentStreak;
    uint16_t jokerUsage[150];         // by collection order (jokerAt)
    uint16_t itemUsage[52];           // Tarot 0..21, Planet 22..33, Spectral 34..51 (Kind order)
    uint16_t voucherUsage[32];
    uint32_t handUsage[run::kHandTypes];
    // version 3, docs/settings-menu.md 2.4: G.SETTINGS.GAMESPEED / colourblind_option (settings.jkr there; one save area here)
    uint8_t gameSpeed;     // 0..3 = 0.5, 1, 2, 4: how fast a played hand scores (docs/settings-menu.md 4); 1 is the Lua default
    bool highContrast;
    // version 4, docs/challenges.md 2.1
    uint8_t challengesUnlocked;  // challenges_unlocked: 0 = Challenge mode locked, else 5..20
    uint32_t challengesDone;     // challenge_progress.completed: bit i = G.CHALLENGES[i + 1]
    // version 5, docs/sound.md 6
    uint8_t volume[3];           // SETTINGS.SOUND: master, music, game sounds, 0..100
    // version 6, docs/customize-deck.md
    uint8_t skin[4];             // SETTINGS.CUSTOM_DECK.Collabs by run::Suit: 0 default, else the skin + 1-th collab option for that suit
    // version 7, docs/achievements.md
    uint32_t achievements;       // SETTINGS.ACHIEVEMENTS_EARNED: bit Achievement
    // version 8: the language byte of a build that had languages (docs/multilang-wip.md). Unused: kept so v8 cards read, always 0.
    uint8_t unusedV8;
};
constexpr uint32_t kVersion = 8;
constexpr int kV7Size = (__builtin_offsetof(Profile, achievements) + 4 + alignof(Profile) - 1) & ~int(alignof(Profile) - 1);  // v7 ended at achievements
constexpr int kV6Size = (__builtin_offsetof(Profile, skin) + 4 + 7) & ~7;  // v6 ended at skin, 8-aligned
constexpr int kSkinChoices = 7;
constexpr int kV5Size = (__builtin_offsetof(Profile, skin) + 7) & ~7;  // v5 ended at volume, 8-aligned
constexpr uint8_t kVolumes[3] = TABLE_VOLUMES;  // the game's default settings
constexpr int kV4Size = (__builtin_offsetof(Profile, volume) + 7) & ~7;  // v4 ended at challengesDone, 8-aligned
constexpr int kV3Size = (__builtin_offsetof(Profile, challengesUnlocked) + 7) & ~7;  // v3 ended at highContrast, 8-aligned
// Version 1 ended at allUnlocked; its struct was 4-aligned (the double now makes the padding before bestHand 8).
constexpr int kV1Size = (__builtin_offsetof(Profile, allUnlocked) + 1 + 3) & ~3;
constexpr int kV2Size = (__builtin_offsetof(Profile, gameSpeed) + 7) & ~7;  // v2 ended at handUsage, its struct 8-aligned by the double
constexpr int itemAt(int kind) { return kind == kTarot ? 0 : kind == kPlanet ? 22 : 34; }  // Kind -> Profile::itemUsage
inline bool bit(const uint8_t* b, int i) { return b[i / 8] >> (i % 8) & 1; }
inline void setBit(uint8_t* b, int i, bool on) { b[i / 8] = uint8_t(on ? b[i / 8] | 1 << (i % 8) : b[i / 8] & ~(1 << (i % 8))); }
inline int jokerAt(int id) { return run::kJokerSales[id].order - 1; }  // JokerId -> collection order
inline int jokerId(int at) { for (int id = 0; id < run::kJokerIds; id++) if (jokerAt(id) == at) return id; return 0; }

struct Book {
    Profile p{};
    bool dirty = false, off = false;  // off: seeded and challenge runs neither unlock nor discover
    bool seeded = false;              // G.GAME.seeded: not even the challenge achievements
    int newCollection = 0, maxJokers = 0;  // this run. shortcut: maxJokers starts again from the slots on a resumed run
    Note toasts[8];
    uint8_t toastCount = 0;
    uint32_t toastAt = 0;  // when the first toast started; 0: not yet

    void fresh() {
        p = {};
        __builtin_memcpy(p.magic, "BJPF", 4), p.version = kVersion, __builtin_memcpy(p.volume, kVolumes, 3), p.gameSpeed = 1;  // zero would be 0.5
        for (int i = 0; i < 150; i++) setBit(p.locked, i, kJokerStartsLocked[i]);
        for (int i = 0; i < 32; i++) setBit(p.locked, 150 + i, kVoucherStartsLocked[i]);
        for (int i = 0; i < 15; i++) setBit(p.locked, 182 + i, !kDecks[i].unlocked);
        setBit(p.discovered, kindAt(kJoker) + 0, true), setBit(p.seen, kindAt(kJoker) + 0, true);  // Joker
        setBit(p.discovered, kindAt(kDeck) + 0, true), setBit(p.seen, kindAt(kDeck) + 0, true);    // the first deck
    }
    int bytes(uint8_t* out) {
        p.sum = save::sum(reinterpret_cast<const uint8_t*>(&p) + 12, sizeof(p) - 12);
        __builtin_memcpy(out, &p, sizeof(p));
        return sizeof(p);
    }
    bool read(const uint8_t* in) {
        Profile q{};
        __builtin_memcpy(&q, in, 12);
        const int size = q.version == kVersion ? int(sizeof(q)) : q.version == 7 ? kV7Size : q.version == 6 ? kV6Size : q.version == 5 ? kV5Size : q.version == 4 ? kV4Size : q.version == 3 ? kV3Size : q.version == 2 ? kV2Size : q.version == 1 ? kV1Size : 0;  // older: the new fields start at 0
        if (__builtin_memcmp(q.magic, "BJPF", 4) || !size || q.sum != save::sum(in + 12, size - 12)) return false;
        __builtin_memcpy(&q, in, size);
        if (q.version < 4) q.challengesUnlocked = 0, q.challengesDone = 0;  // v4's fields sit in v3's padding
        if (q.version < 5) __builtin_memcpy(q.volume, kVolumes, 3);  // zero would be silence
        for (uint8_t& k : q.skin) if (q.version < 6 || k >= kSkinChoices) k = 0;  // in v5's padding
        if (q.version < 3 || q.gameSpeed > 3) q.gameSpeed = 1;
        if (q.version < 7) q.achievements = 0;  // may sit in v6's padding
        q.unusedV8 = 0;  // a language build's choice: English only here
        if (q.version != kVersion) dirty = true;  // written back in the new layout
        const bool unlocks = q.version < 4;  // 5 decks may have been won before there were challenges
        q.version = kVersion, p = q;
        if (unlocks) challengeUnlock();
        return true;
    }

    bool locked(Kind k, int id) const { return !p.allUnlocked && bit(p.locked, lockAt(k) + id); }
    bool discovered(Kind k, int id) const { return bit(p.discovered, kindAt(k) + id); }
    bool unseen(Kind k, int id) const { return discovered(k, id) && !bit(p.seen, kindAt(k) + id); }
    void see(Kind k, int id) { if (unseen(k, id)) setBit(p.seen, kindAt(k) + id, true), dirty = true; }
    int count(Kind k) const { int n = 0; for (int i = 0; i < kKindSize[k]; i++) n += discovered(k, i); return n; }
    bool anyUnseen(Kind k) const { for (int i = 0; i < kKindSize[k]; i++) if (unseen(k, i)) return true; return false; }
    // The run's copy of the locks (Run::locked), taken when it begins.
    void lockRun(run::Run& r) const { for (int i = 0; i < 182; i++) setBit(r.locked, i, !p.allUnlocked && bit(p.locked, i)); }
    // The stakes the setup offers this deck: one past the highest won with it (UI_definitions.lua:5465).
    int stakes(int deck) const {
        if (p.allUnlocked) return 8;
        int top = 0;
        for (int s = 0; s < 8; s++) if (p.deckWins[deck] >> s & 1) top = s + 1;
        return top + 1 > 8 ? 8 : top + 1;
    }
    int bestStake() const { int top = 0; for (int d = 0; d < 15; d++) for (int s = 0; s < 8; s++) if (p.deckWins[d] >> s & 1 && s + 1 > top) top = s + 1; return top; }

    void unlock(Kind k, int id) {
        if (off || p.allUnlocked || !bit(p.locked, lockAt(k) + id)) return;
        setBit(p.locked, lockAt(k) + id, false), dirty = true;
        if (p.pendingCount < 8) p.pending[p.pendingCount++] = {k, uint8_t(id)};
        if (toastCount < 8) toasts[toastCount++] = {k, uint8_t(id)};
        if (k == kDeck) discover(kDeck, id);
    }
    void unlockJoker(int jokerId) { unlock(kJoker, jokerAt(jokerId)); }
    bool earned(int a) const { return p.achievements >> a & 1; }
    // unlock_achievement: none with Unlock All on, nor in a seeded run; a challenge run only its two (check_for_unlock).
    void achieve(Achievement a) {
        if (p.allUnlocked || seeded || (off && a != ACH_22 && a != ACH_23) || earned(a)) return;
        p.achievements |= 1u << a, dirty = true;
        if (toastCount < 8) toasts[toastCount++] = {kAchievementNote, a};
    }
    void discover(Kind k, int id) {
        if (off || discovered(k, id)) return;
        setBit(p.discovered, kindAt(k) + id, true), dirty = true, newCollection++;
        // discover_amount: the decks count every Joker, consumable, Edition, Voucher, Deck and Booster
        int all = 0;
        for (int kk = 0; kk < kBlind; kk++) all += count(Kind(kk));
        constexpr int kNeeds[4] = {run::DK_02_unlock_amount, run::DK_03_unlock_amount, run::DK_04_unlock_amount, run::DK_05_unlock_amount};
        for (int d = 0; d < 4; d++) if (all >= kNeeds[d]) unlock(kDeck, run::DK_02 + d);
        if (count(kTarot) == run::J_142_unlock_tarot_count) unlockJoker(run::J_142);
        if (count(kPlanet) == run::J_143_unlock_planet_count) unlockJoker(run::J_143);
        if (count(kBlind) >= run::VO_30_unlock_extra) unlock(kVoucher, run::VO_30);
        if (count(kVoucher) == kKindSize[kVoucher]) achieve(ACH_28);  // discover_amount
        if (count(kSpectral) == kKindSize[kSpectral]) achieve(ACH_27);
        if (count(kTarot) == kKindSize[kTarot]) achieve(ACH_26);
        if (count(kPlanet) == kKindSize[kPlanet]) achieve(ACH_25);
        if (all == kindAt(kBlind)) achieve(ACH_29);  // DISCOVER_TALLIES.total: what the decks count
    }
    void add(Stat s, int n = 1) { if (!off && n) p.stats[s] += uint32_t(n), dirty = true; }
    // check_and_set_high_score: not in a seeded run.
    void best(uint32_t& at, uint32_t v) { if (!off && v > at) at = v, dirty = true; }
    void bestScore(double v) { if (!off && v > p.bestHand) p.bestHand = v, dirty = true; }
    // The usage counts are kept even in a seeded run (set_*_usage doesn't look at G.GAME.seeded).
    void bump(uint16_t& n) { if (n < 0xffff) n++, dirty = true; }
    void used(Kind k, int id) { bump(p.itemUsage[itemAt(k) + id]); if (k == kSpectral && id == run::SP_17) achieve(ACH_24); }  // spawn_legendary
    void redeemed(int v) { bump(p.voucherUsage[v]); }
    void playedHand(int h) { p.handUsage[h]++, dirty = true; }
    // set_joker_usage, on a round won: each Joker held, so two copies count twice.
    void roundJokers(const run::Run& r) { for (int i = 0; i < r.jokers.count; i++) bump(p.jokerUsage[jokerAt(r.jokers.list[i].id)]); }
    // New Run while the run isn't won (start_setup_run): the streak ends. Seeded runs don't count.
    void abandoned(const run::Run& r) { if (!off && r.ante <= run::kWinAnte && p.currentStreak) p.currentStreak = 0, dirty = true; }

    // --- The hooks (section 4/5's triggers) ---
    // What's true of the run at any moment: called every few frames during a run.
    void check(const run::Run& r) {
        if (off) return;
        using namespace run;
        // furthest_round, furthest_ante, most_money: read off the run, which catches every change that matters within 20 frames
        best(p.bestRound, uint32_t(r.round)), best(p.bestAnte, uint32_t(r.ante)), best(p.mostMoney, r.money > 0 ? uint32_t(r.money) : 0);
        // what's in the slots and the tray is unlocked and discovered (the game discovers a card when its ability is set: a Legendary from a Spectral),
        // and editions with it (the base edition too)
        int poly = 0, editions = 0;
        for (int i = 0; i < r.jokers.count; i++) {
            const Joker& j = r.jokers.list[i];
            unlock(kJoker, jokerAt(j.id)), discover(kJoker, jokerAt(j.id)), discover(kEdition, int(j.edition));
            poly += j.edition == Edition::Polychrome, editions += j.edition != Edition::None && j.edition != Edition::Negative;
        }
        for (int i = 0; i < r.itemCount; i++) discover(Kind(int(r.items[i].set)), r.items[i].id);  // Set::Tarot.. line up with kTarot..
        int redeemed = 0;
        for (int v = 0; v < kVouchers; v++) if (r.redeemed(Voucher(v))) discover(kVoucher, v), redeemed++;
        for (int i = 0; i < r.tagCount; i++) discover(kTag, r.tags[i].id);
        if (r.jokers.count > maxJokers) maxJokers = r.jokers.count;
        if (poly >= J_145_unlock_extra_count) unlockJoker(J_145);
        if (editions >= VO_06_unlock_extra) unlock(kVoucher, VO_06);
        if (r.money >= J_139_unlock_extra) unlockJoker(J_139);
        if (r.ante >= J_121_unlock_ante) unlockJoker(J_121);
        if (r.ante >= J_122_unlock_ante) unlockJoker(J_122);
        if (r.ante >= VO_28_unlock_ante) unlock(kVoucher, VO_28);
        if (redeemed >= VO_04_unlock_extra) unlock(kVoucher, VO_04);
        if (r.handSize() <= VO_32_unlock_extra) unlock(kVoucher, VO_32);
        int wild = 0, glass = 0, enhanced = 0, suits[4] = {};
        bool doubleGold = false;
        for (int id = 0; id < r.idsUsed; id++) {
            const Card& c = r.cards[id];
            if (c.gone) continue;
            wild += c.enhancement == Enhancement::Wild, glass += c.enhancement == Enhancement::Glass, enhanced += c.enhancement != Enhancement::None;
            if (c.enhancement != Enhancement::Stone) suits[c.suit]++;
            doubleGold |= c.enhancement == Enhancement::Gold && c.seal == Seal::Gold;
        }
        if (wild >= J_113_unlock_extra_count) unlockJoker(J_113);
        if (glass >= J_120_unlock_extra_count) unlockJoker(J_120);
        if (enhanced >= J_141_unlock_extra_count) unlockJoker(J_141);
        if (doubleGold) unlockJoker(J_112);
        if (suits[kDiamonds] >= J_116_unlock_extra_count) unlockJoker(J_116);
        if (suits[kHearts] >= J_117_unlock_extra_count) unlockJoker(J_117);
        if (suits[kSpades] >= J_118_unlock_extra_count) unlockJoker(J_118);
        if (suits[kClubs] >= J_119_unlock_extra_count) unlockJoker(J_119);
        const uint32_t* s = p.stats;  // the career counts (inc_career_stat's checks)
        if (s[kLosses] >= J_107_unlock_extra) unlockJoker(J_107);
        if (s[kHandsPlayed] >= J_108_unlock_extra) unlockJoker(J_108);
        if (s[kFaceCardsPlayed] >= J_109_unlock_extra) unlockJoker(J_109);
        if (s[kJokersSold] >= J_110_unlock_extra) unlockJoker(J_110);
        if (s[kCardsSold] >= J_144_unlock_extra) unlockJoker(J_144);
        if (s[kSingleHandStreak] >= J_111_unlock_extra) unlockJoker(J_111);
        if (s[kShopDollarsSpent] >= VO_02_unlock_extra) unlock(kVoucher, VO_02);
        if (s[kShopRerolls] >= VO_08_unlock_extra) unlock(kVoucher, VO_08);
        if (s[kTarotReadingUsed] >= VO_10_unlock_extra) unlock(kVoucher, VO_10);
        if (s[kPlanetariumUsed] >= VO_12_unlock_extra) unlock(kVoucher, VO_12);
        if (s[kCardsPlayed] >= VO_14_unlock_extra) unlock(kVoucher, VO_14);
        if (s[kCardsDiscarded] >= VO_16_unlock_extra) unlock(kVoucher, VO_16);
        if (s[kTarotsBought] >= VO_18_unlock_extra) unlock(kVoucher, VO_18);
        if (s[kPlanetsBought] >= VO_20_unlock_extra) unlock(kVoucher, VO_20);
        if (s[kInterestStreak] >= VO_22_unlock_extra) unlock(kVoucher, VO_22);
        if (s[kBlankRedeems] >= VO_24_unlock_extra) unlock(kVoucher, VO_24);
        if (s[kPlayingCardsBought] >= VO_26_unlock_extra) unlock(kVoucher, VO_26);
        // check_for_unlock's achievements that hold of the run: ante_up, career_stat, money, upgrade_hand, modify_deck,
        // run_redeem (less starting_voucher_count: the deck's)
        if (r.ante >= 4) achieve(ACH_01);
        if (r.ante >= 8) achieve(ACH_02);
        if (s[kCardsPlayed] >= 2500) achieve(ACH_07);
        if (s[kCardsDiscarded] >= 2500) achieve(ACH_08);
        if (r.money >= 400) achieve(ACH_09);
        for (int t = 0; t < kHandTypes; t++) if (r.handTypes.state[t].level >= 10) achieve(ACH_15);
        if (r.deckSize <= 20) achieve(ACH_19);
        if (r.deckSize >= 80) achieve(ACH_20);
        const int start = r.deck == DK_11 ? 3 : r.deck == DK_06 || r.deck == DK_07;
        if (redeemed - start >= 5 && r.ante <= 4) achieve(ACH_12);
    }
    // A hand played (its cards), once it has scored.
    // looks: the cards' enhancements before the hand's Jokers changed them (the game's hand unlock check runs first).
    void played(const run::Run& r, const uint8_t* ids, int n, const run::Enhancement* looks = nullptr) {
        using namespace run;
        int faces = 0, gold = 0, sevens = 0;
        for (int i = 0; i < n; i++) {
            const Card& c = r.cards[ids[i]];
            faces += c.isFace(r.owned), gold += c.enhancement == Enhancement::Gold, sevens += c.rank == 7 && c.suit == kClubs;
        }
        add(kCardsPlayed, n), add(kHandsPlayed), add(kFaceCardsPlayed, faces);
        if (n == 5 && gold == 5) unlockJoker(J_106);
        if (sevens >= 4) unlockJoker(J_128);
        const double total = r.last.total;
        bestScore(run::Run::whole(total)), playedHand(r.last.hand.type);  // high_scores.hand, set_hand_usage
        if (total >= J_126_unlock_chips) unlockJoker(J_126);
        if (total >= J_127_unlock_chips) unlockJoker(J_127);
        if (total >= J_136_unlock_chips) unlockJoker(J_136);
        if (total >= 10000) achieve(ACH_16);  // chip_score
        if (total >= 1000000) achieve(ACH_17);
        if (total >= 100000000) achieve(ACH_18);
        if (!r.last.blocked) {  // the hand check: only past the boss's hand debuff
            if (r.last.hand.royal) achieve(ACH_14);
            bool wild = r.last.hand.type == kFlush && r.last.scoring;
            for (int i = 0; i < n; i++) if (r.last.scoring >> i & 1) wild &= (looks ? looks[i] : r.cards[ids[i]].enhancement) == Enhancement::Wild;
            if (wild) achieve(ACH_10);
        }
        int broken = 0;  // the shatter check: the Glass Cards destroyed
        for (int i = 0; i < n; i++) broken += (r.last.destroyed >> i & 1) && r.cards[ids[i]].enhancement == Enhancement::Glass;
        if (broken >= 2) achieve(ACH_13);
        bool heart = false;  // play_all_hearts: none left to draw or in hand. shortcut: the hand isn't passed, the pile is
        for (int i = 0; i < r.deckLeft; i++) heart |= r.cards[r.pile[i]].suit == kHearts && !r.cards[r.pile[i]].isStone();
        int hearts = 0;
        for (int i = 0; i < n; i++) hearts += r.cards[ids[i]].suit == kHearts;
        if (hearts && !heart) unlockJoker(J_140);
    }
    void discarded(const run::Run& r, const uint8_t* ids, int n) {
        using namespace run;
        int jacks = 0, royal = 0, suit = -1;
        bool same = n == 5;
        for (int i = 0; i < n; i++) {
            const Card& c = r.cards[ids[i]];
            jacks += c.rank == kJack, royal |= c.rank >= 10 ? 1 << (c.rank - 10) : 0;
            if (suit >= 0 && c.suit != suit) same = false;
            suit = c.suit;
        }
        add(kCardsDiscarded, n);
        if (jacks >= 5) unlockJoker(J_130);
        if (same && royal == 31) unlockJoker(J_138);
    }
    // A blind beaten (before Run::defeat moves on).
    void roundWon(const run::Run& r) {
        using namespace run;
        add(kRounds), discover(kBlind, r.id(r.blind)), roundJokers(r);
        if (r.handsPlayed == 1) add(kSingleHandStreak); else if (!off) p.stats[kSingleHandStreak] = 0;
        if (r.blind != kBoss) return;
        if (r.handsPlayed == 1 && !r.discardsUsed) unlockJoker(J_129);
        if (r.last.hand.type == kHighCard) unlockJoker(J_115);
    }
    void cashedOut(const run::Run& r, int interest) {
        const int most = r.interestMost();
        if (interest >= most) add(kInterestStreak); else if (!off) p.stats[kInterestStreak] = 0;
    }
    void won(const run::Run& r) {
        using namespace run;
        if (off || r.challenge != kNoChallenge) return;
        // win_stake's G.PROGRESS is from set_profile_progress before this win (win_game calls it after the checks)
        bool allDecks = true, allJokers = true;
        for (uint8_t w : p.deckWins) allDecks &= w >> 7 & 1;
        for (uint8_t w : p.jokerWin) allJokers &= w >= 8;
        add(kWins);
        p.currentStreak++;
        if (p.currentStreak > p.winStreak) p.winStreak = p.currentStreak;
        for (int s = 0; s < r.stake; s++) p.deckWins[r.deck] |= uint8_t(1 << s);
        for (int i = 0; i < r.jokers.count; i++) if (uint8_t& w = p.jokerWin[jokerAt(r.jokers.list[i].id)]; w < r.stake) w = uint8_t(r.stake);
        unlockJoker(J_123);
        if (maxJokers <= 4) unlockJoker(J_137);
        if (r.round <= J_124_unlock_n_rounds) unlockJoker(J_124);
        if (r.round <= J_125_unlock_n_rounds) unlockJoker(J_125);
        constexpr struct { HandType h; JokerId j; } kNever[] = TABLE_WIN_NO_HAND;
        for (auto [h, j] : kNever) if (!r.handTypes.state[h].played) unlockJoker(j);
        constexpr struct { Deck won, opens; } kAfter[] = TABLE_WIN_DECK;  // win_deck
        for (auto [w, o] : kAfter) if (r.deck == w) unlock(kDeck, o);
        constexpr struct { int stake; Deck d; } kStakeDecks[] = TABLE_WIN_STAKE;
        for (auto [s, d] : kStakeDecks) if (bestStake() >= s) unlock(kDeck, d);
        challengeUnlock();  // set_deck_win
        const int top = bestStake();  // win_stake, then win
        if (top >= 2) achieve(ACH_04);
        if (top >= 4) achieve(ACH_05);
        if (top >= 8) achieve(ACH_06);
        if (allDecks) achieve(ACH_30);
        if (allJokers) achieve(ACH_31);
        achieve(ACH_03);
        if (r.round <= 12) achieve(ACH_11);
        if (!r.timesRerolled) achieve(ACH_21);
        dirty = true;
    }
    // set_challenge_unlock (misc_functions.lua:1112): after a deck win and a challenge win. Unlock All shows 20 (challenges()).
    int challenges() const { return p.allUnlocked ? 20 : p.challengesUnlocked; }
    static constexpr int kChallengeWins = 5;  // G.CHALLENGE_WINS
    int decksWon() const { int n = 0; for (uint8_t w : p.deckWins) n += w != 0; return n; }  // at any stake
    void challengeUnlock() {
        if (p.challengesUnlocked) {
            const int n = __builtin_popcount(p.challengesDone) + 5;
            p.challengesUnlocked = uint8_t(n > 20 ? 20 : n), dirty = true;
            return;
        }
        if (decksWon() < kChallengeWins) return;
        p.challengesUnlocked = 5, dirty = true;
        if (toastCount < 8) toasts[toastCount++] = {kDeck, 15};  // notify_alert of the challenge deck: its back
    }
    // win_game (state_events.lua:19): a challenge won is marked done, and nothing else counts.
    void wonChallenge(const run::Run& r) {
        if (r.challenge >= kChallengeCount) return;
        p.challengesDone |= 1u << r.challenge, dirty = true;
        challengeUnlock();
        achieve(ACH_22);
        if (p.challengesDone == (1u << kChallengeCount) - 1) achieve(ACH_23);
    }
    void lost(const run::Run& r) {
        add(kLosses);
        if (!off && r.challenge == run::kNoChallenge && r.ante <= run::kWinAnte) p.currentStreak = 0, dirty = true;  // game over before a win
    }
};

}  // namespace prof
