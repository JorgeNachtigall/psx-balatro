-- tools/sound.py runs this in PCSX-Redux, for its ADPCM encoder and its disc writer. Works in build/sound/.
local job, a, b, c, d, e, f = ...
local ffi = require("ffi")
local function read(path) local f = assert(io.open(path, "rb")) local s = f:read("*a") f:close() return s end

if job == "sfx" then
    local pcm = read("sfx.pcm")
    local at, enc, block = ffi.cast("const int16_t*", pcm), PCSX.Adpcm.NewEncoder(), ffi.new("uint8_t[16]")
    local out = assert(io.open("SFX.BNK", "wb"))
    for line in io.lines("sfx.txt") do
        local blocks, loops = line:match("(%d+) (%d)")
        blocks, loops = tonumber(blocks), loops == "1"
        enc:reset("Normal")
        -- A loop's first block is predicted from the samples before it: the second time round those are the loop's end
        -- (docs/sound-pops.md 6). So a loop is encoded once to warm up, then again for real. The first play starts from
        -- silence instead, which the ambient loops do at volume 0 (sound.h starts them quiet).
        if loops then for i = 0, blocks - 1 do enc:processSPUBlock(at + i * 28, block, "LoopBody") end end
        for i = 1, blocks do
            enc:processSPUBlock(at, block, not loops and "OneShot" or i == 1 and "LoopStart" or i == blocks and "LoopEnd" or "LoopBody")
            out:write(ffi.string(block, 16))
            at = at + 28
        end
        -- A silent block that repeats itself. Not enc:finishSPU: it swaps the first two bytes, and the voice plays on.
        if not loops then out:write("\0\7" .. ("\0"):rep(14)) end
    end
    out:close()
elseif job == "music" then
    local tracks, sectors = tonumber(a), tonumber(b)
    local inputs, encoders = {}, {}
    for i = 0, tracks - 1 do
        inputs[i], encoders[i] = assert(io.open("music" .. i .. ".pcm", "rb")), PCSX.Adpcm.NewEncoder()
        encoders[i]:reset("XA")
    end
    -- Redux's processXABlock rounds the step again (+2048 >> 12): a loud +7 becomes +8, stored as -8, a pop (docs/sound-pops.md 1).
    -- So the blocks are packed here from its encoder step, whose steps are already rounded and limited. The Lua wrapper
    -- enc:processBlock passes values for pointers and always fails: the C function comes from its upvalue C.
    local bit, C = require("bit")
    for i = 1, 9 do local n, v = debug.getupvalue(encoders[0].processBlock, i) if n == "C" then C = v end end
    assert(C, "PCSX.Adpcm's library: no upvalue C")
    local e, filter, shift = ffi.new("int16_t[56]"), ffi.new("uint8_t[2]"), ffi.new("uint8_t[2]")
    local function group(enc, at, block)  -- 4 stereo blocks of 28 samples, as one 128-byte sound group
        for b = 0, 3 do
            C.adpcmEncoderProcessBlock(enc._wrapped, at + b * 56, e, filter, shift, 2)
            for c = 0, 1 do
                local h, o = bit.bor(shift[c], bit.lshift(filter[c], 4)), (b % 2 + math.floor(b / 2) * 4) * 2 + c
                block[o], block[o + 4] = h, h
                for i = 0, 27 do local n = 16 + i * 4 + b block[n] = bit.bor(block[n], bit.lshift(bit.band(bit.arshift(e[c * 28 + i], 12), 15), c * 4)) end
            end
        end
    end
    local out, sector = assert(io.open("MUSIC.XA", "wb")), ffi.new("uint8_t[2336]")
    for _ = 1, sectors do
        for channel = 0, 7 do  -- the channels without a track are silent
            ffi.fill(sector, 2336)
            for copy = 0, 4, 4 do  -- file 1, channel, real time + form 2 + audio, stereo 37800 Hz 4-bit
                sector[copy], sector[copy + 1], sector[copy + 2], sector[copy + 3] = 1, channel, 0x64, 1
            end
            if inputs[channel] then
                local pcm = inputs[channel]:read(18 * 112 * 4)
                local at = ffi.cast("const int16_t*", pcm)
                for g = 0, 17 do group(encoders[channel], at + g * 224, sector + 8 + g * 128) end
            end
            out:write(ffi.string(sector, 2336))
        end
    end
    out:close()
elseif job == "disc" then
    local out = Support.File.open(b, "TRUNCATE")
    local iso = PCSX.isoBuilder(out)
    iso:writeLicense()  -- none: a console needs a disc with one, or a modchip; the emulator doesn't
    iso:setSystemIdent("PLAYSTATION")
    iso:setVolumeIdent("PSXPORT")
    iso:setApplicationIdent("PLAYSTATION")
    local root = iso:createRoot(1)
    iso:createFile(root, "SYSTEM.CNF", Support.File.open("SYSTEM.CNF"))
    iso:createFile(root, "SFX.BNK", Support.File.open("SFX.BNK")):setAnchorLBA(tonumber(c))
    iso:createFile(root, "SKINS.BIN", Support.File.open(e)):setAnchorLBA(tonumber(f))
    local music = iso:createFile(root, "MUSIC.XA", Support.File.open("MUSIC.XA"))
    music:setAnchorLBA(tonumber(d))
    music:setSectorMode("M2_RAW")
    music:setXA(true)
    music:setXAFileNum(1)
    iso:createFile(root, "PSXPORT.EXE", Support.File.open(a))
    iso:close()
    assert(not iso:failed(), "the disc image couldn't be written")
    out:close()
end
