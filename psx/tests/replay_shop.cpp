// Plays the scenarios of tools/compare_shop.py by our rules; tools/original_shop.lua does the same with the game's own.
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "../run.h"
using namespace run;
using std::string;

static luarng::Seeds seeds;
static string num(double v) { char b[40]; snprintf(b, sizeof b, "%.17g", v); return b; }
static string under(string s) { std::replace(s.begin(), s.end(), ' ', '_'); return s; }
static const char* kEd[] = {"", "f", "h", "p", "n"};
static string show(const Card& c) {
    static const char* suits = "HCDS";
    return string(1, "23456789TJQKA"[c.rank - 2]) + suits[c.suit] + string(kEnhancementNames[int(c.enhancement)]).substr(0, 2) + ":" + kEd[int(c.edition)] + ":" + string(kSealNames[int(c.seal)]).substr(0, string(kSealNames[int(c.seal)]).find(' '))  /* the game's seal key: its name's first word */ + ":" + num(c.permanentChips);
}
static string show(const Joker& j) {
    const string name = kJokerGameNames[kJokerSales[j.id].order - 1];
    return under(name) + ":" + kEd[int(j.edition)] + (j.eternal ? "E" : "") + (j.perishable ? "P" : "") + (j.rental ? "R" : "");
}
static string show(const Offer& o) { return o.set == Set::Card ? show(o.card) : o.set == Set::Joker ? show(o.joker) : under(itemName(o.set, o.id)) + ":"; }
template <class F> static string list(int n, F f) { string s; for (int i = 0; i < n; i++) s += (i ? "," : "") + string(f(i)); return s; }
static std::vector<int> ints(string s) { for (char& c : s) if (!isdigit(c)) c = ' '; std::istringstream in(s); std::vector<int> v; for (int x; in >> x;) v.push_back(x); return v; }

static uint8_t hand[kMaxHand];
static int held = 0;
static void report(const string& tag, const Run& r) {
    std::vector<int> all;
    for (int i = 0; i < r.idsUsed; i++) if (!r.cards[i].gone) all.push_back(i);
    std::sort(all.begin(), all.end(), [&](int a, int b) { return r.cards[a].age < r.cards[b].age; });
    std::vector<string> rolls;
    for (int i = 0; i < seeds.count; i++) rolls.push_back(string(seeds.keys[i].name) + ":" + num(seeds.keys[i].v));
    std::sort(rolls.begin(), rolls.end());
    string packs;
    for (int i = 0; i < 2; i++)
        if (r.packs[i] < kPacks) packs += (packs.empty() ? "" : ",") + under(kPackNames[int(packDef(r.packs[i]).kind) * 3 + packDef(r.packs[i]).size]) + "::" + num(r.packCost(i));
    std::cout << tag << " money=" << r.money << " ante=" << r.ante << " reroll=" << r.rerollCost << " size=" << r.handSize() << " slots=" << r.jokerSlots() << "/" << r.itemSlots() << " choices=" << r.choices
              << " shelf=" << list(r.shelfCount, [&](int i) { return show(r.shelf[i]) + ":" + num(r.cost(r.shelf[i])); }) << " vouchers=" << list(r.voucherCount, [&](int i) { return under(kVoucherNames[r.vouchers[i]]) + ":"; })
              << " packs=" << packs << " offers=" << list(r.offerCount, [&](int i) { return show(r.offers[i]); })
              << " items=" << list(r.itemCount, [&](int i) { const Consumable& c = r.items[i]; return under(itemName(c.set, c.id)) + ":" + (c.negative ? "n" : "") + ":" + num(r.sellValue(c)); })
              << " jokers=" << list(r.jokers.count, [&](int i) { return show(r.jokers.list[i]) + ":" + num(r.sellValue(r.jokers.list[i])); })
              << " grown=" << list(r.jokers.count, [&](int i) {
                     const Joker& j = r.jokers.list[i];
                     return j.id == J_096 || j.id == J_063 ? num(j.stored.mult) : j.id == J_070 || j.id == J_055 || j.id == J_105 || j.id == J_146 || j.id == J_120 ? num(j.stored.xmult) : string("-"); })
              << " levels=" << list(kHandTypes, [&](int i) { return num(r.handTypes.state[i].level); }) << " hand=" << list(held, [&](int i) { return show(r.cards[hand[i]]); })
              << " cards=" << list(int(all.size()), [&](int i) { return show(r.cards[all[i]]); }) << " pile=" << list(r.deckLeft, [&](int i) { return show(r.cards[r.pile[i]]); })
              << " rolls=" << list(int(rolls.size()), [&](int i) { return rolls[i]; }) << "\n";
}

int main() {
    for (string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        string no, seed, vouchers, jokers, played, tags;
        Run r;
        in >> no >> seed >> r.ante >> r.stake >> r.money >> vouchers >> jokers >> played >> tags;
        seeds.set(seed.c_str()), held = 0;
        for (int v : ints(vouchers)) r.bought |= 1u << v;
        for (int order : ints(jokers)) for (int i = 0; i < kJokerIds; i++) if (kJokerSales[i].order == order) r.gain(JokerId(i), seeds);
        for (int t = 0; t < kHandTypes; t++) r.handTypes.state[t].played = played[t] - '0', r.handTypes.state[t].visible |= played[t] > '0';
        r.recount();
        r.voucher = Voucher(r.rollAnteVoucher(seeds));
        r.shuffle(RK_1377, seeds);
        for (int t : ints(tags)) r.tags[r.tagCount++] = {Tag(t)};
        r.openShop(seeds);
        report(no + ".0", r);
        int step = 0;
        for (string act; in >> act;) {
            const std::vector<int> args = ints(act.substr(1));
            const int at = args.empty() ? 0 : args[0] - 1;
            std::vector<uint8_t> picked;
            for (int i = 0; i < held && !args.empty(); i++) if (std::find(args.begin() + 1, args.end(), i + 1) != args.end()) picked.push_back(hand[i]);
            const bool open = r.pack != Run::kNoPack;
            bool done = false;
            switch (act[0]) {
                case 'R': if (!open) r.reroll(seeds); break;
                case 'B': if (!open) r.buy(at, seeds); break;
                case 'U': if (!open) r.buy(at, seeds, true); break;
                case 'V': if (!open) r.redeem(at, seeds); break;
                case 'K': {
                    int slot = at;  // the list closes up once one is opened
                    if (r.packs[0] == Run::kNoPack) slot++;
                    if (open || slot > 1 || !r.openPack(slot, seeds)) break;
                    const PackKind kind = packDef(r.pack).kind;
                    if (kind == PackKind::Arcana || kind == PackKind::Spectral) for (int n = r.drawCount(0); n > 0; n--) hand[held++] = r.pile[--r.deckLeft];
                    break;
                }
                case 'T': if (open && r.takeOffer(at, hand, held, picked.data(), int(picked.size()), seeds)) done = !r.choices; break;
                case 'X': if (open) r.closePack(true, hand, held), held = 0; break;
                case 'S': if (at < r.jokers.count && r.jokers.list[at].id != J_094 && r.jokers.list[at].id != J_137 && r.jokers.list[at].id != J_077) r.sellJoker(at); break;
                case 'C': r.sellItem(at); break;
                case 'I': r.useItem(at, hand, held, picked.data(), int(picked.size()), seeds); break;
                case 'L': if (!open) { r.leaveShop(seeds); r.d6 = false, r.rerollUp = 0, r.freeRerolls = r.jokers.working(J_030), r.recount(), r.openShop(seeds); } break;
            }
            if (done) r.closePack(false, hand, held), held = 0;
            report(no + "." + std::to_string(++step) + act[0], r);
        }
    }
}
