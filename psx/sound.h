// The sound player (docs/sound.md): the effects bank goes from the program to the SPU once, the music streams as XA.
// Without the disc the effects still play and the music doesn't. Nothing waits for the drive: its interrupts step it along.
#pragma once
#include <stdint.h>

#include "common/kernel/events.h"
#include "common/syscalls/syscalls.h"
#include "psyqo/hardware/cdrom.hh"
#include "psyqo/hardware/cpu.hh"
#include "psyqo/kernel.hh"
#include "psyqo/hardware/sbus.hh"
#include "psyqo/spu.hh"
#include "common/hardware/dma.h"  // after psyqo's: hwregs.h defines DPCR and others as macros
#include "common/hardware/spu.h"
#include "skins.h"
#include "sounds.h"

namespace snd {
constexpr uint32_t kBankSize = kBankSectors * 2048;
constexpr int kAmbient = 4, kVoices = 24;  // voices 0 to 3 are the ambient loops'

class Player {
  public:
    // From Application::prepare: the drive's interrupt, as psyqo::CDRomDevice sets it up. That class has no XA, and aborts on
    // an interrupt it doesn't expect.
    void prepare() {
        using namespace psyqo;
        Hardware::CPU::IMask.set(Hardware::CPU::IRQ::CDRom);
        Kernel::enableDma(Kernel::DMA::CDRom), Kernel::enableDma(Kernel::DMA::SPU);
        syscall_enableEvent(Kernel::openEvent(EVENT_CDROM, 0x1000, EVENT_MODE_CALLBACK, [this]() {
            Hardware::CPU::IReg.clear(Hardware::CPU::IRQ::CDRom);
            irq();
        }));
    }
    // Uploads the effects, then starts the drive. bank: kBankSize bytes, 4-byte aligned; free again on return.
    // skins: where the face cards' art goes (kSkinSectors x 2048 bytes, 4-byte aligned), read before the music: the drive can't do both.
    void start(const uint8_t* bank, uint32_t now, uint8_t* skins) {
        m_skins = skins;
        psyqo::SPU::initialize();
        SPU_CTRL = SPU_CTRL | 1;  // the CD's sound into the mix
        using namespace psyqo::Hardware::CDRom;
        LeftToLeftVolume = 0x80, LeftToRightVolume = 0, RightToRightVolume = 0x80, RightToLeftVolume = 0, VolumeSettings = 0x20;
        upload(bank);
        m_ready = true, m_now = now, m_track = m_want;
        go(kInit, CDL::INIT);
    }
    bool ready() const { return m_ready; }
    // skins.bin is in, and this build's own (tools/skins.py). Never without the disc.
    bool skinsReady() const { return m_skinAt == kSkinSectors && *reinterpret_cast<const uint32_t*>(m_skins) == kSkinId; }

    // per and vol in 1/4096ths, as the game's sound calls take them. wait: frames from now. The same effect twice in a frame plays once.
    void play(Sfx s, int per = 4096, int vol = 4096, int wait = 0) {
        if (!m_ready) return;
        for (int i = 0; i < m_count; i++)
            if (Ask& a = m_asks[i]; a.sfx == s && a.wait == wait) {
                if (a.vol < vol) a.vol = int16_t(vol), a.per = uint16_t(per);
                return;
            }
        if (m_count < kAsks) m_asks[m_count++] = {s, uint8_t(wait), uint16_t(per), int16_t(vol)};
    }
    void music(Track t) { m_want = t; }
    // The splash's end: music1 has started (the drive is past the intro; GETLOCP lags up to 8 vblanks), else -1 while it plays,
    // 0 with no stream. The clock is only a fallback: it starts before the vblank count does.
    int introDone() const { return m_introAt ? (int(m_now - m_introAt) >= int(kIntroVbl) + 60 || (m_on && m_sector >= kMusicLba) ? 1 : -1) : 0; }
    void levels(int master, int music, int game) { m_music = master * music, m_game = master * game; }  // 0 to 100 each
    void ambient(int i, int vol) { m_loop[i] = vol; }  // 1/4096ths, before the settings

    // Once a frame. now: the vertical blank count, so a slow frame doesn't stretch a fade.
    void frame(uint32_t now) {
        const int dt = int(now - m_now);
        m_now = now;
        effects(dt);
        drive(dt);
    }

    struct Played { uint8_t sfx, voice; uint16_t pitch, vol, at; };  // tools/dbg.py's log
    static constexpr int kLog = 16;
    Played m_log[kLog] = {};
    uint32_t m_played = 0;
    uint8_t state() const { return m_state; }
    Track track() const { return m_track; }
    const int& fade() const { return m_vol; }  // tools/dbg.py: the music's volume, of 4096
    uint32_t sector() const { return m_sector; }
    int levelMusic() const { return m_music; }
    int levelGame() const { return m_game; }
    static uint16_t cdOut() { return SPU_VOL_CD_LEFT; }
    const uint16_t& cdSet() const { return m_cdOut; }  // tools/dbg.py: the registers as the SPU has them
    static uint16_t voiceOut(int v) { return SPU_VOICES[v].volumeLeft; }

  private:
    using CDL = psyqo::Hardware::CDRom::CDL;
    // What the drive is doing. All but kOff, kUpload and kPlaying wait for its answer.
    enum State : uint8_t { kOff, kInit, kSkinMode, kSkinLoc, kSkinRead, kSkinStop, kMode, kFilter, kLoc, kRead, kPlaying, kRefilter, kWhere };

    template <typename... Args>
    void go(State s, CDL command, Args... args) {
        m_state = s;
        m_since = m_now;
        psyqo::Hardware::CDRom::Command.send(command, args...);
    }
    void seek(State s, uint32_t lba) {
        auto bcd = [](uint32_t v) { return uint8_t(v / 10 << 4 | v % 10); };
        lba += 150;
        go(s, CDL::SETLOC, bcd(lba / 4500), bcd(lba / 75 % 60), bcd(lba % 75));
    }
    // After the drive starts, or stopped answering: the face cards' art if it isn't in yet, 3 tries, then the music.
    void begin() {
        if (m_skinAt < kSkinSectors && m_skinTries++ < 3) {
            m_skinAt = 0;
            go(kSkinMode, CDL::SETMODE, 0x80);  // double speed, data
        } else go(kMode, CDL::SETMODE, 0xc8);  // double speed, XA to the SPU, filter
    }
    // The sector the drive just read, into RAM, as psyqo's ReadSectorsAction does. It holds the CPU until it is done.
    void skinSector() {
        using namespace psyqo::Hardware;
        CDRom::DataRequest = 0;
        CDRom::DataRequest = 0x80;
        SBus::Dev5Ctrl = 0x20943, SBus::ComCtrl = 0x132c;
        DMA_CTRL[DMA_CDROM].MADR = uintptr_t(m_skins + m_skinAt * 2048);
        DMA_CTRL[DMA_CDROM].BCR = 512 | 0x10000;
        DMA_CTRL[DMA_CDROM].CHCR = 0x11000000;
        while (DMA_CTRL[DMA_CDROM].CHCR & 1 << 24) {}
        m_since = m_now;
        m_skinAt = m_skinAt + 1;
        if (m_skinAt == kSkinSectors) go(kSkinStop, CDL::PAUSE);
    }
    void irq() {
        using namespace psyqo::Hardware;
        const uint8_t raw = CDRom::Cause;
        const int cause = raw & 7;
        uint8_t answer[16] = {};
        for (int i = 0; i < 16 && (CDRom::Ctrl.access() & 0x20); i++) answer[i] = CDRom::Response.access();
        CDRom::Cause = 7;
        if (cause == 5) {  // no disc, or the lid is open: drive() tries again
            m_state = kOff, m_since = m_now;
            return;
        }
        if (cause == 2 && m_state == kInit) begin();
        if (cause == 2 && m_state == kSkinStop) go(kMode, CDL::SETMODE, 0xc8);
        if (cause == 1 && m_state == kSkinRead) skinSector();
        if (cause != 3) return;
        switch (m_state) {
            case kSkinMode: seek(kSkinLoc, kSkinLba); break;
            case kSkinLoc: go(kSkinRead, CDL::READN); break;
            case kMode: go(kFilter, CDL::SETFILTER, 1, uint8_t(m_track)); break;
            // Into the music 16 sectors early, on the intro's last two groups (silent but for kPad): reading starts a little
            // way into what it seeks to, and channel 0, first in each group, lost its first sector (docs/sound-pops.md).
            case kFilter: seek(kLoc, m_intro ? kIntroLba : m_track == kPad ? kMusicLba : kMusicLba - 16); break;
            case kLoc: go(kRead, CDL::READS); break;
            case kRead: case kRefilter: m_state = kPlaying; break;
            case kWhere: {
                auto bin = [&](int i) { return uint32_t((answer[i] >> 4) * 10 + (answer[i] & 15)); };
                m_sector = (bin(5) * 60 + bin(6)) * 75 + bin(7) - 150;
                m_state = kPlaying;
                break;
            }
            default: break;
        }
    }
    // The whole bank in one transfer, in blocks of 16 words. Not psyqo::SPU::dmaWrite: it counts its blocks in bytes but
    // sends words, so 4 times too much, and its size has 16 bits.
    static void upload(const uint8_t* bank) {
        SPU_CTRL = SPU_CTRL & ~0x30;
        SPU_RAM_DTA = kBankAt / 8;
        SPU_CTRL = SPU_CTRL | 0x20;
        for (int i = 0; i < 1000 && (SPU_STATUS & 0x30) != 0x20; i++) {}
        DMA_CTRL[DMA_SPU].MADR = uintptr_t(bank);
        DMA_CTRL[DMA_SPU].BCR = 16 | kBankSize / 64 << 16;
        DMA_CTRL[DMA_SPU].CHCR = 0x01000201;
        while (DMA_CTRL[DMA_SPU].CHCR & 1 << 24) {}  // about 30 ms: the caller reuses the bank's RAM next
    }
    void drive(int dt) {
        const uint32_t waited = m_now - m_since;
        switch (m_state) {
            case kOff:
                if (waited > 120) begin(), m_track = m_want;
                break;
            case kPlaying:
                // the splash's first whoosh with the pad, 0.2 s (30 sectors) in; GETLOCP is 10 sectors late on average
                if (m_whoosh && m_sector >= kIntroLba + 20) m_whoosh = false, play(kSplashWhoosh[0].s, kSplashWhoosh[0].per, kSplashWhoosh[0].vol);
                // Channel 7 is music1 from kPadEnd to the end: stay on it. Changing channel mid-group skipped a sector, 53 ms
                // (docs/sound-pops.md 3); the loop sets the filter to m_track before it seeks.
                if (m_track == kPad && m_want == kMusic1 && m_sector >= kPadEnd) m_track = kMusic1;
                else if (m_track != m_want && !padTail() && m_vol <= kFull / 2) {
                    m_track = m_want;
                    if (m_sector < kMusicLba) m_intro = false, m_introAt = 0, go(kMode, CDL::SETMODE, 0xc8);  // the splash skipped: music1 from its start
                    else go(kRefilter, CDL::SETFILTER, 1, uint8_t(m_track));
                }
                else if ((m_sector >= kFadeAt && !m_loopVol) || m_sector >= kLoopLast) m_sector = 0, go(kFilter, CDL::SETFILTER, 1, uint8_t(m_track));  // then the seek

                else if (waited >= 8) go(kWhere, CDL::GETLOCP);  // where it is, for the loop: counting frames would drift
                break;
            default:
                if (waited > 600) { m_state = kOff; m_since = m_now; }  // 10 s: it isn't going to answer
        }
        // the original's sound thread eases each track 3*dt of the way to 1 or 0 a frame, all playing at once. XA plays one channel: the old one
        // eases down to where the two curves cross (half), the channel changes, the new one eases up from there.
        // RESTART_MUSIC starts the wanted track at full volume: so does a start or the loop here.
        const bool on = m_state >= kPlaying;
        if (on && !m_on) {
            m_vol = kFull;
            if (m_intro) m_intro = false, m_introAt = m_now | 1, m_whoosh = true;
        }
        m_on = on;
        const int to = on && (m_track == m_want || padTail()) ? kFull : 0;
        for (int i = 0; i < dt && i < 60; i++) m_vol += (to - m_vol + (to > m_vol ? 19 : to < m_vol ? -19 : 0)) / 20;  // 3/s at 60 a second
        if (!on) m_vol = 0;
        // introPad1 and the splash's sounds are game sounds in the original (scaled by master x game volume); the intro holds only
        // them. From kMusicLba kPad is music1 with the pad's tail: Music Volume.
        const int level = m_track == kPad && m_sector < kMusicLba ? m_game : m_music;
        // The loop: down over 24 vblanks (the drive's mixer acts once a sector of the channel, 53 ms), then the seek; up
        // over 6 after it, in the 16 silent sectors before the music.
        for (int i = 0; i < dt && i < 60; i++) m_loopVol = on && m_sector >= kFadeAt ? (m_loopVol > kFull / 24 ? m_loopVol - kFull / 24 : 0)
                                                        : on ? (m_loopVol < kFull - kFull / 6 ? m_loopVol + kFull / 6 : kFull) : 0;
        // The settings and fades go on the drive's own mixer (0x80 is 1), which PCSX-Redux applies; it ignores the SPU's CD
        // volume, which stays at the music's 0.6. Redux treats 0x78 to 0x88 as 0x80.
        const uint8_t mix = uint8_t(0x80 * level / 10000 * m_vol / kFull * m_loopVol / kFull);
        SPU_VOL_CD_LEFT = SPU_VOL_CD_RIGHT = 0x7fff * 6 / 10;
        if (mix != m_cdOut) {  // the index register is shared with irq(): no interrupt between it and the write
            m_cdOut = mix;
            using namespace psyqo::Hardware::CDRom;
            psyqo::Kernel::fastEnterCriticalSection();
            LeftToLeftVolume = mix, RightToRightVolume = mix, VolumeSettings = 0x20;
            psyqo::Kernel::fastLeaveCriticalSection();
        }
    }
    void effects(int dt) {
        if (!m_ready) return;
        const uint32_t done = HW_U16(0x1f801d9c) | HW_U16(0x1f801d9e) << 16;  // SPU_ENDX: reached their end
        uint32_t on = 0;
        for (int i = 0; i < kAmbient; i++) {  // always on, at volume 0 when quiet
            volatile SPUVoice& voice = SPU_VOICES[i];
            const uint16_t vol = level(m_loop[i]);
            voice.volumeLeft = vol, voice.volumeRight = vol;
            if (m_loops) continue;
            const Sample& s = kSamples[kAmbientFire1 + i];
            voice.sampleRate = uint16_t(s.pitch * kLoopPer[i] / 4096), voice.sampleStartAddr = s.at;
            voice.adsrLo = 0x00ff, voice.adsrHi = 0x1fc0, on |= 1u << i;
        }
        m_loops = true;
        for (int k = kAmbient; k < kVoices; k++) SPU_VOICES[k].volumeLeft = SPU_VOICES[k].volumeRight = level(m_asked[k]);  // a changed setting at once
        int left = 0;
        for (int i = 0; i < m_count; i++) {
            Ask a = m_asks[i];
            if (a.wait > dt) { a.wait = uint8_t(a.wait - dt), m_asks[left++] = a; continue; }
            int v = -1;
            for (int k = kAmbient; k < kVoices; k++) {
                if (on >> k & 1) continue;
                if (done >> k & 1) { v = k; break; }
                if (v < 0 || m_began[k] < m_began[v]) v = k;  // all busy: the oldest
            }
            if (v < 0) continue;
            const Sample& s = kSamples[a.sfx];
            const int pitch = s.pitch * a.per / 4096, vol = level(a.vol);
            volatile SPUVoice& voice = SPU_VOICES[v];
            voice.volumeLeft = uint16_t(vol), voice.volumeRight = uint16_t(vol);
            voice.sampleRate = uint16_t(pitch < 0x3fff ? pitch : 0x3fff);
            voice.sampleStartAddr = s.at;
            voice.adsrLo = 0x00ff, voice.adsrHi = 0x1fc0;  // full at once, and held: the samples have their own shape
            m_began[v] = m_now, m_asked[v] = a.vol, on |= 1u << v;
            m_log[m_played++ % kLog] = {a.sfx, uint8_t(v), voice.sampleRate, uint16_t(vol), uint16_t(m_now)};
        }
        m_count = left;
        if (on) SPU_KEY_ON_LOW = uint16_t(on), SPU_KEY_ON_HIGH = uint16_t(on >> 16);  // together: a real SPU can miss a second write
    }

    uint16_t level(int vol) const {  // the clamp comes after the settings: some calls ask for 1.8
        const int v = vol * m_game / 10000;
        return uint16_t(0x3fff * (v < 4096 ? v : 4096) / 4096);
    }
    struct Ask { Sfx sfx; uint8_t wait; uint16_t per; int16_t vol; };
    static constexpr int kAsks = 32;
    Ask m_asks[kAsks] = {};
    uint32_t m_began[kVoices] = {};
    int16_t m_asked[kVoices] = {};
    uint16_t m_cdOut = 0x80;  // the drive's mixer as last set (start() sets 0x80): tools/dbg.py reads it from RAM, a command would skip the splash
    int m_loopVol = 0;  // the loop's fade, of kFull
    // Sectors. The fade starts at the first reading past kFadeAt (GETLOCP comes every 20 or so), lasts 60, and the seek
    // follows at 0: 20 to 40 before the end. kLoopLast: seek anyway, before the file ends.
    static constexpr uint32_t kFadeAt = kMusicLba + kMusicSectors - 100, kLoopLast = kMusicLba + kMusicSectors - 12;  // each voice's volume before the settings
    uint32_t m_now = 0;
    volatile uint32_t m_since = 0, m_sector = 0;
    static constexpr int kFull = 4096;
    static constexpr uint32_t kIntroVbl = (kMusicLba - kIntroLba) * 60 / 150;  // the intro's length in vblanks
    // Music1 asked for while the pad's tail plays under it: that is music1 already, as the original sounds after its splash.
    bool padTail() const { return m_track == kPad && m_want == kMusic1 && m_sector < kPadEnd && (m_sector >= kMusicLba || introDone() == 1); }
    bool m_intro = true, m_whoosh = false;  // the stream starts at the intro (the splash's pad), once; its whoosh to come
    uint32_t m_introAt = 0;  // the vblank it started, made odd so it is never 0 (none)
    int m_count = 0, m_vol = 0;
    volatile State m_state = kOff;
    int m_loop[kAmbient] = {}, m_music = 5000, m_game = 5000;
    uint8_t* m_skins = nullptr;
    volatile uint32_t m_skinAt = 0;  // sectors of skins.bin read
    uint8_t m_skinTries = 0;
    bool m_ready = false, m_loops = false, m_on = false;
    Track m_track = kPad, m_want = kPad;  // the splash's pad first
};
}  // namespace snd
