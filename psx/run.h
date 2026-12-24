// The rules of a run: antes of three blinds (Small, Big, Boss), how a run moves between them, the
// score each needs, and what the bosses do. The blinds' data comes from the game (build/setup.h).
// No drawing or PS1 code, so tests/run_test.cpp can play whole runs on the host.
//
//   blind select --play--> round --beaten--> cash out --> shop --> next()
//        +-------skip()--> a Tag --> next()
//
// The shop and consumables are in shop.h, which this includes.
#pragma once
#include <stdint.h>
#include "hands.h"
#include "items.h"
#include "jokers.h"
#include "luarng.h"
#include "setup.h"

namespace run {

enum class BlindState : uint8_t { Hide, Upcoming, Select, Current, Defeated, Skipped };
// kStateNames (texts.h) names them, but Hide.

enum { kSmall, kBig, kBoss, kBlinds };
constexpr int kMaxCards = 240, kMaxHand = 32;  // cards at once: a destroyed card's id is given again (addCard); ids are uint8_t, so 255 is the limit
constexpr int kWinAnte = GAME_win_ante, kHandsPerRound = START_hands, kDiscardsPerRound = START_discards, kHandSize = START_hand_size;

// The base score for an ante. scaling: 1, 2 or 3.
inline double anteBase(int ante, int scaling) {
    if (ante >= kAnteBases) return __builtin_inf();  // where the game's number overflows too
    return kAnteBase[scaling - 1][ante < 0 ? 0 : ante];
}

// A number as the game shows it: 1,234,567, and 1.234e11 from there up (or when sci is set).
// Fractions: 1.25 below 10, 12.5 below 100, then none.
inline const char* formatNumber(char* out, double v, bool commas = true, bool sci = false) {
    char* p = out;
    if (v < 0) *p++ = '-', v = -v;
    if (v > 1.7976931348623157e308) { luarng::copy(p, "inf", 4); return out; }
    if (v < 1e11 && !sci) {
        char digits[13];
        int n = 0, places = v == luarng::floor(v) || v >= 100 ? 0 : v >= 10 ? 1 : 2;
        uint64_t i = uint64_t(v * (places == 2 ? 100 : places ? 10 : 1) + 0.5);
        for (; places && i % 10 == 0; places--) i /= 10;
        do digits[n++] = char('0' + i % 10), i /= 10; while (i || n <= places);
        while (n--) {
            *p++ = digits[n];
            if (n && n == places) *p++ = '.';
            else if (commas && !places && n && n % 3 == 0) *p++ = ',';
        }
    } else {
        int e = 0;
        while (v >= 10) v /= 10, e++;
        int m = int(v * 1000 + 0.5);
        if (m == 10000) m = 1000, e++;
        *p++ = char('0' + m / 1000), *p++ = '.';
        *p++ = char('0' + m / 100 % 10), *p++ = char('0' + m / 10 % 10), *p++ = char('0' + m % 10), *p++ = 'e';
        if (e >= 100) *p++ = char('0' + e / 100);
        if (e >= 10) *p++ = char('0' + e / 10 % 10);
        *p++ = char('0' + e % 10);
    }
    *p = 0;
    return out;
}

// A game text with its one number filled in, made once at start: notes keep a pointer to what they say.
struct Said {
    char s[32];
    Said(const char* format, const char* n) {
        char* p = s;
        for (; *format && p < s + 31; format++)
            if (format[0] == '%' && format[1] == 's') for (format++; *n && p < s + 31;) *p++ = *n++;
            else *p++ = *format;
        *p = 0;
    }
    Said(const char* format, double n) {
        char b[24];
        *this = Said(format, formatNumber(b, n));
    }
    operator const char*() const { return s; }
};
inline const Said kMinus1Mult{v_a_mult_minus, double(J_058_extra_discard_sub)}, kMinus4Mult{v_a_mult_minus, double(J_097_extra)},
    kPlus3Mult{v_a_mult, double(J_063_extra)}, kPlus3Hands{v_a_hands, double(J_047_extra)}, kMinus5Chips{v_a_chips_minus, double(J_050_extra_chip_mod)},
    kMinusXMult{v_a_xmult_minus, J_100_extra}, kUsesOfTwo{"%d/%s", double(J_137_extra)};

// One effect of a scoring hand, for the screen to replay: what gave it, and chips and mult after it.
struct Beat {
    enum Kind : uint8_t { Chips, Mult, XMult, Debuffed, Money, LevelUp, Say, Balanced } kind;
    bool joker;     // from Jokers::list, else from the played cards
    uint8_t index;
    uint8_t kicks = 0;  // played cards (bits) that shake with it: the ones Jokers that turn face cards gold or eat enhancements changed. In index's padding
    double amount, chips, mult;
    const char* say = nullptr;  // for Say; a format for amount when that isn't 0
    bool held = false, edition = false;
    int8_t alsoJoker = -1, alsoCard = -1;  // who else shakes on it: an Uncommon for the Joker that multiplies per Uncommon; the played (held, if held) card a Joker acts on (its text goes there)
    // edition: what a card's or Joker's edition gave. held: index counts the cards held instead of the ones played, the copies of the first-hand duplicating Joker last
};

// How the last hand scored. Sets of cards are bits, as in Detected.
struct HandResult {
    Detected hand;
    uint8_t scoring = 0;  // the cards that gave points
    bool blocked = false;
    int level = 1;
    double baseChips = 0, baseMult = 0;  // the hand type's own, before any beat
    uint8_t vampired = 0;         // cards the enhancement-eating Joker already took an enhancement from; only once a hand
    uint8_t added[kMaxJokers];    // cards the first-hand duplicating Joker made, by id: they go to the end of the held cards
    int addedCount = 0;
    // What some Jokers read is counted before anything changes: Steel, Stone and enhanced cards in the deck, and the empty-slot Joker's x mult.
    int steels = 0, stones = 0, enhanced = 0, stencil = 0;
    bool heldBlack = true;  // every held card is a Spade or a Club
    double chips = 0, mult = 0, total = 0;
    static constexpr int kMaxBeats = 128;  // shortcut: past 128 they still count, they just aren't shown (not saved: save.h)
    Beat beats[kMaxBeats];
    int beatCount = 0;
    int totalAt = 0;  // the total lands after this many beats; the rest are Jokers wearing out
    uint8_t destroyed = 0;         // played cards that are gone...
    uint8_t destroyedAt[5] = {};   // ...from the screen after this many beats
    Jokers jokers;    // as they were until the total, for the screen: some may be gone by now
};

// Something that happened between hands, for the screen to tell.
struct Note { const char* who; const char* what; int money; int8_t joker = -1; bool num = false; };  // what is null when it's money; num: what is a printf format for money; joker: the slot that says it

// A Tarot, Planet or Spectral card you hold. extra: added to what it sells for.
struct Consumable { Set set; uint8_t id; bool negative; int extra; uint16_t age; };
// Something on the shelf or in an open pack: a Joker, a playing card, or the id of a consumable. free: a Tag paid for it.
struct Offer { Set set = Set::None; uint8_t id = 0; bool free = false; uint16_t age = 0; Joker joker; Card card; };
struct HeldTag { Tag id = kTags; HandType hand = kHighCard; };  // hand: the one the Tag that levels a hand chose
enum class Place : uint8_t { Shelf, Pack, Slots };

struct Run {
    int ante = 1, blind = kSmall;
    BlindId boss = BL_14;  // this ante's; pickBoss() sets it
    int round = 0;  // rounds played; skipped blinds don't count
    int pending = 0;  // money earned while a hand scores; reaches `money` once it's over
    int handsTotal = 0, skips = 0;  // this run: hands played, blinds skipped
    // G.GAME.round_scores, for the run's end: cards played and discarded (the boss that discards held cards too), bought (cards, Jokers, items,
    // Vouchers, packs; not a tag's pack), shop rerolls, discoveries (the profile counts them, saved here), the best hand.
    uint16_t cardsPlayed = 0, cardsDiscarded = 0, cardsPurchased = 0, timesRerolled = 0, discoveries = 0;
    double bestHand = 0;
    int money = START_dollars;
    int hands = kHandsPerRound, discards = kDiscardsPerRound, deckLeft = kDeckSize;
    uint8_t pile[kMaxCards];  // the draw pile: the bottom card first, deckLeft of them
    double score = 0;
    int handsPlayed = 0, discardsUsed = 0;  // this round
    int maxSelect = 5;  // how many cards one play may use; modifiers will raise or lower it
    int scaling = 1;       // 2 or 3 from the higher stakes (begin)
    bool plasma = false;   // the deck that balances chips and mult, and doubles the targets
    bool seeded = false;   // a typed seed or the tutorial's: unlocks and discovery are off (docs/progression-and-collection.md 1)
    uint8_t locked[(150 + 32 + 7) / 8] = {};  // the profile's locks when it began, by collection order: Jokers, then Vouchers
    bool isLocked(int at) const { return locked[at / 8] >> (at % 8) & 1; }
    Deck deck = kNoDeck;
    int stake = 1;         // 1 to 8: from 4 Jokers can be Eternal, from 7 Perishable, at 8 Rental
    Challenge challenge = kNoChallenge;
    // The challenge's custom rule r: its value (no_reward_specific: kSmall or kBig), -1 when it doesn't have it.
    int rule(int r, int from = 0) const {
        if (challenge >= kChallengeCount) return -1;
        for (int i = from; i < 3; i++) if (kChallengeDefs[challenge].rules[i][0] == r) return kChallengeDefs[challenge].rules[i][1];
        return -1;
    }
    int mod(ChMod m, int normal) const {  // a starting value (starting_params): the challenge's, else the normal one
        for (int i = 0; i < 3 && challenge < kChallengeCount; i++) if (kChallengeDefs[challenge].mods[i][0] == m) return kChallengeDefs[challenge].mods[i][1];
        return normal;
    }
    int slotsLost = 0;            // the Joker slots there were when the challenge's boss set them to 0
    int startSize = kDeckSize;    // starting_deck_size, for the Joker that grows per card under the start size: the cards begin() built
    bool bans(int set, int id) const;  // set: a Set, or kBanPack, kBanTag, kBanBlind

    // --- What shop.h works with ---
    static constexpr int kMaxItems = 16, kMaxTags = 16, kMaxVouchers = 4, kMaxShelf = 4, kMaxOffers = 5;
    static constexpr uint8_t kNoPack = 255;
    Consumable items[kMaxItems];
    int itemCount = 0;
    bool usingNegative = false;  // the Negative consumable being used: its slot goes last
    HeldTag tags[kMaxTags], blindTags[2];  // held, oldest first; and what skipping Small and Big gives this ante
    int tagCount = 0;
    Offer shelf[kMaxShelf], offers[kMaxOffers];  // for sale; in the open pack
    int shelfCount = 0, offerCount = 0, choices = 0;  // choices: cards still to take from the pack
    uint8_t packs[2] = {kNoPack, kNoPack}, pack = kNoPack;  // for sale, and the open one, as in packDef
    bool packsFree = false, buffoonGiven = false;
    Voucher voucher = kNoVoucher, vouchers[kMaxVouchers];  // this ante's, and those on display
    // The tutorial's forced picks (docs/tutorial.md phases 2 and 3): each used without a roll. forcedShop: how many of
    // [Joker, Tarot] the shelf still owes, taken from the end. packSurcharge: +$3 a pack, for the first shop.
    Voucher forcedVoucher = kNoVoucher;
    int8_t forcedTags[2] = {-1, -1};
    uint8_t forcedShop = 0;
    bool packSurcharge = false;
    int voucherCount = 0;
    uint32_t bought = 0;         // the vouchers redeemed, one bit each
    int rerollCost = START_reroll_cost, rerollUp = 0, freeRerolls = 0;  // rerollUp: paid ones since the blind started
    bool d6 = false;             // the Tag that makes rerolls free is at work, until the end of the next round
    bool rerolledBoss = false;   // this ante
    int inflation = 0, ectoplasms = GAME_ecto_minus, handSizeChange = 0, juggle = 0;  // ectoplasms: what the next one takes
    int tarotsUsed = 0, unusedDiscards = 0;  // this run
    Set lastSet = Set::None;     // the last Tarot or Planet used, for the Tarot that copies the last one used
    uint8_t lastUsed = 0;
    bool extinct = false;        // the banana Joker went extinct: its successor can come
    bool leafGone = false;       // the boss that debuffs all cards until a Joker is sold: one was
    bool exists[int(Set::Card)][kJokerIds] = {};  // by Set and id: one is for sale, in a pack or yours, so no other comes

    bool redeemed(Voucher v) const { return bought >> v & 1; }
    int jokerSlots() const;
    int itemSlots() const;
    bool jokerRoom() const { return jokers.count < jokerSlots() && jokers.count < kMaxJokers; }
    bool itemRoom() const { return itemCount < itemSlots() && itemCount < kMaxItems; }
    int handsEach() const;
    int discardsEach() const;
    int price(int base, Edition e = Edition::None, bool free = false, bool rental = false) const;
    int itemCost(Set set, bool negative) const;
    int sellValue(const Joker& j) const;
    int sellValue(const Consumable& c) const;
    int cost(const Offer& o) const;
    int packCost(int i) const;
    bool canPay(int cost) const;
    bool banned(Set set, int id) const;
    bool crossed(Set set, int id) const;
    template <class F> int choose(int n, F out, const char* key, int fallback, luarng::Seeds& seeds);
    Edition rollEdition(const char* key, luarng::Seeds& seeds, double m = 1, bool noNegative = false) const;
    Joker newJoker(JokerId id, luarng::Seeds& seeds);
    Joker makeJoker(int rarity, const char* source, Place place, luarng::Seeds& seeds);
    int makeItem(Set set, const char* source, luarng::Seeds& seeds, bool soulCheck);
    Card makeCard(bool enhanced, const char* source, luarng::Seeds& seeds);
    void forget(Set set, int id);
    void forget(Offer& o);
    bool gain(const Joker& j);
    void drop(int i);
    bool gainItem(Set set, int id, bool negative = false);
    bool giveItem(Set set, const char* source, luarng::Seeds& seeds);
    int addCard(const Card& c);
    bool cardRoom() const {  // can addCard give an id?
        if (idsUsed < kMaxCards) return true;
        for (int i = 0; i < idsUsed; i++) if (cards[i].spare) return true;
        return false;
    }
    void toBottom(int id);
    void sold();
    bool sellJoker(int i, luarng::Seeds* seeds = nullptr);  // the Joker that duplicates another when sold needs the seeds
    bool sellItem(int i);
    int takeTag(Tag t);
    Offer makeOffer(luarng::Seeds& seeds);
    void fillShelf(luarng::Seeds& seeds);
    void recount(bool paid = false);
    int rollPack(luarng::Seeds& seeds);
    void openShop(luarng::Seeds& seeds);
    bool reroll(luarng::Seeds& seeds);
    bool canBuy(int i, bool now = false) const;
    bool buy(int i, luarng::Seeds& seeds, bool now = false);
    void leaveShop(luarng::Seeds& seeds);
    bool canUse(Set set, int id, int count, const uint8_t* picked, int n, bool owned) const;
    bool useItem(int i, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds);
    void destroyHeld(const uint8_t* ids, int n, bool hanged, uint8_t* hand, int& count);
    void use(Set set, int id, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds);
    bool openPack(int i, luarng::Seeds& seeds);
    void unpack(int which, luarng::Seeds& seeds);
    bool canTake(int i, int count, const uint8_t* picked, int n) const;
    bool takeOffer(int i, uint8_t* hand, int& count, const uint8_t* picked, int n, luarng::Seeds& seeds);
    void closePack(bool skipped, const uint8_t* hand, int count);
    int rollVoucher(const char* key, luarng::Seeds& seeds);
    int rollAnteVoucher(luarng::Seeds& seeds);
    bool redeem(int i, luarng::Seeds& seeds);
    void rollTags(luarng::Seeds& seeds);
    void gainTag(HeldTag t);
    void instantTags(luarng::Seeds& seeds);
    bool blindTag(luarng::Seeds& seeds);
    bool canRerollBoss() const;
    bool rerollBoss(luarng::Seeds& seeds);
    void begin(luarng::Seeds& seeds);  // a new run, on the seed just set
    // -------------------------------

    bool triggered = false;            // the boss acted on this hand; the Joker that pays when the boss acts pays for it
    HandType mouthHand = kHandTypes;   // the boss that allows one hand type: the only type allowed this round, once one is played
    HandType oxHand = kHighCard;       // the boss that takes money for the most played hand: the run's most played type as of the last Boss
    bool heartReady = false;           // the boss that debuffs a random Joker picks again at the next draw
    Suit ancientSuit = kSpades, idolSuit = kSpades;  // this round's, for the Jokers that look for this round's suit and card
    uint8_t idolRank = kAce, mailRank = kAce;  // and the one that pays for discarding a rank
    bool bossDisabled = false;         // by the Joker or the sale that disables the boss, until the next blind
    int bossTook = 0;                  // the hands or discards the boss took, given back when disabled
    bool savedRound = false;           // the Joker that prevents death saved this round: its blind pays nothing
    bool firstDrawDone = false;        // the moment of the Joker that adds a sealed card has passed this round
    int jokerDiscards = 0;             // what the Jokers add to discards, as of the last jokersChanged
    uint16_t planetsUsed = 0;          // this run, one bit per Planet, for the Joker that pays per Planet used
    Suit castleSuit = kSpades;         // and for the Joker that grows per discarded card of a suit
    static constexpr int kMaxNotes = 24;  // shortcut: past 24 in one go, later ones still happen but aren't told
    Note notes[kMaxNotes];  // from the last discard, blind start or round end
    int noteCount = 0;
    Tag fired[kMaxTags];  // the Tags used up since the screen last took them, for it to show them going (Tag:yep)
    int firedCount = 0;
    bool rareWasted = false;  // the Tag that gives a Rare Joker among them had nothing left to give (Tag:nope)
    int idsUsed = kDeckSize;   // ids 0 to idsUsed - 1 have been given out; a destroyed one is given again once spare
    Card cards[kMaxCards];  // by card id; after idsUsed, as a save keeps only the cards given out
    int deckSize = kDeckSize;  // cards owned
    Hands handTypes;
    Jokers jokers;  // call jokersChanged() after touching it
    Owned owned;
    double luck = 1;  // the P of every "P in N" chance, doubled by each Joker that doubles probabilities
    bool debuffPlayed = false; // the challenge where a card that scored is debuffed for good
    bool chipsCapped = false;  // the challenge where chips can't pass your money
    HandResult last;
    BlindState states[kBlinds] = {BlindState::Select, BlindState::Upcoming, BlindState::Upcoming};
    uint8_t bossUsed[kBlindIds] = {};

    Run() { for (int i = 0; i < kDeckSize; i++) cards[i] = freshCard(i); }

    BlindId id(int slot) const { return slot == kBoss ? boss : slot == kBig ? BL_01 : BL_00; }
    const BlindDef& def(int slot) const { return kBlindDefs[id(slot)]; }
    const BlindDef& def() const { return def(blind); }
    // A disabled boss asks for x2, which undoes the big boss's x4 and the final boss's x6.
    double target(int slot) const { return anteBase(ante, scaling) * (slot == kBoss && bossDisabled ? 2 : def(slot).mult) * (plasma ? DK_14_ante_scaling : 1); }
    double target() const { return target(blind); }
    bool beaten() const { return score >= target(); }
    // Is this boss being played right now, and not disabled by a Joker?
    bool facing(BlindId b) const { return inBoss() && !bossDisabled && boss == b; }
    bool inBoss() const { return blind == kBoss && states[kBoss] == BlindState::Current; }
    // Blind:disable. Gives back what the boss took; the hand-size boss's card and ending a round already won are MainScene's.
    void disableBoss(const char* who) {
        if (!inBoss() || bossDisabled) return;
        const BlindId b = boss;
        bossDisabled = true, note(who, ph_boss_disabled);
        if (b == BL_27) discards += bossTook;
        if (b == BL_19) hands += bossTook;
        for (int i = 0; i < jokers.count; i++) jokers.list[i].faceDown = false, jokers.list[i].debuffed = jokers.list[i].expired;
        for (int i = 0; i < idsUsed; i++) cards[i].faceDown = cards[i].forced = false;  // Blind:disable turns every card up, discarded ones too
        for (int i = 0; i < idsUsed; i++) cards[i].debuffed = bossDebuffs(cards[i]);    // and its debuffs go
        jokersChanged();
    }

    // get_new_boss: among the bosses allowed at this ante (finishers on every 8th), one of the least used.
    void pickBoss(luarng::Seeds& seeds) {
        bool finisher = ante >= 2 && ante % kWinAnte == 0;
        BlindId options[kBlindIds];
        int n = 0, least = 255;
        for (int i = 0; i < kBlindIds; i++) {
            const BlindDef& d = kBlindDefs[i];
            if (!d.boss || bans(kBanBlind, i) || d.finisher != finisher || (!finisher && d.minAnte > (ante > 1 ? ante : 1))) continue;
            if (bossUsed[i] < least) least = bossUsed[i], n = 0;
            if (bossUsed[i] == least) options[n++] = BlindId(i);
        }
        boss = options[seeds.roll(RK_1249, 0, n - 1)];
        bossUsed[boss]++;
    }

    // The game's keyed random pick from the cards: the index of the card picked.
    int pickCard(const uint8_t* ids, int n, luarng::Seeds& seeds, const char* key) const {
        const int nth = seeds.roll(key, 0, n - 1);
        for (int i = 0; i < n; i++) {
            int before = 0;
            for (int j = 0; j < n; j++) before += cards[ids[j]].age < cards[ids[i]].age;
            if (before == nth) return i;
        }
        return 0;
    }
    // Puts every card you own back in the pile, oldest first.
    void gather() {
        deckLeft = 0;
        for (int id = 0; id < idsUsed; id++) {
            if (cards[id].gone) { cards[id].spare = true; continue; }  // between rounds: nothing on screen shows it now
            int at = deckLeft++;
            for (; at > 0 && cards[pile[at - 1]].age > cards[id].age; at--) pile[at] = pile[at - 1];
            pile[at] = uint8_t(id);
        }
    }
    // CardArea:shuffle, on every card you own.
    void shuffle(const char* key, luarng::Seeds& seeds) {
        gather();
        char name[16];
        luarng::copy(name, key, sizeof(name));
        formatNumber(name + luarng::len(name), ante, false);
        luarng::pseudoshuffle(pile, deckLeft, seeds.pseudoseed(name));
    }
    // What the suit and card Jokers look for this round. Rolled even if you don't own them, as the game does.
    void pickTargets(luarng::Seeds& seeds, bool first = false) {
        auto roll = [&](const char* name, int n) {
            char key[16];
            luarng::copy(key, name, sizeof(key));
            formatNumber(key + luarng::len(key), ante, false);
            return seeds.roll(key, 0, n - 1);
        };
        auto fits = [&](int i) { return !cards[i].gone && !cards[i].isStone(); };
        // A card of the deck, counted in creation order; the Ace of Spades if all are Stone Cards.
        auto pick = [&](const char* key) {
            int n = 0;
            for (int i = 0; i < idsUsed; i++) n += fits(i);
            const int nth = n ? roll(key, n) : 0;
            for (int i = 0; i < idsUsed; i++) {
                int before = 0;
                for (int k = 0; k < idsUsed; k++) before += fits(k) && cards[k].age < cards[i].age;
                if (fits(i) && before == nth) return cards[i];
            }
            Card none;
            none.rank = kAce, none.suit = kSpades;
            return none;
        };
        const Card idol = pick(RK_1786);
        idolRank = idol.rank, idolSuit = idol.suit;
        constexpr Suit order[4] = {kSpades, kHearts, kClubs, kDiamonds};
        Suit options[4];
        int n = 0;
        for (Suit s : order) if (first || s != ancientSuit) options[n++] = s;
        ancientSuit = options[roll(RK_1069, n)];
        castleSuit = pick(RK_1374).suit;
        mailRank = pick(RK_2010).rank;
    }

    void play(luarng::Seeds& seeds) {
        bossDisabled = savedRound = firstDrawDone = false, bossTook = 0;
        states[blind] = BlindState::Current;
        round++;
        hands = handsEach(), discards = discardsEach();
        if (facing(BL_19)) bossTook = hands - 1, hands = 1;
        if (facing(BL_27)) bossTook = discards, discards = 0;
        jokerDiscards = jokers.working(J_088) + J_125_d_size * jokers.working(J_125);  // already in discardsEach; a Joker may have expired
        leafGone = false;
        while (takeTag(TG_19)) juggle += TG_19_h_size;
        rerollUp = 0, freeRerolls = jokers.working(J_030), recount();
        for (Card& c : cards) c.debuffed = bossDebuffs(c), c.forced = false;
        heartReady = true;
        startBlind(seeds);
        if (facing(BL_05)) {
            for (int i = 0; i < jokers.count; i++) jokers.list[i].faceDown = true;
            for (int times = 0; times < 3 && jokers.count > 1; times++) {  // each shuffle starts from creation order
                jokers.sortByAge();
                luarng::Random rng;
                rng.seed(seeds.pseudoseed(RK_1051));
                for (int i = jokers.count; i >= 2; i--) {
                    int j = rng.random(i) - 1;
                    Joker t = jokers.list[i - 1]; jokers.list[i - 1] = jokers.list[j]; jokers.list[j] = t;
                }
            }
            pinLeft();
        }
        sweep();  // only now: the game still shuffles the ones just destroyed
    }
    // Jokers that act as a blind starts, on the order from before the boss that shuffles the Jokers. Never an Eternal one.
    void startBlind(luarng::Seeds& seeds) {
        noteCount = 0;
        auto destroy = [&](Joker& j) { j.leaving = true, note(jokerName(j.id), "Destroyed!", 0, int(&j - jokers.list)); };
        for (int i = 0; i < jokers.count; i++) {
            Joker& j = jokers.list[i];
            if (Jokers::Resolved r = jokers.resolve(i); !j.leaving && r.index >= 0 && jokers.list[r.index].id == J_142 &&
                giveItem(Set::Tarot, RK_1351, seeds)) note(jokerName(J_142), k_plus_tarot, 0, i);
            if (Jokers::Resolved r = jokers.resolve(i); !j.leaving && r.index >= 0) {
                switch (jokers.list[r.index].id) {
                    case J_047: discards = 0, hands += J_047_extra, note(jokerName(J_047), kPlus3Hands, 0, i); break;
                    case J_067: {
                        int alive = 0;
                        for (int k = 0; k < jokers.count; k++) alive += !jokers.list[k].leaving;
                        const int room = jokerSlots() - alive;
                        for (int k = 0; k < room && k < J_067_extra; k++) gain(makeJoker(kCommon, RK_2233, Place::Slots, seeds));
                        if (room > 0) note(jokerName(J_067), k_plus_joker, 0, i);
                        break;
                    }
                    case J_024: {
                        Card c;
                        const int front = seeds.roll(RK_2012, 0, kDeckSize - 1);
                        for (int id = 0; id < kDeckSize; id++) if (sortId(id) == front) c.suit = Suit(id / 13), c.rank = uint8_t(id % 13 + 2);
                        c.enhancement = Enhancement::Stone, c.age = jokers.made++;
                        if (const int made = addCard(c); made >= 0) toBottom(made), cardsJoined(1), note(jokerName(J_024), k_plus_stone, 0, i);
                        break;
                    }
                    default: break;
                }
            }
            if (j.debuffed || j.leaving) continue;
            if (j.id == J_149 && blind == kBoss) disableBoss(jokerName(J_149));
            if (j.id == J_064 && blind != kBoss) {
                j.stored.xmult += J_064_extra, noteNum(jokerName(J_064), v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);  // CL:2503: the new value
                int options[kMaxJokers], n = 0;
                for (int k = 0; k < jokers.count; k++) {
                    if (k == i || jokers.list[k].leaving || jokers.list[k].eternal) continue;
                    int at = n++;  // oldest first
                    for (; at > 0 && jokers.list[options[at - 1]].age > jokers.list[k].age; at--) options[at] = options[at - 1];
                    options[at] = k;
                }
                if (n) destroy(jokers.list[options[seeds.roll(RK_2008, 0, n - 1)]]);
            }
            if (j.id == J_021 && i + 1 < jokers.count && !jokers.list[i + 1].leaving && !jokers.list[i + 1].eternal) {
                j.stored.mult += 2 * sellValue(jokers.list[i + 1]), noteNum(jokerName(J_021), v_a_mult, int(j.stored.mult) * 100, i);
                destroy(jokers.list[i + 1]);
            }
        }
    }
    // slot: the tray Joker that says it (the copier, for the copying Jokers), for MainScene to shake; -1: none.
    void note(const char* who, const char* what, int money = 0, int slot = -1) {
        if (noteCount < kMaxNotes) notes[noteCount++] = {who, what, money, int8_t(slot)};
    }
    void noteNum(const char* who, const char* format, int value, int slot = -1) {  // a value in its words (a format with %d, or %s for a value x 100)
        if (noteCount < kMaxNotes) notes[noteCount++] = {who, format, value, int8_t(slot), true};
    }
    // Takes out the Jokers marked as leaving.
    void sweep() {
        for (int i = jokers.count - 1; i >= 0; i--) if (jokers.list[i].leaving) drop(i);
    }
    bool skip(luarng::Seeds& seeds) {
        if (blind == kBoss) return false;
        states[blind] = BlindState::Skipped, skips++;
        gainTag(blindTags[blind]);
        next(), instantTags(seeds);  // then call blindTag
        for (int i = 0; i < jokers.count; i++)  // CL:2429: its new xmult (x 100: "%s" notes)
            if (const Joker& j = jokers.list[i]; j.id == J_114 && !j.debuffed) noteNum(jokerName(J_114), v_a_xmult, 100 + int(J_114_extra * 100) * skips, i);
        return true;
    }

    int handSize() const {
        int size = mod(kModHandSize, kHandSize) - facing(BL_16) + VO_31_extra * redeemed(VO_31) + VO_32_extra * redeemed(VO_32) + handSizeChange + juggle;
        for (int i = 0; i < jokers.count; i++) {
            const Joker& j = jokers.list[i];
            if (j.debuffed) continue;
            size += j.id == J_136 ? -J_136_extra_h_size : j.id == J_087 ? J_087_h_size : j.id == J_111 ? J_111_extra_h_size : j.id == J_125 ? J_125_h_size : j.id == J_080 ? int(j.stored.chips) : 0;
        }
        if (const int per = rule(kMinusHandSizePerXDollar); per > 0) size -= money < 0 ? -((per - 1 - money) / per) : money / per;  // rounds down
        return size;
    }
    // How many cards to draw into a hand of n.
    int drawCount(int n) const {
        int want = handSize() - n;
        if (facing(BL_24) && (handsPlayed || discardsUsed)) want = 3;
        return want < 0 ? 0 : want < deckLeft ? want : deckLeft;
    }
    // Is this card, being drawn now, face down? Uses up a random number for the boss that draws cards face down.
    bool drawnFaceDown(const Card& card, bool afterPlay, luarng::Seeds& seeds) const {
        if (const int n = rule(kFlippedCards); n > 0) { const bool boss = bossFaceDown(card, afterPlay, seeds); return seeds.roll(RK_1698) < 1.0 / n || boss; }  // rolled either way, whatever the probabilities
        return bossFaceDown(card, afterPlay, seeds);
    }
    bool bossFaceDown(const Card& card, bool afterPlay, luarng::Seeds& seeds) const {
        if (facing(BL_28)) return seeds.chance(RK_2516, 7, luck);
        return (facing(BL_15) && !handsPlayed && !discardsUsed) || (facing(BL_17) && card.isFace(owned, true)) ||
               (facing(BL_10) && afterPlay);
    }
    // After cards are drawn: the boss that debuffs a Joker moves to another, the boss that forces a card selects one of the n.
    void drawn(const uint8_t* hand, int n, luarng::Seeds& seeds) {
        if (facing(BL_07) && heartReady && jokers.count) {
            int options[kMaxJokers], count = 0;
            for (int i = 0; i < jokers.count; i++) {
                if (!jokers.list[i].debuffed || jokers.count < 2) {
                    int at = count++;  // oldest first
                    for (; at > 0 && jokers.list[options[at - 1]].age > jokers.list[i].age; at--) options[at] = options[at - 1];
                    options[at] = i;
                }
                jokers.list[i].debuffed = jokers.list[i].expired;
            }
            jokers.list[options[seeds.roll(RK_1545, 0, count - 1)]].debuffed = true;
            jokersChanged();
        }
        heartReady = false;
        if (facing(BL_06) && n) {
            for (int i = 0; i < n; i++) if (cards[hand[i]].forced) return;
            cards[hand[pickCard(hand, n, seeds, RK_1387)]].forced = true;
        }
    }
    // The boss that discards held cards: call between committing a hand and playCards, with the n cards still held.
    // Discards two of them, as one discard, and returns how many are left.
    int hook(uint8_t* held, int n, luarng::Seeds& seeds) {
        uint8_t out[2];
        int count = 0;
        noteCount = 0;
        for (int times = 0; times < 2 && n && facing(BL_14); times++) {
            int i = pickCard(held, n, seeds, RK_1774);
            out[count++] = held[i];
            for (n--; i < n; i++) held[i] = held[i + 1];
        }
        if (count) discarded(out, count, seeds, true);
        return n;
    }

    bool bossDebuffs(const Card& card) const {
        auto suit = [&](Suit s) { return card.isSuit(s, SuitCheck::IgnoreDebuff, owned); };
        return card.alwaysDebuffed || (facing(BL_08) && !leafGone) || (facing(BL_03) && suit(kClubs)) || (facing(BL_12) && suit(kSpades)) ||
               (facing(BL_13) && suit(kHearts)) || (facing(BL_29) && suit(kDiamonds)) ||
               (facing(BL_22) && card.isFace(owned, true)) || (facing(BL_21) && card.playedThisAnte);
    }
    // Rebuilds the card: it keeps its permanent chips, forgets it was played, and the boss looks at it again.
    void setEnhancement(Card& card, Enhancement e) {
        card.enhancement = e;
        card.playedThisAnte = card.alwaysDebuffed = false;
        card.debuffed = bossDebuffs(card);
    }
    // A hand the boss doesn't allow is still spent, but scores nothing.
    bool allowed(HandType type, int cards) const {
        if (facing(BL_23)) return cards >= 5;
        if (facing(BL_04)) return !handTypes.state[type].playedThisRound;
        if (facing(BL_18)) return mouthHand == kHandTypes || mouthHand == type;
        return true;
    }

    // A new Joker, with what it picks when it arrives. False if there is no room.
    bool gain(JokerId id, luarng::Seeds& seeds) { return jokers.count < kMaxJokers && gain(newJoker(id, seeds)); }
    // The Joker that pays for one hand type: a visible hand other than `not_`. shortcut: in our order of the hands, so a PC seed gives another
    // pick; the game's comes from an unordered table, and needs LuaJIT's hashing to copy.
    void pickWanted(Joker& j, HandType not_, luarng::Seeds& seeds, const char* key = RK_2439) {
        HandType options[kHandTypes];
        int n = 0;
        for (int t = 0; t < kHandTypes; t++) if (handTypes.state[t].visible && t != not_) options[n++] = HandType(t);
        j.wants = options[seeds.roll(key, 0, n - 1)];
    }

    // When you gain something the game asks the Boss about every card again: the boss that debuffs cards played this ante then counts what was just played.
    // While a hand scores, that waits for its end.
    bool scoring = false, askBoss = false;
    void asked() {
        if (askBoss) for (int i = 0; i < idsUsed; i++) cards[i].debuffed = bossDebuffs(cards[i]);
        askBoss = false;
    }
    void pinLeft() {  // CardArea:align_cards's sort: Pinned Jokers first, the newest of them leftmost
        for (int i = 1; i < jokers.count; i++)
            for (int j = i; j > 0 && jokers.list[j].pinned && !(jokers.list[j - 1].pinned && jokers.list[j - 1].age > jokers.list[j].age); j--) {
                const Joker t = jokers.list[j]; jokers.list[j] = jokers.list[j - 1]; jokers.list[j - 1] = t;
            }
    }
    // The rules the working Jokers change: again whenever one stops working (an expired Perishable) or the Jokers change.
    void rulesChanged() {
        owned = {.fourFingers = jokers.own(J_018), .shortcut = jokers.own(J_069), .smeared = jokers.own(J_113),
                 .pareidolia = jokers.own(J_037), .splash = jokers.own(J_052)};
        luck = 1;
        for (int i = 0; i < jokers.count; i++) if (jokers.list[i].id == J_126 && !jokers.list[i].debuffed) luck *= 2;
    }
    void jokersChanged() {
        pinLeft();
        rulesChanged();
        for (Card& c : cards) c.debuffed = bossDebuffs(c);
        // Jokers that change the discard count change the discards you have now too, as they come, go or are debuffed.
        const int d = jokers.working(J_088) + J_125_d_size * jokers.working(J_125);
        if (states[blind] == BlindState::Current) discards = discards + d - jokerDiscards < 0 ? 0 : discards + d - jokerDiscards;
        jokerDiscards = d;
        if (jokers.own(J_149)) disableBoss(jokerName(J_149));
    }

    // The hand these cards make; ids in screen order.
    Detected detect(const uint8_t* ids, int n) const {
        const Card* hand[5];
        for (int i = 0; i < n; i++) hand[i] = &cards[ids[i]];
        return run::detect(hand, n, owned);
    }

    // What a scoring card gives by itself, each time it scores. lucky: set if one of a Lucky Card's rolls hit.
    Answer cardAnswer(const Card& c, bool& lucky, luarng::Seeds& seeds) const {
        Answer a;
        a.chips = (c.isStone() ? EN_06_bonus : c.chips()) + (c.enhancement == Enhancement::Bonus ? EN_01_bonus : 0) + c.permanentChips;
        if (c.enhancement == Enhancement::Mult) a.mult = EN_02_mult;
        if (c.enhancement == Enhancement::Glass) a.xmult = EN_04_Xmult;  // and may break: destroyCards
        if (c.seal == Seal::Gold) a.money = 3;
        if (c.enhancement == Enhancement::Lucky) {
            if (seeds.chance(RK_1998, 5, luck)) a.mult = EN_08_mult, lucky = true;
            if (seeds.chance(RK_1997, 15, luck)) a.money += EN_08_p_dollars, lucky = true;
        }
        return a;
    }
    static Answer editionAnswer(Edition e) {
        return e == Edition::Foil ? Answer{.chips = ED_02_extra} : e == Edition::Holographic ? Answer{.mult = ED_03_extra}
             : e == Edition::Polychrome ? Answer{.xmult = ED_04_extra} : Answer{};
    }
    // What the i-th Joker gives for a card that is scoring. Only an owner grows; the Joker that adds chips to cards also acts through a copy.
    Answer onCard(int i, Card& c, bool firstFace, bool lucky, luarng::Seeds& seeds) {
        Jokers::Resolved r = jokers.resolve(i);
        if (r.index < 0) return {};
        Joker& j = jokers.list[r.index];
        auto suit = [&](Suit s) { return c.isSuit(s, SuitCheck::Normal, owned); };
        auto when = [](bool yes, const Answer& a) { return yes ? a : Answer{}; };
        const int rank = c.rankOf();  // 0 for a Stone Card
        const bool face = c.isFace(owned);
        switch (j.id) {
            case J_002: return when(suit(kDiamonds), {.mult = J_002_extra_s_mult});
            case J_003: return when(suit(kHearts), {.mult = J_003_extra_s_mult});
            case J_004: return when(suit(kSpades), {.mult = J_004_extra_s_mult});
            case J_005: return when(suit(kClubs), {.mult = J_005_extra_s_mult});
            case J_118: return when(suit(kSpades), {.chips = J_118_extra});
            case J_119: return when(suit(kClubs), {.mult = J_119_extra});
            case J_116: return when(suit(kDiamonds), {.money = J_116_extra});
            case J_117: return when(suit(kHearts) && seeds.chance(RK_1238, J_117_extra_odds, luck), {.xmult = J_117_extra_Xmult});
            case J_099: return when(suit(ancientSuit), {.xmult = J_099_extra});
            case J_127: return when(rank == idolRank && suit(idolSuit), {.xmult = J_127_extra});
            case J_033: return when(face, {.chips = J_033_extra});
            case J_104: return when(face, {.mult = J_104_extra});
            case J_078: return when(firstFace, {.xmult = J_078_extra});
            case J_147: return when(rank == kKing || rank == kQueen, {.xmult = J_147_extra});
            case J_041: return when(rank == kAce, {.mult = J_041_extra_mult, .chips = J_041_extra_chips});
            case J_031: return when(rank == kAce || rank == 2 || rank == 3 || rank == 5 || rank == 8, {.mult = J_031_extra});
            case J_039: return when(rank && rank <= 10 && rank % 2 == 0, {.mult = J_039_extra});
            case J_040: return when(rank == kAce || (rank <= 10 && rank % 2 == 1), {.chips = J_040_extra});
            case J_101: return when(rank == 10 || rank == 4, {.mult = J_101_extra_mult, .chips = J_101_extra_chips});
            case J_042: return when(face && seeds.chance(RK_1258, J_042_extra, luck), {.money = J_042_extra});
            case J_106: return when(c.enhancement == Enhancement::Gold, {.money = J_106_extra});
            case J_026:
                return {.say = rank == 8 && itemRoom() && seeds.chance(RK_0103, J_026_extra, luck) && giveItem(Set::Tarot, RK_0102, seeds) ? k_plus_tarot : nullptr};
            case J_056: c.permanentChips += J_056_extra; return {.say = k_upgrade_ex};  // counts from the card's next trigger
            case J_124:
                if (r.copy || rank != 2) return {};
                j.stored.chips += J_124_extra_chip_mod;
                return {.say = k_upgrade_ex};
            case J_091:
                if (r.copy || !lucky) return {};
                j.stored.xmult += J_091_extra;
                return {.say = k_upgrade_ex};
            default: return {};
        }
    }
    // How many more times a scoring card scores. first: it is the leftmost scoring card.
    // from: who gives each repeat, in the order they play (evaluate_play): -1 the card's Red Seal, then the Jokers (a copier itself).
    int retriggers(const Card& c, bool first, int8_t* from = nullptr) const {
        int more = 0;
        auto add = [&](int who, int n) { for (; n > 0; n--) { if (from) from[more] = int8_t(who); more++; } };
        add(-1, c.seal == Seal::Red);
        for (int i = 0; i < jokers.count; i++) {
            Jokers::Resolved r = jokers.resolve(i);
            if (r.index < 0) continue;
            switch (jokers.list[r.index].id) {
                case J_115: add(i, first ? J_115_extra : 0); break;
                case J_109: add(i, c.isFace(owned)); break;
                case J_036: add(i, c.rankOf() >= 2 && c.rankOf() <= 5); break;
                case J_028: add(i, hands == 0); break;
                case J_102: add(i, 1); break;
                default: break;
            }
        }
        return more;
    }
    // What the i-th Joker gives for a held card. lowest: it is the one the lowest-held-card Joker looks at.
    Answer onHeld(int i, const Card& c, bool lowest, luarng::Seeds& seeds) const {
        Jokers::Resolved r = jokers.resolve(i);
        if (r.index < 0 || c.debuffed) return {};
        switch (jokers.list[r.index].id) {
            case J_072: if (c.rankOf() == kKing) return {.xmult = J_072_extra}; break;
            case J_140: if (c.rankOf() == kQueen) return {.mult = J_140_extra}; break;
            case J_029: if (lowest) return {.mult = 2 * c.chips()}; break;
            case J_082: if (c.isFace(owned) && seeds.chance(RK_2133, J_082_extra_odds, luck)) return {.money = J_082_extra_dollars}; break;
            default: break;
        }
        return {};
    }
    // Step 6: the cards still held, left to right. Unlike scoring cards, one repeats only if its first pass gave something.
    void scoreHeld(const uint8_t* held, int n, luarng::Seeds& seeds) {
        const int total = n + last.addedCount;
        auto at = [&](int k) -> const Card& { return cards[k < n ? held[k] : last.added[k - n]]; };
        int lowest = -1;  // the Ace is high, Stone Cards don't count, ties go to the right
        for (int k = 0; k < total; k++)
            if (at(k).rankOf() && (lowest < 0 || at(k).rankOf() <= at(lowest).rankOf())) lowest = k;
        for (int k = 0; k < total; k++) {
            const Card& c = at(k);
            int8_t from[kMaxJokers + 1];  // who gives each repeat, as in scoreCard
            for (int pass = 0, passes = 1; pass < passes; pass++) {
                if (pass) beat(Beat::Say, from[pass - 1] >= 0, from[pass - 1] >= 0 ? from[pass - 1] : k, 0, k_again_ex, from[pass - 1] < 0);
                Answer own, theirs[kMaxJokers];  // editions do nothing here
                if (c.enhancement == Enhancement::Steel && !c.debuffed) own.xmult = EN_05_h_x_mult;
                bool any = own.xmult != 1;
                for (int i = 0; i < jokers.count; i++) {
                    theirs[i] = onHeld(i, c, k == lowest, seeds);
                    any |= theirs[i].mult || theirs[i].money || theirs[i].xmult != 1;
                    if (Jokers::Resolved r = jokers.resolve(i); !pass && c.debuffed && r.index >= 0) {  // CL:3272-3320: it says so, and gives nothing
                        const JokerId id = jokers.list[r.index].id;
                        if ((id == J_072 && c.rankOf() == kKing) || (id == J_140 && c.rankOf() == kQueen) || (id == J_029 && k == lowest))
                            beat(Beat::Debuffed, true, i, 0);
                    }
                }
                if (!pass && any) {
                    if (c.seal == Seal::Red && !c.debuffed) from[passes++ - 1] = -1;
                    for (int i = 0; i < jokers.count; i++) {
                        Jokers::Resolved r = jokers.resolve(i);
                        if (r.index >= 0 && jokers.list[r.index].id == J_019) from[passes++ - 1] = int8_t(i);
                    }
                }
                apply(own, false, k, true);
                const int was = last.beatCount;
                for (int i = 0; i < jokers.count; i++) apply(theirs[i], true, i);
                for (int b = was; b < last.beatCount; b++) last.beats[b].alsoCard = int8_t(k), last.beats[b].held = true;  // SE: the held card shakes and says it
            }
        }
    }
    // Step 5 for the k-th card played. Each time: collect what everyone gives, then apply it in that order.
    void scoreCard(Card& c, int k, bool first, bool firstFace, luarng::Seeds& seeds) {
        if (c.debuffed) { beat(Beat::Debuffed, false, k, 0), triggered = true; return; }
        int8_t from[2 * kMaxJokers + 1];
        const int times = 1 + retriggers(c, first, from);
        for (int t = 0; t < times; t++) {
            if (t) beat(Beat::Say, from[t - 1] >= 0, from[t - 1] >= 0 ? from[t - 1] : k, 0, k_again_ex);  // the retrigger note, at who gave it
            bool lucky = false;
            const Answer own = cardAnswer(c, lucky, seeds);
            Answer theirs[kMaxJokers];
            for (int i = 0; i < jokers.count; i++) theirs[i] = onCard(i, c, firstFace, lucky, seeds);
            apply(own, false, k);
            applyEdition(editionAnswer(c.edition), false, k);
            for (int i = 0; i < jokers.count; i++) {  // SE:571-760: the Joker and the card both shake, the text over the card
                const int from = last.beatCount;
                apply(theirs[i], true, i);
                for (int b = from; b < last.beatCount; b++) last.beats[b].alsoCard = int8_t(k);
            }
        }
    }

    // Every change to the hand's chips goes through here: the money-cap challenge caps each one, not the sum.
    void setChips(double v) { last.chips = chipsCapped && v > (money > 0 ? money : 0) ? (money > 0 ? money : 0) : v; }
    void setMult(double v) { last.mult = v; }
    static double whole(double v) { return v < 0x1p52 ? luarng::floor(v) : v; }  // from there up doubles are whole anyway

    void beat(Beat::Kind kind, bool joker, int index, double amount, const char* say = nullptr, bool held = false) {
        if (last.beatCount < HandResult::kMaxBeats)
            last.beats[last.beatCount++] = {kind, joker, uint8_t(index), 0, amount, last.chips, last.mult, say, held};
    }
    void applyEdition(const Answer& a, bool joker, int index) {
        const int from = last.beatCount;
        apply(a, joker, index);
        for (int b = from; b < last.beatCount; b++) last.beats[b].edition = true;
    }
    void apply(const Answer& a, bool joker, int index, bool held = false) {
        if (a.chips) setChips(last.chips + a.chips), beat(Beat::Chips, joker, index, a.chips, nullptr, held);
        if (a.mult) setMult(last.mult + a.mult), beat(Beat::Mult, joker, index, a.mult, nullptr, held);
        if (a.money) pending += a.money, beat(Beat::Money, joker, index, a.money, nullptr, held);
        if (a.xmult != 1) setMult(last.mult * a.xmult), beat(Beat::XMult, joker, index, a.xmult, nullptr, held);
        if (a.say) beat(Beat::Say, joker, index, 0, a.say);
    }
    // Step 7: what the i-th Joker gives on its own turn. About the hand in `last`; "contains" is last.hand.has(), the
    // exact type last.hand.type.
    Answer onTurn(int i, const uint8_t* ids, int n, luarng::Seeds& seeds) {
        Jokers::Resolved r = jokers.resolve(i);
        if (r.index < 0) return {};
        const Joker& j = jokers.list[r.index];
        const JokerDef& d = kJokerDefs[j.id];
        const HandState& type = handTypes.state[last.hand.type];
        const int funds = money + pending;
        auto when = [](bool yes, const Answer& a) { return yes ? a : Answer{}; };
        if (d.needs != kHandTypes) return when(last.hand.has(d.needs), d.main);
        auto gives = [&](bool yes, Set set, const char* source) {
            return Answer{.say = yes && giveItem(set, source, seeds) ? set == Set::Tarot ? k_plus_tarot : k_plus_spectral : nullptr};
        };
        switch (j.id) {
            case J_086: return {.mult = double(tarotsUsed)};
            case J_071: return gives(money <= J_071_extra, Set::Tarot, RK_2499);
            case J_066: return gives(last.hand.has(kStraightFlush), Set::Spectral, RK_2291);
            case J_059: {
                bool ace = false;
                for (int k = 0; k < n; k++) ace |= (last.scoring >> k & 1) && cards[ids[k]].rankOf() == kAce;
                return gives(ace && last.hand.has(kStraight), Set::Tarot, RK_2383);
            }
            case J_001: return {.mult = J_001_mult};
            case J_038: return {.mult = J_038_extra_mult};
            case J_061: return {.xmult = J_061_extra_Xmult};
            case J_136: return {.chips = J_136_extra_chip_mod};
            case J_016: return when(n <= J_016_extra_size, {.mult = J_016_extra_mult});
            case J_027: return {.mult = double(seeds.roll(RK_2018, 0, J_027_extra_max))};
            case J_023: return when(discards == 0, {.mult = J_023_extra_mult});
            case J_022: return {.chips = double(J_022_extra) * discards};
            case J_108: return when(hands == 0, {.xmult = J_108_extra});
            case J_062: return when(type.playedThisRound > 1, {.xmult = J_062_extra_Xmult});
            case J_025: return when((handsTotal - j.since) % (J_025_extra_every + 1) == J_025_extra_every, {.xmult = J_025_extra_Xmult});  // every (n+1)th hand since it came
            case J_048: return when(last.heldBlack, {.xmult = J_048_extra});
            case J_141: return when(last.enhanced >= 16, {.xmult = J_141_extra});
            case J_129: return when(triggered, {.money = J_129_extra});
            case J_034: return {.mult = double(J_034_extra) * jokers.count};
            case J_043: return {.mult = double(type.played)};
            case J_053: return {.chips = double(J_053_extra) * deckLeft};
            case J_093: return when(funds > 0, {.chips = double(J_093_extra) * funds});
            case J_145: return when(funds >= J_145_extra_dollars, {.mult = double(J_145_extra_mult) * (funds / J_145_extra_dollars)});
            case J_081: return when(deckSize < startSize, {.mult = double(J_081_extra) * (startSize - deckSize)});
            case J_089: return {.chips = double(J_089_extra) * last.stones};
            case J_032: return {.xmult = 1 + J_032_extra * last.steels};
            case J_017: return when(last.stencil > 1, {.xmult = double(last.stencil)});
            case J_114: return {.xmult = 1 + J_114_extra * skips};
            case J_122: return when(flowerPot(ids, n), {.xmult = J_122_extra});
            case J_128: return when(seeingDouble(ids, n), {.xmult = J_128_extra});
            case J_110: {
                int worth = 0;
                for (int k = 0; k < jokers.count; k++) if (k != r.index) worth += sellValue(jokers.list[k]);
                return {.mult = double(worth)};
            }
            default: return j.stored;
        }
    }
    // All four suits among the scoring cards. A card fills one: the first still missing that it matches. Wilds go last.
    bool flowerPot(const uint8_t* ids, int n) const {
        constexpr Suit order[4] = {kHearts, kDiamonds, kSpades, kClubs};
        int found = 0;
        for (bool wild : {false, true})
            for (int k = 0; k < n; k++) {
                const Card& c = cards[ids[k]];
                if (!(last.scoring >> k & 1) || (c.enhancement == Enhancement::Wild) != wild) continue;
                for (Suit s : order)
                    if (!(found >> s & 1) && c.isSuit(s, wild ? SuitCheck::Normal : SuitCheck::IgnoreDebuff, owned)) { found |= 1 << s; break; }
            }
        return found == 15;
    }
    // Clubs and another suit. Here a card marks every suit it matches, but a Wild still fills just one.
    bool seeingDouble(const uint8_t* ids, int n) const {
        constexpr Suit order[4] = {kClubs, kDiamonds, kSpades, kHearts};
        int found = 0;
        for (bool wild : {false, true})
            for (int k = 0; k < n; k++) {
                const Card& c = cards[ids[k]];
                if (!(last.scoring >> k & 1) || (c.enhancement == Enhancement::Wild) != wild) continue;
                for (Suit s : order)
                    if (!(found >> s & 1) && c.isSuit(s, SuitCheck::Normal, owned)) { found |= 1 << s; if (wild) break; }
            }
        return (found >> kClubs & 1) && found != 1 << kClubs;
    }
    void jokerTurn(int i, const uint8_t* ids, int n, luarng::Seeds& seeds) {
        const Joker& j = jokers.list[i];  // its own edition, even when it copies
        const Answer edition = j.debuffed ? Answer{} : editionAnswer(j.edition);
        if (edition.xmult == 1) applyEdition(edition, true, i);
        const Answer a = onTurn(i, ids, n, seeds);
        apply(a, true, i);
        if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && !a.chips && !a.mult && !a.money && a.xmult == 1 && !a.say) {
            const JokerId id = jokers.list[r.index].id;  // CL:3700, 3873, 3901, 3908: they still say "+0"
            if (id == J_124 || id == J_065 || id == J_049) beat(Beat::Chips, true, i, 0);
            else if (id == J_027) beat(Beat::Mult, true, i, 0);
        }
        for (int k = 0; k < jokers.count && kJokerSales[j.id].rarity == kUncommon; k++) {  // the per-Uncommon Joker; a debuffed Uncommon still counts
            Jokers::Resolved r = jokers.resolve(k);
            if (r.index >= 0 && jokers.list[r.index].id == J_092 && (apply({.xmult = J_092_extra}, true, k), true))
                last.beats[last.beatCount - 1].alsoJoker = int8_t(i);  // CL:3397: the Uncommon shakes too
        }
        if (edition.xmult != 1) applyEdition(edition, true, i);
    }

    // Step 3: the i-th Joker acts on the hand in `last` before its value is loaded. Only an owner grows or changes
    // cards; the Jokers that level up, pay for a hand type or duplicate a card also act through a copy.
    void before(int i, const uint8_t* ids, int n, luarng::Seeds& seeds) {
        Jokers::Resolved r = jokers.resolve(i);
        if (r.index < 0) return;
        Joker& j = jokers.list[r.index];
        const HandType type = last.hand.type;
        auto say = [&](const char* s, uint8_t kicks = 0, double value = 0) { beat(Beat::Say, true, i, value, s); if (last.beatCount) last.beats[last.beatCount - 1].kicks = kicks; };

        if (j.id == J_045 && seeds.chance(RK_2347, J_045_extra, luck)) {
            handTypes.addLevels(type, 1);
            setMult(handTypes.state[type].mult), setChips(handTypes.state[type].chips);
            beat(Beat::LevelUp, true, i, 1);
        }
        if (j.id == J_060 && type == j.wants) pending += J_060_extra_dollars, beat(Beat::Money, true, i, J_060_extra_dollars);
        if (j.id == J_051 && !handsPlayed && n == 1 && cardRoom()) {
            Card made = cards[ids[0]];
            made.age = jokers.made++;
            const int id = addCard(made);
            cards[id].debuffed = made.debuffed, last.added[last.addedCount++] = uint8_t(id);
            say(k_copied_ex);
            cardAdded();
        }
        if (r.copy) return;

        // Calls f on each scoring card.
        auto scoring = [&](auto f) { for (int k = 0; k < n; k++) if (last.scoring >> k & 1) f(cards[ids[k]], k); };
        switch (j.id) {
            case J_098: if (last.hand.has(kTwoPair)) j.stored.mult += J_098_extra, say(k_upgrade_ex); break;
            case J_065: if (n == 4) j.stored.chips += J_065_extra_chip_mod, say(k_upgrade_ex); break;
            case J_049: if (last.hand.has(kStraight)) j.stored.chips += J_049_extra_chip_mod, say(k_upgrade_ex); break;
            case J_058: j.stored.mult += J_058_extra_hand_add, say(v_a_mult, 0, J_058_extra_hand_add); break;  // CL:3563
            case J_044: {
                bool face = false;
                scoring([&](Card& c, int) { face |= c.isFace(owned); });
                if (face && j.stored.mult) say(k_reset);
                j.stored.mult = face ? 0 : j.stored.mult + 1;
                break;
            }
            case J_075: {
                bool grows = false;
                for (int t = 0; t < kHandTypes; t++)
                    grows |= t != type && handTypes.state[t].visible && handTypes.state[t].played >= handTypes.state[type].played;
                if (!grows && j.stored.xmult > 1) say(k_reset);
                j.stored.xmult = grows ? j.stored.xmult + J_075_extra : 1;
                break;
            }
            case J_068: {
                int eaten = 0;
                uint8_t kicks = 0;
                scoring([&](Card& c, int k) {
                    if (c.enhancement == Enhancement::None || c.debuffed || (last.vampired >> k & 1)) return;
                    setEnhancement(c, Enhancement::None);
                    last.vampired |= 1 << k, eaten++, kicks |= uint8_t(1 << k);
                });
                if (eaten) j.stored.xmult += J_068_extra * eaten, say(v_a_xmult, kicks, j.stored.xmult);  // CL:3465
                break;
            }
            case J_076: {
                uint8_t kicks = 0;
                scoring([&](Card& c, int k) { if (c.isFace(owned)) setEnhancement(c, Enhancement::Gold), kicks |= uint8_t(1 << k); });
                if (kicks) say(k_gold, kicks);  // CL:3443: each card shakes too
                break;
            }
            default: break;
        }
    }

    // Step 8: cards that leave the deck for good. They have scored in full; what grows from them counts from the next hand.
    void destroyCards(const uint8_t* ids, int n, luarng::Seeds& seeds) {
        int faces = 0, glasses = 0;
        for (int k = 0; k < n; k++) {
            Card& c = cards[ids[k]];
            if (!(last.scoring >> k & 1)) continue;
            bool gone = n == 1 && !handsPlayed && c.rankOf() == 6 && jokers.own(J_054);
            if (gone && giveItem(Set::Spectral, RK_2331, seeds)) {  // CL:2604: said at the Joker
                int at = -1;
                for (int i = 0; i < jokers.count && at < 0; i++) if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && jokers.list[r.index].id == J_054) at = i;
                beat(Beat::Say, at >= 0, at >= 0 ? at : k, 0, k_plus_spectral);
            }
            const bool glass = c.enhancement == Enhancement::Glass;
            if (glass && !c.debuffed && seeds.chance(RK_1722, EN_04_extra, luck)) gone = true;
            if (!gone) continue;
            faces += c.isFace(owned), glasses += glass;
            c.gone = true, deckSize--;
            beat(Beat::Say, false, k, 0, glass ? "Broken!" : "Destroyed!");
            last.destroyed |= 1 << k, last.destroyedAt[k] = uint8_t(last.beatCount);
        }
        for (int i = 0; i < jokers.count; i++) {
            Joker& j = jokers.list[i];
            const double grows = j.debuffed ? 0 : j.id == J_146 ? faces : j.id == J_120 ? J_120_extra * glasses : 0;
            if (grows) j.stored.xmult += grows, beat(Beat::Say, true, i, j.stored.xmult, v_a_xmult);  // CL:2623, 2647: the new value
        }
    }
    // Step 10: the Jokers that wear down per hand, after any hand, blocked ones too. Also takes out a per-discard one the held-card boss finished off.
    void wearOut() {
        constexpr const char* kUses[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
        for (int i = 0; i < jokers.count; i++) {
            Joker& j = jokers.list[i];
            const char* say = nullptr;
            if (j.id == J_050 && !j.debuffed) j.stored.chips -= J_050_extra_chip_mod, j.leaving = j.stored.chips <= 0, say = j.leaving ? k_melted_ex : kMinus5Chips;
            if (j.id == J_102 && !j.debuffed) j.leaving = --j.uses == 0, say = j.leaving ? k_drank_ex : kUses[j.uses];
            if (say) beat(Beat::Say, true, i, 0, say);
        }
        sweep();
    }

    // n cards joined the deck, between hands...
    void cardsJoined(int n) {
        for (int i = 0; i < jokers.count; i++)
            if (Joker& j = jokers.list[i]; j.id == J_070 && !j.debuffed) j.stored.xmult += J_070_extra * n, noteNum(jokerName(J_070), v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);
    }
    // ...and one while a hand scores: the duplicating Joker's.
    void cardAdded() {
        for (int i = 0; i < jokers.count; i++)
            if (Joker& j = jokers.list[i]; j.id == J_070 && !j.debuffed) j.stored.xmult += J_070_extra, beat(Beat::Say, true, i, j.stored.xmult, v_a_xmult);  // CL:2457
    }

    // Presses Play: ids in screen order, and the cards that stay in hand (after the held-card boss). The whole hand is worked out here, at once (docs/poker-hands.md,
    // phase 3); what the screen then shows is a replay of `last`.
    void playCards(const uint8_t* ids, int n, luarng::Seeds& seeds, const uint8_t* held = nullptr, int heldCount = 0) {
        hands--;  // before scoring: 0 means this is the round's last hand
        for (int i = 0; i < n; i++) {
            Card& c = cards[ids[i]];
            c.playedThisAnte = true, c.faceDown = c.forced = false;
        }
        if (facing(BL_25)) money -= n;

        // 1. What was played. Counted even if the boss then blocks it.
        last = {}, scoring = true;
        last.hand = detect(ids, n);
        HandState& type = handTypes.state[last.hand.type];
        last.blocked = !allowed(last.hand.type, n);  // asked before this play is counted
        type.played++, type.playedThisRound++, type.visible = true;
        for (int i = 0; i < n; i++)
            if (owned.splash || (last.hand.cards >> i & 1) || cards[ids[i]].isStone()) last.scoring |= 1 << i;
        for (int i = 0; i < idsUsed; i++) {
            if (cards[i].gone) continue;
            const Enhancement e = cards[i].enhancement;
            last.steels += e == Enhancement::Steel, last.stones += e == Enhancement::Stone, last.enhanced += e != Enhancement::None;
        }
        last.stencil = jokerSlots() - jokers.count;
        for (int i = 0; i < jokers.count; i++) last.stencil += jokers.list[i].id == J_017;

        // 2. A hand the boss doesn't allow skips to the total, with 0 x 0.
        triggered = last.blocked;
        if (facing(BL_18) && !last.blocked) mouthHand = last.hand.type;
        if (facing(BL_02) && type.level > 1) handTypes.addLevels(last.hand.type, -1), triggered = true;
        if (facing(BL_20) && last.hand.type == oxHand) money = 0, triggered = true;
        last.level = type.level;
        if (last.blocked) {
            for (int i = 0; i < jokers.count; i++)
                if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && jokers.list[r.index].id == J_129) apply({.money = J_129_extra}, true, i);
        } else {
            setMult(type.mult), setChips(type.chips);  // only what the screen shows during step 3
            last.baseChips = last.chips, last.baseMult = last.mult;
            // 3. Jokers that grow, level the hand up or change cards.
            for (int i = 0; i < jokers.count; i++) before(i, ids, n, seeds);
            // 4. The hand's own value, at the level it has now.
            last.level = type.level;
            setMult(type.mult);
            setChips(type.chips);
            if (facing(BL_11)) {
                double m = luarng::floor(last.mult * 0.5 + 0.5);
                setMult(m < 1 ? 1 : m), setChips(luarng::floor(last.chips * 0.5 + 0.5));
                triggered = true;
            }
            if (!last.beatCount) last.baseChips = last.chips, last.baseMult = last.mult;
            // 5. The scoring cards, left to right.
            int first = -1, firstFace = -1;
            for (int i = n - 1; i >= 0; i--)
                if (last.scoring >> i & 1) first = i, firstFace = cards[ids[i]].isFace(owned) ? i : firstFace;
            for (int i = 0; i < n; i++)
                if (last.scoring >> i & 1) scoreCard(cards[ids[i]], i, i == first, i == firstFace, seeds);
            scoreHeld(held, heldCount, seeds);  // 6.
            for (int k = 0; k < heldCount + last.addedCount; k++) {
                const Card& c = cards[k < heldCount ? held[k] : last.added[k - heldCount]];
                last.heldBlack &= c.isSuit(kSpades, SuitCheck::Flush, owned) || c.isSuit(kClubs, SuitCheck::Flush, owned);
            }
            for (int i = 0; i < jokers.count; i++) jokerTurn(i, ids, n, seeds);   // 7.
            for (int i = 0; i < itemCount; i++)
                if (redeemed(VO_12) && items[i].set == Set::Planet && kPlanetHands[items[i].id] == last.hand.type) apply({.xmult = VO_12_extra}, false, 255);
            // 8. The balancing deck, then destroyed cards.
            if (plasma) {
                const double half = whole((last.chips + last.mult) / 2);
                setMult(half), setChips(half);
                beat(Beat::Balanced, false, 255, 0);  // no card's
            }
            destroyCards(ids, n, seeds);
        }
        // 9. The total.
        last.total = whole(last.chips * last.mult);
        score += last.total;
        if (last.total > bestHand) bestHand = last.total;  // the best-hand high score
        // 10. Jokers that wear out. The screen keeps the ones from before until it gets there.
        last.totalAt = last.beatCount, last.jokers = jokers;
        wearOut();
        for (int i = 0; i < n && debuffPlayed; i++)
            if (last.scoring >> i & 1) cards[ids[i]].alwaysDebuffed = cards[ids[i]].debuffed = true;

        money += pending, pending = 0;
        scoring = false, asked();
        heartReady = true;
        handsTotal++, handsPlayed++;  // after scoring: 0 means this was the round's first hand
        cardsPlayed = uint16_t(cardsPlayed + n);
    }
    void useDiscard(luarng::Seeds& seeds, const uint8_t* ids = nullptr, int n = 0) { discarded(ids, n, seeds), discards--, discardsUsed++; if (const int cost = rule(kDiscardCost); cost > 0) money -= cost; }  // even into debt
    // What Jokers do on a discard, the held-card boss's included. Only owners change; the Joker that levels the first discard also acts through a copy.
    void discarded(const uint8_t* ids, int n, luarng::Seeds& seeds, bool hook = false) {
        noteCount = 0;
        cardsDiscarded = uint16_t(cardsDiscarded + n);
        for (int i = 0; i < jokers.count && n && !hook && !discardsUsed; i++)
            if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && jokers.list[r.index].id == J_144) {
                const HandType type = detect(ids, n).type;
                handTypes.addLevels(type, 1), note(jokerName(J_144), k_upgrade_ex, 0, i);  // CL:2749: the Joker first; the hand box shows the level (main.cpp showLevelUp)
            }
        for (int i = 0; i < jokers.count; i++) {  // pre_discard
            const Jokers::Resolved r = jokers.resolve(i);
            int faces = 0;
            for (int k = 0; k < n; k++) faces += cards[ids[k]].isFace(owned);
            if (r.index >= 0 && jokers.list[r.index].id == J_057 && faces >= J_057_extra_faces) money += J_057_extra_dollars, note(jokerName(J_057), nullptr, J_057_extra_dollars, i);
        }
        // CL discard_cards_from_highlighted: card by card, its seal and then every Joker, one note each
        for (int k = 0; k < n; k++) {
            Card& c = cards[ids[k]];
            if (c.seal == Seal::Purple && !c.debuffed && giveItem(Set::Tarot, RK_0102, seeds)) note(kSealNames[int(Seal::Purple)], k_plus_tarot);
            for (int i = 0; i < jokers.count; i++) {
                if (const Jokers::Resolved r = jokers.resolve(i); r.index >= 0 && jokers.list[r.index].id == J_083 && c.rankOf() == mailRank && !c.debuffed)
                    money += J_083_extra, note(jokerName(J_083), nullptr, J_083_extra, i);
                Joker& j = jokers.list[i];
                const char* name = jokerName(j.id);
                if (j.debuffed || j.leaving) continue;
                switch (j.id) {
                    case J_095:
                        if (n == 1 && !discardsUsed && !c.gone) {
                            c.gone = true, deckSize--, money += J_095_extra, note(name, nullptr, J_095_extra, i);
                            const bool face = c.isFace(owned), glass = c.enhancement == Enhancement::Glass;  // what destroyCards grows from
                            for (int g = 0; g < jokers.count; g++) {
                                Joker& o = jokers.list[g];
                                const double grows = o.debuffed ? 0 : o.id == J_146 ? face : o.id == J_120 ? J_120_extra * glass : 0;
                                if (grows) o.stored.xmult += grows, noteNum(jokerName(o.id), v_a_xmult, int(o.stored.xmult * 100 + 0.5), g);
                            }
                        }
                        break;
                    case J_103: if (c.isSuit(castleSuit, SuitCheck::Normal, owned)) j.stored.chips += J_103_extra_chip_mod, note(name, k_upgrade_ex, 0, i); break;
                    case J_130:
                        if (c.rankOf() == kJack && !c.debuffed) j.stored.xmult += J_130_extra, noteNum(name, v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);  // CL:2835
                        break;
                    case J_148:
                        if (--j.uses == 0) j.uses = J_148_extra_discards, j.stored.xmult += J_148_extra_xmult, noteNum(name, v_a_xmult, int(j.stored.xmult * 100 + 0.5), i);  // CL:2788
                        break;
                    case J_100:
                        if (j.stored.xmult - J_100_extra <= 1) j.leaving = true, note(name, k_eaten_ex, 0, i);
                        else j.stored.xmult -= J_100_extra, note(name, kMinusXMult, 0, i);
                        break;
                    default: break;
                }
            }
        }
        for (int i = 0; i < jokers.count; i++)  // CL: on the last card, after the other Jokers' turns on it
            if (Joker& j = jokers.list[i]; j.id == J_058 && !j.debuffed && j.stored.mult > 0) j.stored.mult -= J_058_extra_discard_sub, note(jokerName(J_058), kMinus1Mult, 0, i);
        if (!hook) sweep();  // a per-discard Joker the held-card boss finishes off still scores this hand; playCards takes it out
    }
    // The round is won: Jokers that change or may be lost, and Gold Cards still held. Before the Boss lets go of its debuffs.
    void endRound(const uint8_t* held, int n, luarng::Seeds& seeds) {
        noteCount = 0;
        int gold = 0, mimes = 0;
        bool anyExpired = false;
        for (int i = 0; i < jokers.count; i++) {
            if (Jokers::Resolved r = jokers.resolve(i); r.index >= 0) mimes += jokers.list[r.index].id == J_019;
            Joker& j = jokers.list[i];
            const char* name = jokerName(j.id);
            const int from = noteCount;
            const bool perishes = j.perishable && !j.expired;
            const bool expires = perishes && --j.rounds == 0;
            // state_events end_round: its own effect's note, then Rental's, then Perishable's (calculate_perishable)
            auto mark = [&] {
                if (j.rental) note(name, nullptr, -GAME_rental_rate);
                if (expires) note(name, k_disabled_ex);
                else if (perishes) noteNum(name, v_a_remaining, j.rounds * 100);
                for (int k = from; k < noteCount; k++) notes[k].joker = int8_t(i);  // for MainScene to show over it
            };
            if (j.rental) money -= GAME_rental_rate;
            if (expires) j.expired = true, anyExpired = true;
            if (j.debuffed) { mark(); continue; }
            j.debuffed = expires;
            if (j.id == J_107 && savedRound && j.leaving) note(name, k_saved_ex);  // CL:3047, then it goes
            switch (j.id) {
                case J_046: j.extra += J_046_extra, note(name, k_val_up); break;
                case J_079:
                    for (int k = 0; k < jokers.count; k++) jokers.list[k].extra++;
                    for (int k = 0; k < itemCount; k++) items[k].extra++;
                    note(name, k_val_up);
                    break;
                case J_060: pickWanted(j, j.wants, seeds), note(name, k_reset); break;  // CL:2975
                case J_074: if (blind == kBoss) j.stored.chips += J_074_extra_increase, note(name, k_upgrade_ex); break;
                case J_080: j.leaving = j.stored.chips <= 1, j.stored.chips -= !j.leaving, note(name, j.leaving ? k_eaten_ex : "-1"); break;
                case J_137: if (j.uses < J_137_extra) ++j.uses; if (j.uses < J_137_extra) noteNum(name, kUsesOfTwo, j.uses); else note(name, k_active_ex); break;  // CL:2934: every round
                case J_097: j.stored.mult -= J_097_extra, j.leaving = j.stored.mult <= 0, note(name, j.leaving ? k_eaten_ex : kMinus4Mult); break;
                case J_105: if (blind != kBoss) break; [[fallthrough]];
                case J_130: if (j.stored.xmult > 1) j.stored.xmult = 1, note(name, k_reset); break;
                case J_038: case J_061:
                    j.leaving = j.id == J_061 ? seeds.chance(RK_1378, J_061_extra_odds, luck) : seeds.chance(RK_1733, J_038_extra_odds, luck);
                    extinct |= j.leaving && j.id == J_038;
                    note(name, j.leaving ? k_extinct_ex : k_safe_ex);
                    break;
                default: break;
            }
            mark();
        }
        for (int k = 0; k < n; k++) {
            const Card& c = cards[held[k]];
            if (c.enhancement == Enhancement::Gold && !c.debuffed) gold += EN_07_h_dollars * (1 + (c.seal == Seal::Red) + mimes);
            for (int times = 0; times <= mimes && c.seal == Seal::Blue && !c.debuffed && itemRoom() && handsTotal; times++)
                gainItem(Set::Planet, planetOf(last.hand.type)), note(kSealNames[int(Seal::Blue)], k_plus_planet);
        }
        if (gold) money += gold, note(kEnhancementNames[int(Enhancement::Gold)], nullptr, gold);
        sweep();
        if (anyExpired) rulesChanged();  // card.lua:2279: set_debuff on the spot, so its rule stops now
    }

    // The current blind is beaten, with n cards still held; its Boss raises the ante. True if that won the run.
    bool defeat(luarng::Seeds& seeds, const uint8_t* held = nullptr, int n = 0) {
        const bool boss = blind == kBoss;
        endRound(held, n, seeds);
        states[blind] = BlindState::Defeated, gather();
        unusedDiscards += discards, juggle = 0;
        if (d6) d6 = false, recount();
        if (!boss) {
            if (rule(kFlippedCards) >= 0) for (Card& c : cards) c.faceDown = false;
            pickTargets(seeds);
            return false;
        }
        if (rule(kSetEternalAnte) == ante)  // Card:set_eternal (card.lua:506): not a Perishable one, nor one that can't be Eternal
            for (int i = 0; i < jokers.count; i++) jokers.list[i].eternal |= !jokers.list[i].perishable && kJokerSales[jokers.list[i].id].eternal;
        if (rule(kSetJokerSlotsAnte) == ante) slotsLost = jokerSlots();  // card_limit = 0: what is gained later still adds to it
        for (Card& c : cards) c.playedThisAnte = c.faceDown = c.forced = false, c.debuffed = c.alwaysDebuffed;
        for (int i = 0; i < jokers.count; i++) jokers.list[i].debuffed = jokers.list[i].expired, jokers.list[i].faceDown = false;
        jokersChanged();
        for (int t = kHighCard; t >= 0; t--)  // ties go to the better hand
            if (t == kHighCard || handTypes.state[t].played >= handTypes.state[oxHand].played) oxHand = HandType(t);
        const bool won = ante++ == kWinAnte;
        voucher = Voucher(rollAnteVoucher(seeds));
        pickTargets(seeds);  // on the new ante's streams
        return won;
    }
    // The Joker that prevents death: the round is lost, but with a quarter of the score the leftmost working one saves it. Then call defeat().
    bool saved() {
        for (int i = 0; i < jokers.count && score >= target() / 4; i++)
            if (Joker& j = jokers.list[i]; j.id == J_107 && !j.debuffed && !j.leaving) return j.leaving = savedRound = true;
        return false;
    }
    // The Joker that adds a sealed card, once the opening hand is drawn (no hand played, no discard used). Returns how many new card ids it
    // put in `made`, for MainScene to add to the hand; a refill calls it again for nothing.
    int firstDrawn(uint8_t* made, luarng::Seeds& seeds) {
        if (firstDrawDone || handsPlayed || discardsUsed) return 0;
        firstDrawDone = true;  // startBlind cleared the notes: theirs (the Joker that trades discards for hands...) still wait to be shown
        int n = 0;
        for (int i = 0; i < jokers.count; i++) {
            if (Jokers::Resolved r = jokers.resolve(i); r.index < 0 || jokers.list[r.index].id != J_112) continue;
            Card c;
            const int front = seeds.roll(RK_1385, 0, kDeckSize - 1);
            for (int id = 0; id < kDeckSize; id++) if (sortId(id) == front) c.suit = Suit(id / 13), c.rank = uint8_t(id % 13 + 2);
            const double x = seeds.roll(RK_1386);
            c.seal = x > 0.75 ? Seal::Red : x > 0.5 ? Seal::Blue : x > 0.25 ? Seal::Gold : Seal::Purple;
            c.age = jokers.made++;
            if (const int id = addCard(c); id >= 0) made[n++] = uint8_t(id), cardsJoined(1);  // CL:2463: no words, MainScene shakes it
        }
        return n;
    }
    // What the i-th Joker pays at cash out, one row each, left to right. Call before next(): it reads this round's discards.
    int jokerPay(int i) const { return jokers.list[i].debuffed ? 0 : pays(jokers.list[i]); }
    int pays(const Joker& j) const {
        int nines = 0;
        switch (j.id) {
            case J_090: return J_090_extra;
            case J_074: return int(j.stored.chips);
            case J_139:
                for (int k = 0; k < 16; k++) nines += planetsUsed >> k & 1;  // not a popcount: libgcc may not have it on the PS1
                return nines;
            case J_035: return !discardsUsed && discards > 0 ? J_035_extra * discards : 0;
            case J_073:
                for (int k = 0; k < idsUsed; k++) nines += !cards[k].gone && !cards[k].isStone() && cards[k].rank == 9;
                return nines;
            default: return 0;
        }
    }
    // The value its current-value line shows, owned or for sale, as the original's loc_vars work it out from the run
    // now. kind: 'X' for xmult, 'C' for chips, anything else mult; for those that only show what they have grown to.
    double now(const Joker& j, char kind) const {
        const int funds = money + pending;
        int n = 0;
        switch (j.id) {
            case J_017:
                n = jokerSlots() - jokers.count;
                for (int i = 0; i < jokers.count; i++) n += jokers.list[i].id == J_017;
                return n;
            case J_032: case J_089: case J_141:
                for (int i = 0; i < idsUsed; i++) {
                    const Enhancement e = cards[i].enhancement;
                    n += !cards[i].gone && (j.id == J_032 ? e == Enhancement::Steel : j.id == J_089 ? e == Enhancement::Stone : e != Enhancement::None);
                }
                return j.id == J_032 ? 1 + J_032_extra * n : j.id == J_089 ? J_089_extra * n : n;
            case J_034: return J_034_extra * jokers.count;
            case J_053: return J_053_extra * deckLeft;
            case J_073: case J_139: return pays(j);
            case J_081: return deckSize < startSize ? J_081_extra * (startSize - deckSize) : 0;
            case J_086: return tarotsUsed;
            case J_093: return funds > 0 ? J_093_extra * funds : 0;
            case J_145: return funds >= J_145_extra_dollars ? J_145_extra_mult * (funds / J_145_extra_dollars) : 0;
            case J_114: return 1 + J_114_extra * skips;
            case J_137: return j.uses;
            case J_110:
                for (int k = 0; k < jokers.count; k++) if (jokers.list[k].age != j.age) n += sellValue(jokers.list[k]);
                return n;
            default: return kind == 'X' ? j.stored.xmult : kind == 'C' ? j.stored.chips : j.stored.mult;
        }
    }
    // What all the Jokers sell for, up to the cap of the Tarot that pays it out.
    int temperance() const {
        int n = 0;
        for (int k = 0; k < jokers.count; k++) n += sellValue(jokers.list[k]);
        return n > TA_15_extra ? TA_15_extra : n;
    }
    // $1 per $5 held, up to $5 or what the two interest Vouchers allow, on the money from before this cash out; the Joker that
    // adds $1 more each. The deck that pays per hand earns none.
    int interestRate() const { return GAME_interest_amount + J_084_extra * jokers.working(J_084); }  // $ per $5
    int interestMost() const { return (redeemed(VO_22) ? VO_22_extra : redeemed(VO_21) ? VO_21_extra : GAME_interest_cap) / 5; }  // $5s that count
    int interest() const {
        if (deck == DK_04 || rule(kNoInterest) >= 0) return 0;
        const int most = interestMost();
        return interestRate() * (money < 0 ? 0 : money / 5 > most ? most : money / 5);
    }
    int investment() const {
        int n = 0;
        for (int i = 0; i < tagCount && blind == kBoss; i++) n += tags[i].id == TG_07;
        return TG_07_dollars * n;
    }
    bool noReward(int slot) const {  // no_blind_reward: the challenge's
        for (int i = 0; i < 3 && challenge < kChallengeCount; i++)
            if (const uint8_t* r = kChallengeDefs[challenge].rules[i]; r[0] == kNoReward || (r[0] == kNoRewardSpecific && r[1] == slot)) return true;
        return false;
    }
    int reward() const { return (blind == kSmall && stake >= 2) || noReward(blind) ? 0 : def().reward; }  // from the first stake up the first blind pays nothing
    int handsPay() const { return rule(kNoExtraHandMoney) >= 0 ? 0 : hands * (deck == DK_04 ? DK_04_extra_hand_bonus : 1); }
    int discardsPay() const { return deck == DK_04 ? discards * DK_04_extra_discard_bonus : 0; }
    // Pays, and after a Boss decides the next ante's Tags and Boss: before the shop, so the ante-lowering Voucher doesn't change them.
    void cashOut(luarng::Seeds& seeds) {
        shuffle(RK_1377, seeds);
        int pay = 0;
        for (int i = 0; i < jokers.count; i++) pay += jokerPay(i);
        money += (savedRound ? 0 : reward()) + handsPay() + discardsPay() + pay + interest() + investment();
        while (blind == kBoss && takeTag(TG_07)) {}
        if (blind == kBoss && deck == DK_13) gainTag({TG_18});  // after each Boss
        if (blind == kBoss) rollTags(seeds), rerolledBoss = false, pickBoss(seeds);
    }
    // On to the next blind's select screen, with fresh hands, discards and score.
    void next() {
        blind = (blind + 1) % kBlinds;
        if (blind == kSmall) {
            for (BlindState& s : states) s = BlindState::Upcoming;
        }
        states[blind] = BlindState::Select;
        bossDisabled = savedRound = false;
        hands = handsEach(), discards = discardsEach(), score = 0;
        handsPlayed = discardsUsed = 0, mouthHand = kHandTypes;
        for (HandState& h : handTypes.state) h.playedThisRound = 0;
    }
};

}  // namespace run

#include "shop.h"
