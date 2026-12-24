// Runs the scenarios of tools/compare.py by our rules; tools/original.lua does the same with the game's own.
// Both print one line of state after each step, in the same words.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
#include "../run.h"
using namespace run;

static luarng::Seeds seeds;
static std::string line;
static bool next() {
    static char buf[1 << 14];
    if (!fgets(buf, sizeof buf, stdin)) return false;
    line = buf;
    return true;
}
static std::vector<int> ints() {
    next();
    std::istringstream in(line);
    std::vector<int> v;
    for (double d; in >> d;) v.push_back(int(d));
    return v;
}
static std::string num(double v) { char b[40]; snprintf(b, sizeof b, "%.17g", v); return b; }
static int idAt(int place) {  // the id of the place-th card made
    for (int id = 0; id < kDeckSize; id++) if (sortId(id) == place) return id;
    return place;
}
enum Grows { None, Mult, Chips, XMult };
static Grows grows(JokerId id) {
    switch (id) {
        case J_098: case J_058: case J_044: case J_021: case J_097: case J_096: case J_063: return Mult;
        case J_065: case J_049: case J_124: case J_050: case J_103: return Chips;
        case J_075: case J_068: case J_091: case J_146: case J_120: case J_130: case J_100: case J_148:
        case J_070: case J_064: case J_055: case J_105: return XMult;
        default: return None;
    }
}

static void report(const std::string& tag, const Run& r, const std::vector<uint8_t>& hand, int type, double chips, double mult) {
    static const char* suits = "HCDS";
    printf("%s type=%d chips=%s mult=%s", tag.c_str(), type, num(chips).c_str(), num(mult).c_str());
    printf(" score=%s money=%d hands=%d discards=%d deck=%d size=%d ante=%d", num(r.score).c_str(), r.money, r.hands, r.discards, r.deckSize, r.handSize(), r.ante);
    printf(" targets=%c%c%c%d jokers=", suits[r.ancientSuit], suits[r.castleSuit], suits[r.idolSuit], r.idolRank - 1);
    for (int i = 0; i < r.jokers.count; i++) {
        const Joker& j = r.jokers.list[i];
        std::string name = kJokerGameNames[kJokerSales[j.id].order - 1];
        std::replace(name.begin(), name.end(), ' ', '_');
        const Grows g = grows(j.id);
        printf("%s%s:%s:%d:%s:%d", i ? "," : "", name.c_str(), num(g == Mult ? j.stored.mult : g == Chips ? j.stored.chips : g == XMult ? j.stored.xmult : 0).c_str(),
               j.id == J_102 || j.id == J_148 ? j.uses : 0, j.debuffed ? "d" : "", r.sellValue(j));
    }
    printf(" levels=");
    for (int t = 0; t < kHandTypes; t++) {
        const HandState& h = r.handTypes.state[t];
        printf("%s%d:%s:%s:%d:%d%s", t ? "," : "", h.level, num(h.chips).c_str(), num(h.mult).c_str(), h.played, h.playedThisRound, h.visible ? "v" : "");
    }
    printf(" cards=");
    int place[kMaxCards], n = 0;
    for (int at = 0; at < r.idsUsed; at++) {
        const int id = idAt(at);
        const Card& c = r.cards[id];
        if (c.gone) continue;
        place[id] = ++n;
        printf("%s%d/%c%d.%d.%d%s", n > 1 ? "," : "", n, suits[c.suit], c.rank - 1, int(c.enhancement), c.permanentChips, c.debuffed ? "d" : "");
    }
    printf(" hand=");
    for (uint8_t id : hand) printf("%d/", place[id]);
    std::vector<std::string> rolls;
    for (int i = 0; i < seeds.count; i++) if (strncmp(seeds.keys[i].name, RK_0994, 7))  // the next ante's: compare_shop.py
        rolls.push_back(std::string(seeds.keys[i].name) + ":" + num(seeds.keys[i].v));
    std::sort(rolls.begin(), rolls.end());
    printf(" items=");
    for (int i = 0; i < r.itemCount; i++) {
        std::string name = itemName(r.items[i].set, r.items[i].id);
        std::replace(name.begin(), name.end(), ' ', '_');
        printf("%s%s", i ? "," : "", name.c_str());
    }
    printf(" rolls=");
    for (size_t i = 0; i < rolls.size(); i++) printf("%s%s", i ? "," : "", rolls[i].c_str());
    printf("\n");
}

int main() {
    for (int i = 0; i < 3; i++) next();  // the names, for the Lua side
    while (next()) {
        char no[16], seed[9];
        int h[17] = {};
        sscanf(line.c_str(), "R %15s %8s %d %d %d %d %d %d %d %d %d %d %d %d %d", no, seed, h + 4, h + 5, h + 6, h + 7, h + 8, h + 9, h + 10, h + 11,
               h + 12, h + 13, h + 14, h + 15, h + 16);
        Run r;
        r.ante = h[4], r.money = h[6], r.skips = h[9], r.handsTotal = h[10], r.plasma = h[11];
        r.blind = h[5] < 2 ? h[5] : kBoss;
        if (r.blind == kBoss) r.boss = BlindId(h[5]);
        r.ancientSuit = Suit(h[12]), r.castleSuit = Suit(h[13]), r.idolSuit = Suit(h[14]), r.idolRank = uint8_t(h[15]), r.oxHand = HandType(h[16]);
        std::vector<int> w = ints();
        for (int t = 0; t < kHandTypes; t++) {
            HandState& s = r.handTypes.state[t];
            r.handTypes.addLevels(HandType(t), w[t * 2] - 1), s.played = w[t * 2 + 1], s.visible |= s.played > 0;
        }
        w = ints();
        r.deckSize = int(w.size()) / 7, r.idsUsed = std::max(kDeckSize, r.deckSize); r.jokers.made = uint16_t(r.idsUsed);
        for (int at = 0; at < r.idsUsed; at++) {
            Card& c = r.cards[idAt(at)];
            c = Card(), c.age = uint16_t(at), c.gone = at >= r.deckSize;
            if (c.gone) continue;
            const int* v = &w[at * 7];
            c.rank = uint8_t(v[0]), c.suit = Suit(v[1]), c.enhancement = Enhancement(v[2]), c.edition = Edition(v[3]), c.seal = Seal(v[4]);
            c.permanentChips = v[5], c.playedThisAnte = v[6];
        }
        next();
        std::istringstream in(line);
        double v[6];
        while (in >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5]) {
            r.jokers.add(JokerId(int(v[0])));
            r.exists[int(Set::Joker)][int(v[0])] = true;
            Joker& j = r.jokers.list[r.jokers.count - 1];
            const Grows g = grows(j.id);
            j.edition = Edition(int(v[1])), j.uses = uint8_t(v[3]), j.since = int(v[4]), j.wants = HandType(int(v[5]));
            (g == Mult ? j.stored.mult : g == Chips ? j.stored.chips : g == XMult ? j.stored.xmult : v[2]) = v[2];
        }
        r.jokersChanged();
        seeds.set(seed);
        r.play(seeds);
        w = ints();
        std::vector<uint8_t> hand;
        for (size_t i = 4; i < w.size(); i++) hand.push_back(uint8_t(idAt(w[i] - 1)));
        r.deckLeft = r.deckSize - int(hand.size());
        r.hands = w[0], r.discards = w[1], r.handsPlayed = w[2], r.discardsUsed = w[3];
        const bool heart = r.facing(BL_07);
        int type = r.handsTotal ? int(kHighCard) : -1;
        double chips = 0, mult = 0;
        if (heart) r.drawn(hand.data(), int(hand.size()), seeds);
        report(std::string(no) + ".0", r, hand, type, chips, mult);
        for (int step = 1; step <= h[7]; step++) {
            next();
            std::istringstream act(line);
            char what;
            act >> what;
            bool picked[64] = {};
            for (int p; act >> p;) picked[p - 1] = true;
            std::vector<uint8_t> out, keep;
            for (size_t i = 0; i < hand.size(); i++) (picked[i] ? out : keep).push_back(hand[i]);
            if (what == 'P' && !out.empty()) {
                hand = keep, hand.resize(keep.size() + kMaxJokers);
                int n = r.hook(hand.data(), int(keep.size()), seeds);
                r.playCards(out.data(), int(out.size()), seeds, hand.data(), n);
                for (int i = 0; i < r.last.addedCount; i++) hand[n++] = r.last.added[i];
                hand.resize(n);
                type = r.last.hand.type, chips = r.last.chips, mult = r.last.mult;
            } else if (what == 'D' && !out.empty()) {
                hand = keep, r.useDiscard(seeds, out.data(), int(out.size()));
            } else if (what == 'E') {
                r.score = r.target();
                r.defeat(seeds, hand.data(), int(hand.size()));
            }
            if (what != 'E' && heart) r.drawn(hand.data(), int(hand.size()), seeds);
            report(std::string(no) + "." + std::to_string(step) + what, r, hand, type, chips, mult);
        }
    }
}
