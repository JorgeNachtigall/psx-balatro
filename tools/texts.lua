-- Every card's description values as the game computes them for a fresh card, for tools/texts.py: tools/texts.py
-- puts the first part of tools/original.lua (the game, loaded without drawing) in front of this.
local env = setmetatable({}, {__index = _G})
local pick = pseudorandom_element  -- To Do List's hand list comes from pairs(): sorted, the build gives the same text every time
pseudorandom_element = function(t, seed) if type(t[1]) == "string" then table.sort(t) end return pick(t, seed) end
setfenv(assert(loadfile(SRC .. "functions/misc_functions.lua")), env)()
G.localization = assert(loadfile(SRC .. "localization/en-us.lua"))()
env.init_localization()
local captured
localize = function(args, misc)
    if type(args) == "table" and (args.type == "descriptions" or args.type == "other") and args.vars then captured = captured or args.vars end
    if type(args) == "table" and not ({name_text = 1, variable = 1, raw_descriptions = 1})[args.type] then return {} end  -- drawn, not needed
    return env.localize(args, misc)
end
G.GAME = G:init_game_object()
G.GAME.blind = Blind(0, 0, 2, 1)
G.hand, G.play, G.deck, G.discard, G.jokers, G.consumeables = Area(8), Area(5), Area(99), Area(500), Area(5), Area(2)
G.playing_cards = {}
local out = io.open("texts.txt", "w")
local function put(key, vars)
    local t = {}
    for i, v in ipairs(vars or {}) do t[i] = tostring(v) end
    out:write(key, "\t", table.concat(t, "\t"), "\n")
end
for _, set in ipairs{"Joker", "Tarot", "Planet", "Spectral", "Voucher", "Booster"} do
    for _, c in ipairs(G.P_CENTER_POOLS[set]) do
        captured = nil
        local ok, e = pcall(function() Card(0, 0, 1, 1, G.P_CARDS.empty, c, {bypass_discovery_center = true}):generate_UIBox_ability_table() end)
        if not ok then out:write("ERROR ", c.key, " ", tostring(e), "\n") end
        put(c.key, captured)
    end
end
for k, t in pairs(G.P_TAGS) do
    captured = nil
    local tag = Tag(k)
    local ok, e = pcall(function() tag:get_uibox_table({}) end)
    if not ok then out:write("ERROR ", k, " ", tostring(e), "\n") end
    put(k, captured)
end
-- The tutorial's two numbered texts: the size of the Joker list and the winning ante (create_UIBox_tutorial step texts).
local m = G.P_CENTERS.j_misprint.config.extra  -- its text is drawn, not written: a number rolling from min to max
put("misprint", {m.min, m.max, localize("k_mult")})
put("tutorial_s_3", {#G.P_CENTER_POOLS.Joker})
put("tutorial_bb_5", {G.GAME.win_ante})
-- The blind amounts by ante 0..12 and scaling 1..3, for psx/tests/run_test.cpp: the game's own function, a route apart from
-- tools/lua2psx.py's (setup.h), so the test checks that one.
for s = 1, 3 do
    G.GAME.modifiers.scaling = s
    local t = {}
    for a = 0, 12 do t[#t + 1] = string.format("%.17g", env.get_blind_amount(a)) end
    put("blind_amounts_" .. s, t)
end
out:close()
