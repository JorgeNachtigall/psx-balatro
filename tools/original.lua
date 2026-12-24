-- The game's own rules, from balatro-src/, run on scenarios from tools/compare.py. No drawing or sound: that is
-- stubbed here, and queued events run in order once each action is done. Runs in PCSX-Redux's LuaJIT, in build/compare.
local SRC = "../../balatro-src/"

-- Stands for anything only the screen needs: any field, call or sum of it is itself again.
Mock = setmetatable({}, {__newindex = function() end, __len = function() return 0 end})
local mt = getmetatable(Mock)
for _, op in ipairs{"__index", "__call", "__add", "__sub", "__mul", "__div", "__unm", "__concat"} do mt[op] = function() return Mock end end
mt.__lt = function() return false end
mt.__le = mt.__lt
local function nop() end

love = {system = {getOS = function() return "none" end}, graphics = Mock, timer = Mock, filesystem = Mock, mouse = Mock, window = Mock}
dofile(SRC .. "engine/object.lua")
Node = Object:extend()
Moveable = Node:extend()
local made = 0
function Moveable:init(x, y, w, h)
    made = made + 1
    self.ID = made
    self.T = {x = x or 0, y = y or 0, w = w or 0, h = h or 0, r = 0, scale = 1}
    self.VT = {x = 0, y = 0, w = 0, h = 0, r = 0, scale = 1}
    self.states = {visible = true, collide = {}, focus = {}, hover = {}, click = {}, drag = {}, release_on = {}}
    self.children, self.config, self.alignment = {}, {}, {offset = {x = 0, y = 0}}
end
for _, f in ipairs{"juice_up", "set_role", "set_alignment", "hard_set_T", "remove", "move", "recalculate"} do Moveable[f] = nop end
Sprite = function() return Mock end
AnimatedSprite, DynaText, UIBox, Particles = Sprite, Sprite, Sprite, Sprite
Event = function(e) return e end

G = {FUNCS = {}}
for _, f in ipairs{"functions/misc_functions", "game", "globals", "card", "blind", "back", "functions/common_events", "functions/state_events"} do
    dofile(SRC .. f .. ".lua")
end
for _, f in ipairs{"play_sound", "delay", "update_hand_text", "highlight_card", "juice_card", "juice_card_until", "check_for_unlock",
    "inc_career_stat", "set_hand_usage", "set_joker_usage", "discover_card", "unlock_card", "check_and_set_high_score", "attention_text", "stop_use",
    "ease_background_colour_blind", "ease_background_colour", "ease_colour", "get_next_voucher_key", "play_area_status_text", "save_run",
    "convert_save_to_meta", "get_compressed", "boot_timer", "calculate_reroll_cost", "add_tag"} do _G[f] = nop end
localize = function() return "" end
STR_UNPACK = function() return {} end
number_format = tostring
for _, f in ipairs{"set_text", "change_colour", "alert_debuff", "wiggle", "juice_up"} do Blind[f] = nop end
for _, f in ipairs{"juice_up", "flip", "start_materialize", "hover", "stop_hover"} do Card[f] = nop end
function Card:start_dissolve() G.E_MANAGER:add_event{func = function() self:remove() return true end} end
function Card:shatter() self.shattered = true self:start_dissolve() end

for _, k in ipairs{"HUD", "HUD_blind", "hand_text_area", "ROOM", "ROOM_ATTACH", "ASSET_ATLAS", "ANIMATION_ATLAS", "CONTROLLER", "SAVE_MANAGER"} do G[k] = Mock end
G.ARGS.spin = {}
G.SETTINGS.language = "en-us"
G.SETTINGS.paused = false
G.PROFILES = {Mock}
G.SETTINGS.profile = 1
G.STAGE = G.STAGES.RUN
G:init_item_prototypes()
for _, c in pairs(G.P_CENTERS) do c.unlocked, c.discovered = true, true end

local queue
G.E_MANAGER = {add_event = function(_, e) queue[#queue + 1] = e end}
local function settle()
    local i = 1
    while queue[i] do
        local e = queue[i]
        if e.trigger == "ease" then e.ref_table[e.ref_value] = e.func and e.func(e.ease_to) or e.ease_to
        elseif e.func then e.func() end
        i = i + 1
    end
    queue = {}
end

-- A row of cards, kept in screen order.
local Area = Object:extend()
function Area:init(limit) self.cards, self.highlighted, self.config, self.T = {}, {}, {card_limit = limit}, {x = 0, y = 0, w = 0, h = 0} end
function Area:place() for i, c in ipairs(self.cards) do c.T.x = i c.rank = i end end
function Area:emplace(c) self.cards[#self.cards + 1] = c c.area = self self:place() end
function Area:remove_card(c)
    for _, list in ipairs{self.cards, self.highlighted} do for i = #list, 1, -1 do if list[i] == c then table.remove(list, i) end end end
    c.area = nil
    self:place()
    return c
end
function Area:add_to_highlighted(c) self.highlighted[#self.highlighted + 1] = c end
function Area:remove_from_highlighted(c) for i = #self.highlighted, 1, -1 do if self.highlighted[i] == c then table.remove(self.highlighted, i) end end end
function Area:unhighlight_all() self.highlighted = {} end
function Area:change_size(n) self.config.card_limit = self.config.card_limit + n end
function Area:shuffle(seed) if self == G.jokers then pseudoshuffle(self.cards, pseudoseed(seed)) self:place() end end
Area.sort, Area.hard_set_T, Area.align_cards = nop, nop, nop
function draw_card(from, to, _, _, _, card)
    G.E_MANAGER:add_event{func = function()
        local card = card or from.cards[#from.cards]
        if not card or card.REMOVED then return true end
        if card.area then card.area:remove_card(card) end
        to:emplace(card)
        return true
    end}
end
local evaluate = G.FUNCS.evaluate_play
local function refresh() for _, j in ipairs(G.jokers.cards) do j:update(0) end end
G.FUNCS.evaluate_play = function() refresh() evaluate() end

local lines = io.lines("scenarios.txt")
local function words() local t = {} for w in lines():gmatch("%S+") do t[#t + 1] = tonumber(w) or w end return t end
local function names() local t = {} for w in lines():gmatch("[^|]+") do t[#t + 1] = w end return t end
local JOKERS, BLINDS, HANDS = names(), names(), names()
local center, blind = {}, {}
for k, c in pairs(G.P_CENTERS) do if c.set == "Joker" then center[k] = c end end
for k, b in pairs(G.P_BLINDS) do blind[k] = b end
local SUITS, SHORT = {"Hearts", "Clubs", "Diamonds", "Spades"}, {"H", "C", "D", "S"}
local VALUES = {"2", "3", "4", "5", "6", "7", "8", "9", "10", "Jack", "Queen", "King", "Ace"}
local ENHANCED = {[0] = "c_base", "m_bonus", "m_mult", "m_wild", "m_glass", "m_steel", "m_stone", "m_gold", "m_lucky"}
local EDITIONS, SEALS = {"foil", "holo", "polychrome"}, {"Red", "Gold", "Blue", "Purple"}
local number = {} for _, t in ipairs{SUITS, VALUES, SEALS} do for i, v in ipairs(t) do number[v] = i end end
for i, v in ipairs(HANDS) do number[v] = i - 1 end
for i, v in pairs(ENHANCED) do number[G.P_CENTERS[v].name] = i end

-- Where a Joker keeps what it has grown to: mult, chips or x mult.
local GROWS = {}
for kind, list in pairs{mult = "j_trousers|j_green_joker|j_ride_the_bus|j_ceremonial|j_popcorn|j_flash|j_red_card",
    chips = "j_square|j_runner|j_wee|j_ice_cream|j_castle",
    xmult = "j_obelisk|j_vampire|j_lucky_cat|j_caino|j_glass|j_hit_the_road|j_ramen|j_yorick|j_hologram|j_madness|j_constellation|j_campfire"} do
    for key in list:gmatch("[^|]+") do GROWS[key] = kind end
end
local function grown(j, v)
    local a, key = j.ability, j.config.center.key
    local kind = GROWS[key]
    local t, k = a, kind == "mult" and "mult" or key == "j_caino" and "caino_xmult" or "x_mult"
    if kind == "chips" then t, k = a.extra, "chips" end
    if v and kind then t[k] = v end
    return kind and t[k] or 0
end
local function uses(j, v)
    local a, key = j.ability, j.config.center.key
    if key == "j_selzer" then a.extra = v or a.extra return a.extra end
    if key == "j_yorick" then a.yorick_discards = v or a.yorick_discards return a.yorick_discards end
    return 0
end

local out = io.open("original.txt", "w")
local function n(v) return string.format("%.17g", v) end
local function report(tag)
    local g, r = G.GAME, G.GAME.current_round
    local t = {tag, "type=" .. (g.last_hand_played and number[g.last_hand_played] or -1), "chips=" .. n(hand_chips), "mult=" .. n(mult), "score=" .. n(g.chips),
        "money=" .. n(g.dollars), "hands=" .. r.hands_left, "discards=" .. r.discards_left, "deck=" .. #G.playing_cards, "size=" .. G.hand.config.card_limit,
        "ante=" .. g.round_resets.ante, "targets=" .. SHORT[number[r.ancient_card.suit]] .. SHORT[number[r.castle_card.suit]] .. SHORT[number[r.idol_card.suit]] .. number[r.idol_card.rank]}
    local js = {}
    for _, j in ipairs(G.jokers.cards) do
        js[#js + 1] = j.ability.name:gsub(" ", "_") .. ":" .. n(grown(j)) .. ":" .. uses(j) .. ":" .. (j.debuff and "d" or "") .. ":" .. j.sell_cost
    end
    t[#t + 1] = "jokers=" .. table.concat(js, ",")
    local items = {}
    for _, c in ipairs(G.consumeables.cards) do items[#items + 1] = c.ability.name:gsub(" ", "_") end
    local ls = {}
    for i, h in ipairs(HANDS) do h = g.hands[h] ls[i] = h.level .. ":" .. n(h.chips) .. ":" .. n(h.mult) .. ":" .. h.played .. ":" .. h.played_this_round .. (h.visible and "v" or "") end
    t[#t + 1] = "levels=" .. table.concat(ls, ",")
    local function show(c)
        return c.tag .. c.base.suit:sub(1, 1) .. number[c.base.value] .. "." .. number[c.config.center.name] .. "." .. c.ability.perma_bonus .. (c.debuff and "d" or "")
    end
    local cs, hs, order = {}, {}, {}
    for _, c in ipairs(G.playing_cards) do order[#order + 1] = c end
    table.sort(order, function(a, b) return a.sort_id < b.sort_id end)
    for i, c in ipairs(order) do c.tag = i .. "/" cs[i] = show(c) end
    for i, c in ipairs(G.hand.cards) do hs[i] = c.tag end
    t[#t + 1] = "cards=" .. table.concat(cs, ",")
    t[#t + 1] = "hand=" .. table.concat(hs)
    t[#t + 1] = "items=" .. table.concat(items, ",")
    local ks = {}
    for k, v in pairs(g.pseudorandom) do if k ~= "seed" and k ~= "hashed_seed" and not k:find("^nr%d") and not k:find("^mail%d") then ks[#ks + 1] = k .. ":" .. n(v) end end
    table.sort(ks)
    t[#t + 1] = "rolls=" .. table.concat(ks, ",")
    out:write(table.concat(t, " "), "\n")
end

collectgarbage("setpause", 400)
local function scenario(head)
    queue = {}
    for _, list in pairs(G.I) do for i = #list, 1, -1 do list[i] = nil end end  -- every object ever made, for drawing
    G.sort_id, G.playing_card = 0, 0
    G.GAME = G:init_game_object()
    local g, r = G.GAME, G.GAME.current_round
    g.pseudorandom.seed, g.pseudorandom.hashed_seed = tostring(head[3]), pseudohash(tostring(head[3]))
    g.selected_back = Back(G.P_CENTERS[head[11] == 1 and "b_plasma" or "b_red"])
    g.starting_params.ante_scaling = head[11] == 1 and 2 or 1
    g.blind = Blind(0, 0, 2, 1)
    g.blind.config.blind = {}
    G.hand, G.play, G.deck, G.discard, G.jokers, G.consumeables = Area(8), Area(5), Area(99), Area(500), Area(5), Area(2)
    G.playing_cards = {}
    g.round_resets.ante, g.dollars, g.skips, g.hands_played = head[4], head[6], head[9], head[10]
    g.last_hand_played = head[10] > 0 and HANDS[#HANDS] or nil
    g.round_resets.hands, g.round_resets.discards = 4, 3
    local bl = blind[BLINDS[head[5] + 1]]
    local showdownHeart = bl.key == "bl_final_heart"  -- it debuffs a Joker each draw
    g.round_resets.blind = bl
    r.ancient_card.suit, r.castle_card.suit, r.idol_card.suit = SUITS[head[12] + 1], SUITS[head[13] + 1], SUITS[head[14] + 1]
    r.idol_card.rank, r.idol_card.id = VALUES[head[15] - 1], head[15]
    r.most_played_poker_hand = HANDS[head[16] + 1]
    local w = words()  -- level and times played of each hand
    for i, h in ipairs(HANDS) do
        g.hands[h].level = 1
        level_up_hand(nil, h, true, w[i * 2 - 1] - 1)
        g.hands[h].played = w[i * 2]
        if w[i * 2] > 0 then g.hands[h].visible = true end
    end
    w = words()  -- the deck in creation order: rank, suit, enhancement, edition, seal, extra chips, played this ante
    for i = 1, #w, 7 do
        G.playing_card = G.playing_card + 1
        local rank, suit = VALUES[w[i] - 1], SUITS[w[i + 1] + 1]
        local key = suit:sub(1, 1) .. "_" .. (#rank > 1 and (rank == "10" and "T" or rank:sub(1, 1)) or rank)
        local c = Card(0, 0, 1, 1, G.P_CARDS[key], G.P_CENTERS[ENHANCED[w[i + 2]]], {playing_card = G.playing_card})
        if w[i + 3] > 0 then c:set_edition({[EDITIONS[w[i + 3]]] = true}, true, true) end
        if w[i + 4] > 0 then c:set_seal(SEALS[w[i + 4]], true, true) end
        c.ability.perma_bonus, c.ability.played_this_ante = w[i + 5], w[i + 6] == 1 or nil
        G.playing_cards[#G.playing_cards + 1] = c
        G.deck:emplace(c)
    end
    w = words()  -- Jokers: id, edition, what it has grown to, uses, hands played when it came, wanted hand
    for i = 1, #w, 6 do
        local name = JOKERS[w[i] + 1]
        local j = Card(0, 0, 1, 1, G.P_CARDS.empty, assert(center[name], name), {})
        if w[i + 1] > 0 then j:set_edition({[EDITIONS[w[i + 1]]] = true}, true, true) end
        j:add_to_deck()
        G.jokers:emplace(j)
        grown(j, w[i + 2])
        uses(j, w[i + 3])
        j.ability.hands_played_at_create = w[i + 4]
        if name == "j_todo_list" then j.ability.to_do_poker_hand = HANDS[w[i + 5] + 1] end
    end
    settle()
    local keep = {seed = g.pseudorandom.seed, hashed_seed = g.pseudorandom.hashed_seed}
    g.pseudorandom = keep
    mult, hand_chips = 0, 0
    refresh()
    new_round()
    settle()
    local deal = words()  -- the hand, by place in the deck; then hands left, discards left, hands and discards used
    local all = {}
    for i, c in ipairs(G.playing_cards) do all[i] = c end
    for i = 5, #deal do local c = all[deal[i]] c.area:remove_card(c) G.hand:emplace(c) end
    r.hands_left, r.discards_left, r.hands_played, r.discards_used = deal[1], deal[2], deal[3], deal[4]
    if showdownHeart then g.blind:drawn_to_hand() settle() end
    report(head[2] .. ".0")
    for step = 1, head[7] do
        local a = words()
        G.hand.highlighted = {}
        for i = 2, #a do if G.hand.cards[a[i]] then G.hand.highlighted[#G.hand.highlighted + 1] = G.hand.cards[a[i]] end end
        if a[1] ~= "E" and not G.hand.highlighted[1] then -- nothing left to pick
        elseif a[1] == "P" then G.FUNCS.play_cards_from_highlighted()
        elseif a[1] == "D" then G.FUNCS.discard_cards_from_highlighted()
        else
            g.chips = g.blind.chips
            end_round()
        end
        settle()
        G.hand.highlighted = {}
        if a[1] ~= "E" and showdownHeart then g.blind:drawn_to_hand() settle() end
        report(head[2] .. "." .. step .. a[1])
    end
end

for line in lines do
    local head = {}
    for w in line:gmatch("%S+") do head[#head + 1] = tonumber(w) or w end
    head[3] = line:match("^%S+ %S+ (%S+)")
    scenario(head)
end
out:close()
