-- The game's own shop on scenarios from tools/compare_shop.py, which puts the first part of original.lua in front.
for _, f in ipairs{"save_run", "save_with_action", "alert_no_space", "stop_use", "discover_card"} do _G[f] = nop end
G.ROOM = setmetatable({T = {x = 0, y = 0, w = 99, h = 99}}, {__index = function() return Mock end})
for _, k in ipairs{"j_juggler", "j_merry_andy", "j_drunkard"} do G.P_CENTERS[k].config.h_size, G.P_CENTERS[k].config.d_size = 0, 0 end  -- not in ours yet
for _, k in ipairs{"j_turtle_bean", "j_troubadour"} do G.P_CENTERS[k].config.extra.h_size = 0 end
function draw_card(from, to, _, _, _, card)
    G.E_MANAGER:add_event{func = function()
        local c = card or from.cards[from == G.deck and #from.cards or 1]
        if not c or c.REMOVED then return true end
        if c.area then c.area:remove_card(c) end
        to:emplace(c)
        return true
    end}
end
-- A pack's cards are made 1.3 s after it opens, so after what Jokers queued meanwhile (the Joker that makes a Tarot when a pack opens).
local add = G.E_MANAGER.add_event
function G.E_MANAGER:add_event(e)
    local f, waits = e.func, e.blocking == false and type(e.delay) == "number" and e.delay > 1.2 and 3 or 0
    if waits > 0 then e.func = function() waits = waits - 1 if waits > 0 then add(self, e) else return f() end end end
    add(self, e)
end
local SHORT, n = {Hearts = "H", Clubs = "C", Diamonds = "D", Spades = "S"}, function(v) return string.format("%.17g", v) end
local RANKS = {["10"] = "T", Jack = "J", Queen = "Q", King = "K", Ace = "A"}
local function ed(c) local e = c.edition return e and (e.foil and "f" or e.holo and "h" or e.polychrome and "p" or e.negative and "n") or "" end
local function show(c)
    local a = c.ability
    if a.set == "Default" or a.set == "Enhanced" then
        return (RANKS[c.base.value] or c.base.value) .. SHORT[c.base.suit] .. (a.set == "Enhanced" and a.name:sub(1, 2) or "") .. ":" .. ed(c) .. ":" .. (c.seal or "") .. ":" .. (a.perma_bonus or 0)
    end
    return a.name:gsub(" ", "_") .. ":" .. ed(c) .. (a.eternal and "E" or "") .. (a.perishable and "P" or "") .. (a.rental and "R" or "")
end
local function list(cards, extra)
    local t = {}
    for i, c in ipairs(cards) do t[i] = show(c) .. (extra and ":" .. extra(c) or "") end
    return table.concat(t, ",")
end
local function price(c) return c.cost .. "" end
local function worth(c) return c.sell_cost .. "" end
local out = io.open("original.txt", "w")
local function report(tag)
    local g, r = G.GAME, G.GAME.current_round
    local xs = {}
    for i, j in ipairs(G.jokers.cards) do
        local key = j.config.center.key
        local v = ({j_hologram = 1, j_constellation = 1, j_campfire = 1, j_caino = 1, j_glass = 1})[key]
        xs[i] = v and n(key == "j_caino" and j.ability.caino_xmult or j.ability.x_mult) or ({j_flash = 1, j_red_card = 1})[key] and n(j.ability.mult) or "-"
    end
    local all, ks, hs = {}, {}, {}
    for _, c in ipairs(G.playing_cards) do all[#all + 1] = c end
    table.sort(all, function(a, b) return a.sort_id < b.sort_id end)
    for k, v in pairs(g.pseudorandom) do if k ~= "seed" and k ~= "hashed_seed" then ks[#ks + 1] = k .. ":" .. n(v) end end
    table.sort(ks)
    for _, h in ipairs(G.handlist) do hs[#hs + 1] = g.hands[h].level end
    out:write(tag, " money=", g.dollars, " ante=", g.round_resets.ante, " reroll=", r.reroll_cost, " size=", G.hand.config.card_limit, " slots=", G.jokers.config.card_limit, "/", G.consumeables.config.card_limit,
        " choices=", G.pack_cards and g.pack_choices or 0, " shelf=", list(G.shop_jokers.cards, price), " vouchers=", list(G.shop_vouchers.cards), " packs=", list(G.shop_booster.cards, price),
        " offers=", G.pack_cards and list(G.pack_cards.cards) or "", " items=", list(G.consumeables.cards, worth), " jokers=", list(G.jokers.cards, worth), " grown=", table.concat(xs, ","),
        " levels=", table.concat(hs, ","), " hand=", list(G.hand.cards), " cards=", list(all), " pile=", list(G.deck.cards), " rolls=", table.concat(ks, ","), "\n")
end
local function ready()
    for _, a in ipairs{G.jokers, G.consumeables, G.shop_jokers, G.pack_cards or {cards = {}}} do for _, c in ipairs(a.cards) do c:update(0) end end
end
local function new(center) return Card(0, 0, 1, 1, G.P_CARDS.empty, center, {}) end
local function open_shop()
    -- the game's own Game:update_shop, with its screen parts stubbed: the shelves are our areas
    local box = {alignment = {offset = {}}, T = {y = 0}, VT = {y = 0}, get_UIE_by_ID = function() return Mock end}
    G.UIDEF = G.UIDEF or {}
    local keep = {G.UIDEF.shop, UIBox, stop_use, ease_background_colour_blind, create_shop_card_ui, save_run}
    G.UIDEF.shop, UIBox = function() return Mock end, function() return box end
    stop_use, ease_background_colour_blind, create_shop_card_ui, save_run = function() end, function() end, function() end, function() end
    G.GAME.current_round.used_packs = {}  -- each opening here is a new round's shop
    G.shop, G.STATE, G.STATE_COMPLETE = nil, G.STATES.SHOP, false
    G:update_shop(0)
    settle()
    G.UIDEF.shop, UIBox, stop_use, ease_background_colour_blind, create_shop_card_ui, save_run = unpack(keep)
    G.shop = Mock
end
local function clear(area) for i = #area.cards, 1, -1 do area.cards[i]:remove() end end
local function close_pack() clear(G.pack_cards) G.pack_cards, G.booster_pack = nil, nil G.STATE = G.STATES.SHOP end
G.SPEEDFACTOR = 1
local lines = io.lines("shop.txt")
collectgarbage("setpause", 400)
for line in lines do
    local w = {}
    for x in line:gmatch("%S+") do w[#w + 1] = x end
    queue = {}
    for _, l in pairs(G.I) do for i = #l, 1, -1 do l[i] = nil end end
    G.sort_id, G.playing_card = 0, 0
    G.GAME = G:init_game_object()
    local g, r = G.GAME, G.GAME.current_round
    g.pseudorandom = {seed = w[2], hashed_seed = pseudohash(w[2])}
    g.selected_back = Back(G.P_CENTERS.b_red)
    g.blind = Blind(0, 0, 2, 1) g.blind.config.blind = {}
    g.tags = {}
    G.hand, G.play, G.deck, G.discard, G.jokers, G.consumeables = Area(8), Area(5), Area(99), Area(500), Area(5), Area(2)
    function G.deck:emplace(c) table.insert(self.cards, 1, c) c.area = self end
    G.shop_jokers, G.shop_vouchers, G.shop_booster, G.pack_cards = nil, nil, nil, nil
    g.round_resets.reroll_cost = 5
    G.playing_cards = {}
    g.round_resets.ante, g.dollars = tonumber(w[3]), tonumber(w[5])
    local stake = tonumber(w[4])
    g.modifiers.enable_eternals_in_shop, g.modifiers.enable_perishables_in_shop, g.modifiers.enable_rentals_in_shop = stake >= 4, stake >= 7, stake >= 8
    local keys = {}
    for k in pairs(G.P_CARDS) do if k ~= "empty" then keys[#keys + 1] = k end end
    table.sort(keys)
    for _, k in ipairs(keys) do
        G.playing_card = G.playing_card + 1
        local c = Card(0, 0, 1, 1, G.P_CARDS[k], G.P_CENTERS.c_base, {playing_card = G.playing_card})
        G.playing_cards[#G.playing_cards + 1] = c
        G.deck:emplace(c)
    end
    for k in w[6]:gmatch("[^,]+") do
        if k ~= "-" then g.used_vouchers[k] = true Card.apply_to_run(new(G.P_CENTERS[k]), G.P_CENTERS[k]) settle() end
    end
    g.round_resets.ante = tonumber(w[3])
    for k in w[7]:gmatch("[^,]+") do if k ~= "-" then local j = new(G.P_CENTERS[k]) j:add_to_deck() G.jokers:emplace(j) end end
    for i, h in ipairs(G.handlist) do g.hands[h].played = tonumber(w[8]:sub(i, i)) if g.hands[h].played > 0 then g.hands[h].visible = true end end
    settle()
    calculate_reroll_cost(true)
    r.voucher = get_next_voucher_key()
    local sorted = {}
    for _, c in ipairs(G.playing_cards) do sorted[#sorted + 1] = c end
    pseudoshuffle(sorted, pseudoseed("cashout" .. g.round_resets.ante))
    G.deck.cards = sorted
    for k in w[9]:gmatch("[^,]+") do if k ~= "-" then g.tags[#g.tags + 1] = Tag(k) end end
    G.shop_jokers, G.shop_vouchers, G.shop_booster = Area(9), Area(9), Area(9)
    open_shop()
    ready()
    report(w[1] .. ".0")
    for s = 10, #w do
        local what, args = w[s]:sub(1, 1), {}
        for a in w[s]:sub(2):gmatch("%d+") do args[#args + 1] = tonumber(a) end
        local open = G.pack_cards ~= nil
        local picks = {}
        for i = 2, #args do local c = G.hand.cards[args[i]] if c then picks[#picks + 1] = c end end
        table.sort(picks, function(a, b) return a.T.x < b.T.x end)
        G.hand.highlighted = picks
        local function pays(c) return not (c.cost > g.dollars - g.bankrupt_at and c.cost > 0) end
        local function usable(c) return c:can_use_consumeable(nil, true) and not (c.config.center.key == "c_ankh" and #G.jokers.cards >= G.jokers.config.card_limit) end
        local function ask(c, id) return {config = {ref_table = c, id = id}, UIBox = Mock} end
        local done
        if what == "R" and not open and not (g.dollars - g.bankrupt_at - r.reroll_cost < 0 and r.reroll_cost ~= 0) then G.FUNCS.reroll_shop()
        elseif (what == "B" or what == "U") and not open then
            local c = G.shop_jokers.cards[args[1]]
            if c and pays(c) then
                if what == "B" then G.FUNCS.buy_from_shop(ask(c))
                elseif c.ability.consumeable and usable(c) then G.FUNCS.buy_from_shop(ask(c, "buy_and_use")) end
            end
        elseif what == "V" and not open then
            local c = G.shop_vouchers.cards[args[1]]
            if c and pays(c) then G.FUNCS.use_card(ask(c)) end
        elseif what == "K" and not open then
            local c = G.shop_booster.cards[args[1]]
            if c and pays(c) then
                G.pack_cards = Area(9)
                G.pack_cards.VT, G.booster_pack = {y = 0}, Mock
                local kind = c.config.center.key
                G.FUNCS.use_card(ask(c))
                settle()
                if kind:find("^p_arcana") or kind:find("^p_spectral") then for i = 1, math.min(#G.deck.cards, G.hand.config.card_limit) do draw_card(G.deck, G.hand) end end
            end
        elseif what == "T" and open then
            local c = G.pack_cards.cards[args[1]]
            local a = c and c.ability
            if c and ((a.consumeable and usable(c)) or a.set == "Default" or a.set == "Enhanced" or
                (a.set == "Joker" and (#G.jokers.cards < G.jokers.config.card_limit or (c.edition and c.edition.negative)))) then
                done = g.pack_choices <= 1
                G.FUNCS.use_card(ask(c))
            end
        elseif what == "X" and open then G.FUNCS.skip_booster() done = true
        elseif what == "S" then
            local c = G.jokers.cards[args[1]]
            if c and not c.ability.eternal and not ({j_diet_cola = 1, j_invisible = 1, j_luchador = 1})[c.config.center.key] then G.FUNCS.sell_card(ask(c)) end
        elseif what == "C" then
            local c = G.consumeables.cards[args[1]]
            if c then G.FUNCS.sell_card(ask(c)) end
        elseif what == "I" then
            local c = G.consumeables.cards[args[1]]
            if c and usable(c) then G.FUNCS.use_card(ask(c)) end
        elseif what == "L" and not open then
            for i = 1, #G.jokers.cards do G.jokers.cards[i]:calculate_joker({ending_shop = true}) end
            settle()
            clear(G.shop_jokers) clear(G.shop_vouchers) clear(G.shop_booster)
            r.reroll_cost_increase, r.free_rerolls, g.shop_free, g.shop_d6ed, g.round_resets.temp_reroll_cost = 0, #find_joker(G.P_CENTERS.j_chaos.name), nil, nil, nil
            calculate_reroll_cost(true)
            open_shop()
        end
        settle()
        if done then close_pack() end
        for i = #g.tags, 1, -1 do if g.tags[i].triggered then table.remove(g.tags, i) end end
        ready()
        report(w[1] .. "." .. (s - 9) .. what)
    end
end
out:close()
