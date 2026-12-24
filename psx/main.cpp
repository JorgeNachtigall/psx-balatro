// PS1 viewer for the card and title textures in balatro-src/resources.
// Screens: the main menu (after Game:main_menu in game.lua), run setup (G.UIDEF.run_setup), then a
// run: round select and the table. The run screens are our own generic design, not ported from the Lua.
// Textures come from build/assets.h, which tools/png2psx.py generates.

// kTexels is the pages packed, then RAM that the save, the RNG keys and the particles reuse (createScene): this much at least.
#define TEXELS_MIN 69632
#include "assets.h"
#include "art.h"
#include "setup.h"
#include "colours.h"
#include "common/hardware/counters.h"
#include "common/syscalls/syscalls.h"
#include "psyqo/application.hh"
#include "debug.h"
#define LUARNG_KEYS_ELSEWHERE  // in kTexels (MainScene::kKeysAt)
#include "luarng.h"
#include "run.h"
#include "save.h"
#include "layout.h"  // kLayout: Head::build
#include <new>  // placement new: m_run in g_bank
#include "profile.h"
#include "psyqo/memory-card-filesystem.hh"
#include "seedcode.h"
#include "sound.h"
extern "C" {
#include "lz4/lz4.h"
// Fixed-point forms of the shader numbers in build/colours.h (fs::), for the effects below.
namespace sh {
constexpr int per(double divisor) { return int(256000 / divisor + 0.5); }  // t / divisor in 1/4096 rad for t in 1/16
constexpr int q12(double v) { return int(v * 4096 + 0.5); }
constexpr int kField[11] = {per(fs::FIELD_DIV_0), per(fs::FIELD_DIV_1), per(fs::FIELD_DIV_2), per(fs::FIELD_DIV_3), per(fs::FIELD_DIV_4), per(fs::FIELD_DIV_5),
                            per(fs::FIELD_DIV_6), per(fs::FIELD_DIV_7), per(fs::FIELD_DIV_8), per(fs::FIELD_DIV_9), per(fs::FIELD_DIV_10)};
constexpr int kHoloTime = int(fs::HOLO_TIME), kHoloTimeK = int((fs::HOLO_TIME - kHoloTime) * 1000 + 0.5);  // whole and 1/1000
constexpr int kPolyTime = int(fs::POLY_TIME), kPolyTimeK = int((fs::POLY_TIME - kPolyTime) * 1000 + 0.5);
constexpr int kHueFreq = int(fs::HUE_FREQ * 1000 + 0.5), kHuePeriod = int(25736 / fs::HUE_FREQ + 0.5);  // 25736: 2 pi in 1/4096
constexpr int kHoloSat = int(fs::HOLO_SAT * 10 + 0.5), kHoloLight = int(fs::HOLO_LIGHT_SCALE * 10 + 0.5), kHoloFloor = int(fs::HOLO_LIGHT_FLOOR * 4096);  // tenths
constexpr int kPolySpan = int(fs::POLY_SAT_SPAN * 4096), kPolyMax = q12(fs::POLY_SAT_MAX);
constexpr int kDissolveT = int(fs::DISSOLVE_T + 0.5), kDissolvePi = int(fs::DISSOLVE_PI * 100 + 0.5);  // pi in 1/100
constexpr int kStretch = int(fs::DISSOLVE_STRETCH * 4096 / 3375 * 1000 + 0.5), kDrop = q12(fs::DISSOLVE_DROP);  // 3375: our 15 steps, cubed
constexpr int kBgScale = int(fs::BG_CONTRAST_SCALE * 16 + 0.5), kBgBase = q12(fs::BG_CONTRAST_BASE), kBgFade = q12(fs::BG_FADE);  // contrast in 1/256
constexpr int tenths(double v) { return int(v * 10 + 0.5); }
constexpr int gcd(int a, int b) { return b ? gcd(b, a % b) : a; }
constexpr int kPolyYPeriod = int(60 / fs::POLY_Y + 0.5);  // vsyncs per whole turn of the y term
constexpr int kFoilFloor = q12(fs::FOIL_FLOOR), kFoilDim = tenths(fs::FOIL_DIM);
constexpr int kDebKeep = tenths(fs::DEBUFF_KEEP), kDebRed = int(fs::DEBUFF_RED * 4096), kDebSat = int(fs::DEBUFF_SAT * 4096), kDebLight = tenths(fs::DEBUFF_LIGHT);
constexpr float kNegHue = float(fs::NEG_HUE);
constexpr float negLift(double ch) { return int(fs::NEG_BLACK * ch / 255 * 100 + 0.5) / 100.f; }  // in hundredths
static_assert(gc::L_BLACK == (uint32_t(fs::NEG_BLACK_R) << 16 | uint32_t(fs::NEG_BLACK_G) << 8 | uint32_t(fs::NEG_BLACK_B)));
constexpr int splashBlack(int shift) { return int(fs::SPLASH_BLACK * (gc::L_BLACK >> shift & 255) + 0.5); }
// flash.fs in our units: frames at 60 a second, radii in 1/16 px of a 400 px diagonal
constexpr int kFlashStart = int(fs::FLASH_T0 * 60 + 0.5), kFlashBand = int(6400 / fs::FLASH_K1 + 0.5);
constexpr int kFlashGrow = int(6400 / fs::FLASH_K1 * (6400 / fs::FLASH_K1) / 60 + 0.5);
constexpr int kFlash2 = int(fs::FLASH_T1 * 60 + 0.5), kFlashWave = int(6400 / fs::FLASH_K2 + 0.5);
constexpr int kFlashWaveN = kFlashWave / gcd(kFlashWave, 3600), kFlashWaveD = 3600 / gcd(kFlashWave, 3600);
constexpr int kVortexR = q12(fs::VORTEX_R), kVortexRT = q12(fs::VORTEX_R_T);  // 1/4096 of the diagonal
constexpr int kVortexA = int(fs::VORTEX_A * 1024 / 3.14159265358979 + 0.5), kVortexAT = int(fs::VORTEX_A_T * 1024 / 3.14159265358979 + 0.5);  // 1/1024 pi
}  // namespace sh
}

// The effects bank (tools/sound.py), uploaded to sound RAM at boot. Its RAM is free after that: createScene unpacks the pages
// in it, and then it holds the face cards' art (MainScene::skinFile): kBankSize bytes.
asm(".data\n.balign 8\ng_bank:\n.incbin \"../build/sound/SFX.BNK\"\n.previous");
extern "C" uint8_t g_bank[];
#include "tutorial.h"
#include "psyqo/trigonometry.hh"
#include "psyqo/xprintf.h"
#include "psyqo/gpu.hh"
#include "psyqo/primitives/control.hh"
#include "psyqo/primitives/rectangles.hh"
#include "psyqo/primitives/quads.hh"
#include "psyqo/primitives/misc.hh"
#include "psyqo/primitives/sprites.hh"
#include "psyqo/scene.hh"
#include "psyqo/advancedpad.hh"
#include "psyqo/hardware/cpu.hh"
#include "psyqo/kernel.hh"
#include "psyqo/sio0-bus.hh"

namespace {

using Pad = psyqo::AdvancedPad;  // SimplePad is the BIOS driver, which breaks into memory card transfers

constexpr int kSmallClutX = 96, kSmallClutY = 255;  // the small layers' shared CLUT (assets.h kSmallClut)
constexpr int kClutY = 240;   // CLUTs live in the unused rows below the first framebuffer
constexpr int kHand = 32;  // room for the biggest hand: the boss that draws 2 more each play or discard, the Joker that copies a lone first card and its copies up to 10
constexpr int kSwirlX = 960;  // 4bpp swirl frame, 40x120 halfwords above the system font
constexpr int kSwirl2X = 832, kSwirl2Y = 431, kSwirl2Cut = 80;  // the next one, in the free foot of card page 9: rows 0..79 here, the rest 64 to the right
constexpr int kSwirlClutY = kClutY + kPages;
// 4bpp tinyfont atlas in the free rows under the card pages (page x 14, v 192..239).
constexpr int kFontX = 896, kFontY = 192;
constexpr int kFontClutY = kSwirlClutY + 1;
constexpr int kBigClutX = 272, kBigClutY = 248;  // three, after the dissolve's masks
// flame.fs frame (png2psx.py) beside the swirl, its chips and mult CLUTs on the next two free rows. The next frame under
// it (u + 32 must fit in 8 bits, so not beside the lattice); right of that, the panel the flames cover, copied for the
// blend (MainScene::flame). x 1000..1023, rows 32..119: free, between the swirl and the art cache.
constexpr int kFlameX = 1000, kFlameClutY = kFontClutY + 1, kFlameBY = 32;
constexpr int kFlameSX = 1008, kFlameSY = 32, kFlameSW = 16, kFlameSH = 88;
static_assert((kFlameX - 960) * 4 + kFlameW <= 255 && kFlameBY + kFlameH <= 64 && kFlameSX >= kFlameX + kFlameW / 4 && kFlameSX + kFlameSW <= 1024);

// What a card shows over its picture (MainScene::edDraw): its edition or a shine, debuffed or not, and what moves its
// phase (kick: its juice turn, raw angle; hover: the cursor is on it).
enum : uint8_t { kFoilFx = 1, kHoloFx, kPolyFx, kNegativeFx, kVoucherFx, kBoosterFx };
struct Fx {
    uint8_t ed = 0;
    bool debuff = false;
    uint16_t uid = 0;
    int16_t kick = 0;
    bool hover = false;
    uint8_t stickers = 0;  // a Joker's: 1 Eternal, 2 Perishable, 4 Rental (MainScene::art)
    int16_t rot = 0;       // art's turn, raw angle (runCard has its own)
    uint8_t high = 10;     // shadow_height, 1/100: how far off the table it is (MainScene::shadow); 0: no shadow
    bool still = false;    // no tilt: a hand card, whose corners would snap a pixel at a time
    explicit operator bool() const { return ed || debuff; }
};

constexpr psyqo::Color rgb(uint32_t hex) {
    return {{.r = uint8_t(hex >> 16), .g = uint8_t(hex >> 8), .b = uint8_t(hex)}};
}
// Shades of the palette (build/colours.h), per channel and rounded (halves up; down where up = false): darken by p, lighten toward white by p, mix a over b
// with weight p, scale by f (capped at 255). Compile time only.
namespace tint {
consteval uint32_t perCh(uint32_t a, uint32_t b, double wa, double wb, double add, bool up) {
    uint32_t o = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        const double x = (a >> sh & 255) * wa + (b >> sh & 255) * wb + add;
        int v = int(x);
        if (x - v > 0.5 || (x - v == 0.5 && up)) v++;
        o |= uint32_t(v > 255 ? 255 : v) << sh;
    }
    return o;
}
consteval uint32_t darken(uint32_t c, double p, bool up = true) { return perCh(c, 0, 1 - p, 0, 0, up); }
consteval uint32_t lighten(uint32_t c, double p, bool up = true) { return perCh(c, 0, 1 - p, 0, 255 * p, up); }
consteval uint32_t mix(uint32_t a, uint32_t b, double p, bool up = true) { return perCh(a, b, p, 1 - p, 0, up); }
consteval uint32_t scale(uint32_t c, double f, bool up = true) { return perCh(c, 0, f, 0, 0, up); }
}  // namespace tint
// The game's palette, plus a few of our own (kFelt, kGold, kBlack, kTipRim).
constexpr psyqo::Color kBg = rgb(gc::BLACK), kPanel = rgb(gc::L_BLACK), kText = rgb(0xffffff),
                       kBlue = rgb(gc::BLUE), kOrange = rgb(gc::ORANGE), kRed = rgb(gc::RED),
                       kGreen = rgb(gc::PALE_GREEN), kFelt = rgb(0x35654d), kGold = rgb(0xffd23f),
                       kBlack = rgb(0x000000), kUiBlack = rgb(gc::BLACK), kGrey = rgb(gc::GREY),
                       kJokerGrey = rgb(gc::JOKER_GREY), kInactive = rgb(gc::UI_TEXT_INACTIVE), kBgInactive = rgb(gc::UI_BACKGROUND_INACTIVE),
                       kMoney = rgb(gc::MONEY), kImportant = rgb(gc::IMPORTANT), kLuaGreen = rgb(gc::GREEN),
                       kTipRim = rgb(0xdfe3ea), kTipBody = rgb(tint::darken(gc::BLACK, .1)), kStatRow = rgb(tint::darken(gc::JOKER_GREY, .1));
constexpr uint32_t kHandLevel[7] = {gc::HAND_LEVELS_1, gc::HAND_LEVELS_2, gc::HAND_LEVELS_3, gc::HAND_LEVELS_4, gc::HAND_LEVELS_5, gc::HAND_LEVELS_6, gc::HAND_LEVELS_7};
static const run::Said kGoldHeldPay{"$%s", double(run::EN_07_h_dollars)};  // a held Gold Card's pay
psyqo::Color handLevel(int level) { return rgb(kHandLevel[(level > 7 ? 7 : level < 1 ? 1 : level) - 1]); }

// create_UIBox_main_menu_buttons: b_play_cap and b_collection_cap are 3.65x1.55 units, b_options_cap 2.65x1.35, at ~16px a unit. Widths are
// stretched where the 8px BIOS font needs the room. No QUIT, as on consoles (F_QUIT_BUTTON, globals.lua:63): the panel centres.
struct Button { const char* label; psyqo::Color colour; int x, w, h; };
constexpr int kPanelX = 50, kPanelW = 219, kPanelY = 199, kPanelH = 31;
constexpr int kTrophyX = 296;  // the main menu's achievements button, right of the panel
#define PORT_VERSION "1.0.0"  // this port's release: the one line to change
constexpr char kPortLine[] = "PS1 port by Jorge Nachtigall - v" PORT_VERSION;
constexpr Button kButtons[3] = {{b_play_cap, kBlue, 53, 58, 25}, {b_options_cap, kOrange, 114, 62, 22}, {b_collection_cap, kGreen, 179, 87, 25}};

// Game:main_menu timings in frames, for arriving from the splash (boot) or from elsewhere.
struct Intro { int cardLen, logoAt, logoLen, uiAt; };
constexpr Intro kFromSplash = {150, 108, 138, 243}, kFromGame = {72, 30, 54, 90};
constexpr int kUiSlide = 24;
constexpr int kSplashFrames = 833;  // the splash's 13.9 s at 60 a second (game.lua:1373: the last card at 11.9 s, then 2 s)

psyqo::Color grey(int v) { return {{.r = uint8_t(v), .g = uint8_t(v), .b = uint8_t(v)}}; }
constexpr int kTileW = 46, kTileH = 46;  // a place in the shop
constexpr psyqo::Color kArea = rgb(0x305b45);  // a CardArea's box: 10% black over the felt
psyqo::Color mixColour(psyqo::Color a, psyqo::Color b, int f) {  // f/256 of the way from a to b
    return {{.r = uint8_t(a.r + (b.r - a.r) * f / 256), .g = uint8_t(a.g + (b.g - a.g) * f / 256), .b = uint8_t(a.b + (b.b - a.b) * f / 256)}};
}
psyqo::Color darken(psyqo::Color c) { return {{.r = uint8_t(c.r * 5 / 8), .g = uint8_t(c.g * 5 / 8), .b = uint8_t(c.b * 5 / 8)}}; }

class Viewer final : public psyqo::Application {
    void prepare() override;
    void createScene() override;

  public:
    Pad m_input;
    psyqo::MemoryCard m_card;
    psyqo::MemoryCardFileSystem m_files{m_card};
};

Viewer viewer;
snd::Player sound;
psyqo::Trig<> trig;
// sin/cos of an angle in 1/1024ths of pi, as 1/4096ths.
int isin(int a) { return trig.sin(psyqo::Angle(a, psyqo::Angle::RAW)).raw(); }
int icos(int a) { return trig.cos(psyqo::Angle(a, psyqo::Angle::RAW)).raw(); }

enum class Screen : uint8_t { Menu, Setup, Seed, BlindSelect, Table, CashOut, Shop, Won, GameOver, Deck, Pack, RunInfo, Collection };
constexpr const char* kScreenNames[] = {"Menu", "Setup", "Seed", "BlindSelect", "Table", "CashOut", "Shop", "Won", "GameOver", "Deck", "Pack", "RunInfo", "Collection"};
// By Pad::Button value; tools/dbg.py has the same list.
constexpr const char* kPadNames[16] = {"Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left",
                                       "L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square"};

// The 12 buttons of a seed code, in digit order (changing the order changes every code).
// glyph: 7 rows of 7 pixels; none = the name is written out.
struct PadIcon { Pad::Button button; psyqo::Color colour; uint8_t glyph[7]; };
constexpr PadIcon kPadIcons[seedcode::kButtons] = {
    {Pad::Button::Up, kText, {0x08, 0x1c, 0x3e, 0x7f, 0x1c, 0x1c, 0x1c}},
    {Pad::Button::Down, kText, {0x1c, 0x1c, 0x1c, 0x7f, 0x3e, 0x1c, 0x08}},
    {Pad::Button::Left, kText, {0x08, 0x18, 0x3f, 0x7f, 0x3f, 0x18, 0x08}},
    {Pad::Button::Right, kText, {0x08, 0x0c, 0x7e, 0x7f, 0x7e, 0x0c, 0x08}},
    {Pad::Button::Triangle, rgb(0x3fd0a0), {0x08, 0x08, 0x14, 0x14, 0x22, 0x22, 0x7f}},
    {Pad::Button::Circle, rgb(0xff6666), {0x1c, 0x22, 0x41, 0x41, 0x41, 0x22, 0x1c}},
    {Pad::Button::Cross, rgb(0x7faaff), {0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41}},
    {Pad::Button::Square, rgb(0xff8fd0), {0x7f, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f}},
    {Pad::Button::L1, kText, {}}, {Pad::Button::R1, kText, {}}, {Pad::Button::L2, kText, {}}, {Pad::Button::R2, kText, {}}};
constexpr int kIcon = 11;  // icon size at scale 1
// docs/controls.md 3.1: the pad pips from gamepad_ui.png (assets.h kPipTexels), in page 4's free strip left of the font;
// their CLUTs on row 254 after the art cache's. By Pad::Button: the strip's column, -1 for none.
constexpr int kPipX = 832, kPipY = 192, kPipClutX = 672, kPipClutY = 254;
constexpr int8_t kPipCol[16] = {9, -1, -1, 8, -1, -1, -1, -1, 6, 7, 4, 5, 3, 1, 0, 2};

constexpr int kNoteTime = 45;  // frames for each note
constexpr int kRoundEnd = 40;  // frames between the last hand's total and the end of the round
constexpr int kCardBeat = 45;  // frames for each beat of the scoring: card_eval_status_text's 0.6 s x 1.25
// The hand's total (G.FUNCS.evaluate_play's end): 0.4 s, then chips and mult go to 0 and the total shows; 0.8 s later it
// counts down into the round score over 0.5 s.
constexpr int kTotalShow = 24, kTotalMove = 72, kTotalLen = 102, kAfterTotal = 18;

// The pop: a fast sine wobble of the size that dies off cubically over 0.4 s (engine/moveable.lua's juice)
// (amt 0.12 here), as % of the card size, one entry per frame.
// The size wobble at frame f of its 0.4 s, as a percent of the size (engine/moveable.lua).
// ...and its turn, a slower sine that dies off quadratically, in raw angle units (1024 = pi) for r in the same units.
int juiceTurn(int f, int r) {
    if (f < 0 || f >= 24) return 0;
    const int k = 24 - f;
    return r * (isin(222 * f) * k * k / 576) / 4096;  // 40.8 rad/s = 222 raw a frame
}
int juice(int f, int amount = 12) {
    if (f < 0 || f >= 24) return 0;
    const int k = 24 - f;  // 24 x (1 - t/0.4)
    return amount * (isin(276 * f) * k * k / 576) * k / 24 / 4096;  // 50.8 rad/s = 276 raw a frame
}

// Run setup focus rows, top to bottom.
enum Focus { kFocusDeck, kFocusStake, kFocusSeeded, kFocusPlay, kFocusBack, kFocusCount };
constexpr const char* kFocusNames[] = {"Deck", "Stake", "Seeded", "Play", "Back"};

// The debug log: lines on the TTY, stamped with the frame. `tools/dbg.py log` shows them.
#define LOG(f, ...) ramsyscall_printf("[%d/%d] " f "\n", int(m_frames), int(m_real), ##__VA_ARGS__)  // game frames / vsyncs

// A swirl colour for two weighted layers: a level up, for what their rounding loses, and marked so that the second one adds.
uint16_t swirlLift(uint16_t c) {
    uint16_t out = 0x8000;
    for (int s = 0; s < 15; s += 5) { const int v = (c >> s & 31) + 1; out |= uint16_t((v > 31 ? 31 : v) << s); }
    return out;
}
static const char* currently(const char* text, const char* now, int at, double v);  // the current-value line filled in
static const char* find(const char* s, const char* what);  // strstr
class MainScene final : public psyqo::Scene {
    void start(StartReason) override;
    void frame() override;
    void onEvent(const Pad::Event& e);
    void deal();

    void rect(int x, int y, int w, int h, psyqo::Color c);
    // tinyfont: 5px capitals at scale 1 (labels), 10px at scale 2 (headings, numbers).
    // bold: each glyph twice, 1 px apart (the original's m6x11 reads heavier than tinyfont); scale >= 2 only, at 1 the gaps close
    void text(int x, int y, const char* s, psyqo::Color c = kText, int scale = 2, bool shadow = CRT, bool bold = false);  // CRT: a dark shadow, so thin strokes survive the TV's blur
    void roundRect(int x, int y, int w, int h, psyqo::Color c);
    // fade < 0: opaque. 0..1: a materialize/dissolve-in, stepped through the GPU blend modes.
    void quad(psyqo::PrimPieces::TPageAttr tpage, int clutY, int u, int v, int uw, int vh, int x, int y, int w, int h,
              int fade = -1, int fadeLen = 1);
    // uw x vh texels at (u, v) of a page, drawn at w x h.
    void sprite(int page, int u, int v, int uw, int vh, int x, int y, int w, int h, int fade = -1, int fadeLen = 1);
    void card(int i, int x, int y, int w = kCardW, int h = kCardH, int fade = -1, int fadeLen = 1) {
        sprite(i / 6, (i % 6) % 3 * kCardW, (i % 6) / 3 * kCardH, kCardW, kCardH, x, y, w, h, fade, fadeLen);
    }
    // ---- B10: editions, as docs/edition-effects.md lays out ----
    static Fx fx(const run::Card& c, int kick = 0, bool hover = false) { return {uint8_t(c.edition), c.debuffed, c.age, int16_t(kick), hover}; }
    static Fx fx(const run::Joker& j, int kick = 0, bool hover = false) {  // the Joker that is sold for a copy gets the Voucher's shine (card.lua:4440)
        return {uint8_t(j.edition == run::Edition::None && j.id == run::J_137 ? kVoucherFx : uint8_t(j.edition)), j.debuffed, j.age, int16_t(kick), hover,
                uint8_t(j.eternal | j.perishable << 1 | j.rental << 2)};
    }
    static Fx itemFx(run::Set set) { return set == run::Set::Spectral ? shine(kBoosterFx, 0) : Fx{}; }  // as packs (card.lua:4449)
    static Fx shine(uint8_t ed, int uid) { return {ed, false, uint16_t(uid), 0, false}; }
    // The tilt of the card being drawn (Card:draw's tilt_var, dissolve.fs's vertex shader): how much bigger it gets per px
    // along x and y, 1/65536. shortcut: the original's is under 1 px at this size, so it is stronger here to show at all
    static inline int s_tiltX = 0, s_tiltY = 0;
    void tilt(const Fx& f) {
        const int k = f.still ? 0 : f.hover ? 130 : f.uid ? 40 : 0;
        // ambient_tilt: each card circles at its own speed, 1.56 to 2.56 rad/s
        const int a = k ? int(m_real % 20480) * (85 + f.uid * 37 % 54) / 10 + f.uid * 241 : 0;
        s_tiltX = k * icos(a) / 4096, s_tiltY = k * isin(a) / 4096;
    }
    // Card:hover: the focused card pops a little and stays 5% bigger. key: which card, whatever tells them apart.
    int m_hoverKey = -1;
    uint32_t m_hoverAt = 0;
    void pose(const Fx& f, int key, int& w, int& h, int& rot) {
        tilt(f);
        if (!f.hover) return;
        if (key != m_hoverKey) m_hoverKey = key, m_hoverAt = m_real;
        const int t = int(m_real - m_hoverAt), grow = (t < 6 ? 5 * t / 6 : 5) + juice(t, 5);
        w += w * grow / 100, h += h * grow / 100, rot += juiceTurn(t, key & 1 ? 8 : -8);
    }
    // The point (dx, dy) of a card centred on (cx, cy), turned (c, sn: its cos and sin, 1/4096) and tilted.
    static psyqo::Vertex place(int cx, int cy, int dx, int dy, int c, int sn) {
        const int k = 4096 + ((dx * s_tiltX + dy * s_tiltY) >> 4);
        const int x = ((dx * c - dy * sn) >> 6) * (k >> 2), y = ((dx * sn + dy * c) >> 6) * (k >> 2);  // 1/65536
        return {{.x = int16_t(cx + ((x + 32768) >> 16)), .y = int16_t(cy + ((y + 32768) >> 16))}};
    }
    // q shows the w x h texels at (u, v). Turned or tilted, its far edges would reach into what is packed beside them: 1 less.
    static void texels(psyqo::Prim::TexturedQuad& q, int u, int v, int w, int h, int rot) {
        if (rot || s_tiltX || s_tiltY) w--, h--;
        q.uvA = {.u = uint8_t(u), .v = uint8_t(v)}, q.uvB = {.u = uint8_t(u + w), .v = uint8_t(v)};
        q.uvC.u = uint8_t(u), q.uvC.v = uint8_t(v + h), q.uvD.u = uint8_t(u + w), q.uvD.v = uint8_t(v + h);
    }
    // Card:draw's shadow: the card's own shape at 0.3 black, further down the higher it is off the table and, by its place
    // on the screen, to the side (Moveable's shadow_parrallax). shortcut: 0.3 of the felt taken away, so fainter on white
    static constexpr int kMaskClutX = 256, kMaskClutY = kClutY, kShadowClut = 32;  // 4 CLUTs a row: 16 marks, 16 edges, the shadow
    static psyqo::PrimPieces::ClutIndex maskClut(int i) { return {uint16_t(kMaskClutX / 16 + i % 4), uint16_t(kMaskClutY + i / 4)}; }
    static void shadow(psyqo::Prim::TexturedQuad q, int high) {
        const int dx = -((q.pointA.x + q.pointD.x) / 2 - 160) * high * 24 / 16000, dy = (high * 24 + 50) / 100;
        for (psyqo::Vertex* v : {&q.pointA, &q.pointB, &q.pointC, &q.pointD}) v->x = int16_t(v->x + dx), v->y = int16_t(v->y + dy);
        q.setColor(grey(0x80)).setSemiTrans();
        q.tpage.set(psyqo::Prim::TPageAttr::FullBackSubFullFront);
        q.clutIndex = maskClut(kShadowClut);
        viewer.gpu().sendPrimitive(q);
    }
    // q, already in place, shows layer i.
    static psyqo::Prim::TexturedQuad& showLayer(psyqo::Prim::TexturedQuad& q, int i, int rot) {
        const Layer& l = kLayer[i];
        q.tpage = {};
        q.tpage.setPageX(5 + 2 * (l.page % 5)).setPageY(l.page / 5).set(psyqo::Prim::TPageAttr::Tex8Bits);
        q.clutIndex = psyqo::PrimPieces::ClutIndex(kSmallClutX / 16, kSmallClutY);
        texels(q, l.u, l.v, l.w, l.h, rot);
        return q;
    }
    // A small layer (assets.h kLayer) of a w x h card centred on (cx, cy), turned by rot (1/1024ths of pi): its place
    // in the 36 x 48 frame, scaled. tint: texture colour scale, 0x80 = as drawn, more = brighter.
    static psyqo::Prim::TexturedQuad layerQuad(int i, int cx, int cy, int w, int h, int rot, psyqo::Color tint) {
        const Layer& l = kLayer[i];
        const int c = icos(rot), sn = isin(rot);
        psyqo::Prim::TexturedQuad q(tint);
        auto at = [&](int px, int py) { return place(cx, cy, -w / 2 + px * w / kSmallW, -h / 2 + py * h / kSmallH, c, sn); };
        q.pointA = at(l.dx, l.dy), q.pointB = at(l.dx + l.w, l.dy), q.pointC = at(l.dx, l.dy + l.h), q.pointD = at(l.dx + l.w, l.dy + l.h);
        return showLayer(q, i, rot);
    }
    void smallCardRot(int i, int cx, int cy, int w, int h, int rot, psyqo::Color tint = grey(0x80)) {
        s_tiltX = s_tiltY = 0;
        viewer.gpu().sendPrimitive(layerQuad(i, cx, cy, w, h, rot, tint));
    }
    // The run's deck back (card-layers.md 4.7); a locked deck's in the menu.
    // A challenge run's is the challenge deck's, 15.
    int back() const { return kBackLayer + (m_run.challenge != run::kNoChallenge ? 15 : !m_book.locked(prof::kDeck, m_deck) ? m_deck : 16); }
    // docs/customize-deck.md: get_front_spriteinfo. A J, Q or K in the art chosen for its suit, unless that is the default
    // or the art isn't in (no disc). skins.bin sits in g_bank past what the pages, then these, unpack into.
    // In VRAM they take the places of full-size cards nothing draws, on pages with neither the menu's ace nor a default
    // face: the small ones in page 2, a suit's three side by side, two suits a row; the menu's big ones at the top of
    // page 0. Their CLUTs: the rows of pages 2 and 7, and page 0's.
    static constexpr int kSkinPage = 2, kSkinBigClut = kClutY;
    static constexpr int skinClutY(int suit) { return kClutY + (suit < 2 ? 2 : 7); }
  public:
    static constexpr int kSkinRam = 61440;
  private:
    static_assert(kSkinRam >= kPageW * kPageH && kSkinRam + kSkinSectors * 2048 <= snd::kBankSize && kSkins == prof::kSkinChoices);
  public:
    // Past the face cards' art, more of g_bank is free once the effects are in sound RAM: m_mo and m_outro, set in createScene.
    // And the run itself (createScene makes it there): 18 KB that would otherwise be in the RAM the stack and heap share.
    static constexpr int kFarAt = kSkinRam + kSkinSectors * 2048, kOutroAt = kFarAt + run::kMaxCards * 12,
                         kRunAt = (kOutroAt + int(sizeof(run::Jokers)) + 7) & ~7;
    static_assert(kFarAt % 4 == 0 && kRunAt + sizeof(run::Run) <= snd::kBankSize && alignof(run::Run) <= 8);
  private:
    static const uint8_t* skinFile() { return g_bank + kSkinRam; }
    bool m_skinsIn = false;
    int m_bigSkin = -1;  // what the big ones show: suit * 16 + choice * 2 + contrast
    int skinOf(int suit) const { return m_skinsIn ? m_book.p.skin[suit] : 0; }
    // The 16 colours of a front (suit * 13 + rank - 2) in its chosen art, null if it has none: then it's as in kLayer.
    const uint16_t* skinClut(int front) const {
        const int suit = front / 13, face = front % 13 - 9, n = front < 0 || face < 0 || face > 2 ? 0 : skinOf(suit);
        return n ? reinterpret_cast<const uint16_t*>(skinFile() + 4) + (((suit * (kSkins - 1) + n - 1) * 2 + m_book.p.highContrast) * 3 + face) * 16 : nullptr;
    }
    void showFront(psyqo::Prim::TexturedQuad& q, int front, int rot) const {  // q: a whole card, which every front fills
        showLayer(q, kFrontLayer + front, rot);
        if (!skinClut(front)) return;
        const int suit = front / 13, u = (suit & 1) * 3 * kSmallW + (front % 13 - 9) * kSmallW, v = suit / 2 * kSmallH;
        q.tpage = {};
        q.tpage.setPageX(5 + 2 * kSkinPage).setPageY(0).set(psyqo::Prim::TPageAttr::Tex8Bits);
        q.clutIndex = psyqo::PrimPieces::ClutIndex(0, skinClutY(suit));
        texels(q, u, v, kSmallW, kSmallH, rot);
    }
    static void unpackSkin(int suit, int n, int part) {  // into g_bank. part: 0 the big ones, 1 small, 2 small in high contrast
        const uint32_t* at = kSkinAt + (suit * (kSkins - 1) + n - 1) * 3 + part;
        lz4_decompress_block(skinFile() + at[0], skinFile() + at[1], g_bank);
    }
    static void skinUp(const void* from, int x, int y, int w, int h) {
        viewer.gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(from), psyqo::Rect{.pos = {{.x = int16_t(x), .y = int16_t(y)}}, .size = {{.w = int16_t(w), .h = int16_t(h)}}});
    }
    void uploadSkins() {
        for (int s = 0; s < 4; s++) {
            if (!skinOf(s)) continue;
            unpackSkin(s, skinOf(s), 1 + m_book.p.highContrast);
            skinUp(g_bank, 320 + 128 * kSkinPage + (s & 1) * 3 * kSmallW / 2, s / 2 * kSmallH, 3 * kSmallW / 2, kSmallH);
            skinUp(skinClut(s * 13 + 9), skinBlock(s) * 16, skinClutY(s), 48, 1);
        }
    }
    void uploadBigSkin() {  // for Customize Deck's tab, once per choice
        const int s = customSuit(), n = skinOf(s), key = s * 16 + n * 2 + m_book.p.highContrast;
        if (!n || key == m_bigSkin) return;
        unpackSkin(s, n, 0);
        skinUp(g_bank + m_book.p.highContrast * 512, 0, kSkinBigClut, 256, 1);
        skinUp(g_bank + 1024, 320, 0, kSkinBigW / 2, kSkinBigH);
        m_bigSkin = key;
    }
    // A point at (pu, pv) / den of q's card, its corners as drawn.
    static psyqo::Vertex corner(const psyqo::Prim::TexturedQuad& q, int pu, int pv, int den) {
        return cornerAt(q, pu * 4096 / den, pv * 4096 / den);
    }
    // The same in 1/4096, with no division: an edition's cells ask for hundreds a frame.
    static psyqo::Vertex cornerAt(const psyqo::Prim::TexturedQuad& q, int u, int v) {
        const int uv = u * v >> 12;
        auto at = [&](int a, int b, int c, int d) { return int16_t(a + (((b - a) * u + (c - a) * v + (a - b - c + d) * uv + 2048) >> 12)); };
        return {{.x = at(q.pointA.x, q.pointB.x, q.pointC.x, q.pointD.x), .y = at(q.pointA.y, q.pointB.y, q.pointC.y, q.pointD.y)}};
    }
    // dissolve.fs, a pixel at a time, with the GPU's mask bits: burnStart marks the pixels m_burn (0..256) has burnt away,
    // what is drawn next leaves those alone, and burnEnd draws the burning edge. card: the whole card's quad.
    // The mask (uploadMasks): a texel is the fifteenth of the dissolve at which it goes; a CLUT a step tells which show.
    static constexpr int kNoiseX = 816;  // page 8's free strip, right of its cards
    int burnStep() const { return m_burn * 15 / 256; }
    static void noise(psyqo::Prim::TexturedQuad q, int clut) {
        q.tpage = {};
        q.tpage.setPageX(12).setPageY(1).set(psyqo::Prim::TPageAttr::Tex4Bits).set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        q.clutIndex = maskClut(clut);
        constexpr uint8_t u = (kNoiseX - 768) * 4;
        texels(q, u, 0, kSmallW, kSmallH, 1);
        viewer.gpu().sendPrimitive(q);
    }
    void burnStart(psyqo::Prim::TexturedQuad card) {
        psyqo::Prim::TPage add;
        add.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        viewer.gpu().sendPrimitive(add);
        psyqo::Prim::Quad clear(grey(0));  // adds black: the colours stay, the mask bits go
        clear.setSemiTrans();
        clear.pointA = card.pointA, clear.pointB = card.pointB, clear.pointC = card.pointC, clear.pointD = card.pointD;
        viewer.gpu().sendPrimitive(clear);
        card.setSemiTrans();
        noise(card, burnStep());
        viewer.gpu().sendPrimitive(psyqo::Prim::MaskControl(psyqo::Prim::MaskControl::Test::Yes));
    }
    void burnEnd(psyqo::Prim::TexturedQuad card) {
        card.setColor(m_burnEdge).setOpaque();
        noise(card, 16 + burnStep());
        viewer.gpu().sendPrimitive(psyqo::Prim::MaskControl());
    }
    psyqo::Color burnTint(psyqo::Color t) const { return m_burn < 0 ? t : mixColour(t, darken(m_burnEdge), m_burn * 6 / 10); }  // dissolve.fs: 0.6 of the way to the edge's colour
  public:
    static void uploadMasks() {  // g_bank: scratch, as for the pages
        // dissolve.fs's res <= adjusted_dissolve, 1/4096, with its burning borders. t = kDissolveT: its time x 10
        const Drift o = drift(sh::kDissolveT * 16);
        __builtin_memset(g_bank, 0, kSmallW / 2 * kSmallH);
        for (int i = 0; i < kSmallW * kSmallH; i++) {
            const int u = i % kSmallW * 3061 / kSmallW, v = i / kSmallW * 4096 / kSmallH;  // the card is 71/95 wide in the shader's units
            const int res = 2048 + cosR((field(u, v, 219, o) - 2048) * sh::kDissolvePi / 100) / 2, x = u < 819 ? 819 - u : 0, y = v < 819 ? 819 - v : v > 3277 ? v - 3277 : 0;
            int t = 1;
            for (; t < 15 && res - (x + y) * (5 + t / 3) / 15 * t > t * t * (45 - 2 * t) * sh::kStretch / 1000 - sh::kDrop; t++);  // dissolve.fs's stretched smoothstep of t / 15
            g_bank[i / 2] |= t << i % 2 * 4;
        }
        skinUp(g_bank, kNoiseX, 256, kSmallW / 4, kSmallH);
        for (int i = 0; i <= kShadowClut; i++) {
            alignas(4) uint16_t c[16] = {};
            const int t = i % 16, wide = t < 8 ? t : 15 - t;  // the edge: 0.8 of the way to the nearer end, its first 0.5 dark
            for (int e = 1; e < 16; e++)
                if (i == kShadowClut) c[e] = 0x8000 | 3 << 10 | 4 << 5 | 2;  // 0.3 of the felt
                else if (i < 16) c[e] = e <= t ? 0x8000 : 0;
                else if (t && e > t && (e - t) * 10 <= 8 * wide) c[e] = (e - t) * 2 <= wide ? 0x0c63 : 0x4210;
            skinUp(c, kMaskClutX + i % 4 * 16, kMaskClutY + i / 4, 16, 1);
        }
    }
  private:
    // A playing card as Card:draw stacks it (card-layers.md 2.1, 4.2): center, front (not on Stone), the edition over
    // both, the seal (Gold's with the voucher shine, by x), the debuff cross over all. Face down: the back alone.
    void runCard(const run::Card& c, int cx, int cy, int w, int h, int rot, psyqo::Color tint, Fx f) {
        pose(f, c.suit * 13 + c.rank + f.uid * 64, w, h, rot);
        tint = burnTint(tint);
        psyqo::Prim::TexturedQuad whole = layerQuad(kCenterLayer, cx, cy, w, h, rot, tint);
        if (f.high && m_burn < 100 && (c.faceDown || c.enhancement != run::Enhancement::Glass)) shadow(whole, f.high);
        if (c.faceDown) return viewer.gpu().sendPrimitive(showLayer(whole, back(), rot));
        const bool stone = c.enhancement == run::Enhancement::Stone;
        const int front = c.suit * 13 + c.rank - 2;
        psyqo::Prim::TexturedQuad q[2] = {whole, whole};  // centers and backs fill the card
        showLayer(q[0], kCenterLayer + int(c.enhancement), rot);
        if (!stone) showFront(q[1], front, rot);
        if (c.enhancement == run::Enhancement::Glass)  // its inside entries have STP set: they blend, the rim doesn't
            q[0].setSemiTrans().tpage.set(psyqo::Prim::TPageAttr::HalfBackAndHalfFront);
        const int n = stone ? 1 : 2;
        if (m_burn >= 0) {  // dissolving or burning in: no edition, seal or cross
            burnStart(whole);
            for (int i = 0; i < n; i++) viewer.gpu().sendPrimitive(q[i]);
            burnEnd(whole);
            if (m_burn < 230) spark(cx, cy, w / 2, h / 2, m_burnEdge);
            return;
        }
        EdSlot* s = edDraw(f, rot, true, int(c.enhancement) * 64 + (stone ? 0 : front + 1), q, n);
        if (c.seal != run::Seal::None) {
            constexpr int kTurn = 25736;  // 2 pi in 1/4096
            const int phase = (edX(f, rot) % kTurn + kTurn) % kTurn;
            psyqo::Prim::TexturedQuad o = layerQuad(c.seal == run::Seal::Gold ? kGoldShineLayer + phase * kShineSteps / kTurn : kSealLayer + int(c.seal) - 1,
                                                    cx, cy, w, h, rot, tint);
            // at (14/71, 15/95) of the card, 27/71 x 27/95 of it (card.lua's seal sprite offsets)
            o.pointA = corner(q[0], 14 * 95, 15 * 71, 71 * 95), o.pointB = corner(q[0], 41 * 95, 15 * 71, 71 * 95);
            o.pointC = corner(q[0], 14 * 95, 42 * 71, 71 * 95), o.pointD = corner(q[0], 41 * 95, 42 * 71, 71 * 95);
            viewer.gpu().sendPrimitive(o);
        }
        edCross(f, true, s, q, n);
    }
    // The shaders' x (card.lua:4349), 1/4096: a second adds 1/28, the card's turn 3x, its juice 20x, hovering 0.3.
    int edX(const Fx& f, int rot) const {
        return int(m_real / 1680 * 4096 + m_real % 1680 * 4096 / 1680) + rot * 38 + f.kick * 251 + (f.hover ? 1229 : 0);
    }
    // Trig on 1/4096 radians, giving 1/4096. 32-bit: keep |r| under 13 million.
    static int cosR(int r) { return icos(r * 163 >> 11 & 2047); }
    static int sinR(int r) { return isin(r * 163 >> 11 & 2047); }
static int isqrt(int v) {
        int r = 0;
        for (int b = 1 << 30; b; b >>= 2) if (v >= r + b) v -= r + b, r = (r >> 1) + b; else r >>= 1;
        return r;
    }
    // 4.5: the field of holo.fs and polychrome.fs. Its three offsets depend only on t16 (time, 1/16 s), so once a card
    // update; then per cell at (pu, pv) (1/4096 of the card), scale 250 or 50. Lengths in 1/16, the result in 1/4096.
    struct Drift { int x1, y1, x2, y2, x3, y3; };
    static Drift drift(int t16) {
        t16 %= 400000;  // keeps t16 x 5224 in 32 bits; a jump once in 7 hours
        auto a = [&](int k) { return t16 * k / 1000; };  // k = 256000 / divisor: t / divisor in 1/4096 rad
        return {50 * sinR(-a(sh::kField[0])) / 256, 50 * cosR(-a(sh::kField[1])) / 256, 50 * cosR(a(sh::kField[2])) / 256,
                50 * cosR(a(sh::kField[3])) / 256, 50 * sinR(-a(sh::kField[4])) / 256, 50 * sinR(-a(sh::kField[5])) / 256};
    }
    static int field(int pu, int pv, int scale, const Drift& o) {
        const int px = (pu - 2048) * scale / 256, py = (pv - 2048) * scale / 256;
        const int x1 = px + o.x1, y1 = py + o.y1, x2 = px + o.x2, y2 = py + o.y2, x3 = px + o.x3, y3 = py + o.y3;
        auto r = [](int v16, int k) { return v16 * k / 1000; };  // k = 256000 / divisor
        return (4096 + cosR(r(isqrt(x1 * x1 + y1 * y1), sh::kField[6])) + sinR(r(isqrt(x2 * x2 + y2 * y2), sh::kField[7])) * cosR(r(y2, sh::kField[8])) / 4096 +
                cosR(r(isqrt(x3 * x3 + y3 * y3), sh::kField[9])) * sinR(r(x3, sh::kField[10])) / 4096) / 2;
    }
    // HSL in integers: h in 1/4096 of a turn, s, l and channels 0..4096.
    struct Hsl { int h, s, l; };
    static Hsl toHsl(int r, int g, int b) {
        const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b), d = hi - lo;
        Hsl o{0, 0, (hi + lo) / 2};
        if (!d) return o;
        o.s = o.l < 2048 ? d * 4096 / (hi + lo) : d * 4096 / (8192 - hi - lo);
        const int h6 = hi == r ? (g - b) * 4096 / d : hi == g ? (b - r) * 4096 / d + 8192 : (r - g) * 4096 / d + 16384;
        o.h = (h6 / 6 % 4096 + 4096) % 4096;
        return o;
    }
    static void fromHsl(Hsl c, int& r, int& g, int& b) {
        if (c.s <= 0) { r = g = b = c.l; return; }
        const int t = c.l < 2048 ? c.s * c.l / 4096 + c.l : c.s + c.l - c.s * c.l / 4096, s = 2 * c.l - t;
        auto hue = [&](int h) {
            const int hs = (h % 4096 + 4096) % 4096 * 6;
            return hs < 4096 ? (t - s) * hs / 4096 + s : hs < 12288 ? t : hs < 16384 ? (t - s) * (16384 - hs) / 4096 + s : s;
        };
        r = hue(c.h + 1365), g = hue(c.h), b = hue(c.h - 1365);
    }
    static void rgb12(uint16_t c, int& r, int& g, int& b) { r = (c & 31) * 4096 / 31, g = (c >> 5 & 31) * 4096 / 31, b = (c >> 10 & 31) * 4096 / 31; }
    static uint16_t pack12(uint16_t c, int r, int g, int b) {
        auto q = [](int v) { return v <= 0 ? 0 : v >= 4096 ? 31 : (v * 31 + 2048) >> 12; };
        const uint16_t o = uint16_t((c & 0x8000) | q(b) << 10 | q(g) << 5 | q(r));
        return o ? o : 0x8000;  // 0 would be see-through
    }
    // The still recolourings, once a card (constants from foil.fs and debuff.fs). band = false: the foil's cool cast.
    // band = true: the debuff band, pulled toward red and darkened.
    static uint16_t still(uint16_t c, bool band) {
        if (!(c & 0x7fff)) return c;
        int r, g, b, nr, ng, nb;
        rgb12(c, r, g, b);
        if (!band) {
            const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            const int floor = 4096 - lo > sh::kFoilFloor ? 4096 - lo : sh::kFoilFloor, d = hi < floor ? hi : floor;
            return pack12(c, r - sh::kFoilDim * (r > d ? d : r) / 10, g - sh::kFoilDim * (g > d ? d : g) / 10, b);
        }
        Hsl h = toHsl(r * sh::kDebKeep / 10 + sh::kDebRed, g * sh::kDebKeep / 10, b * sh::kDebKeep / 10);
        h.h = 0, h.s = sh::kDebSat, h.l = h.l * sh::kDebLight / 10;
        fromHsl(h, nr, ng, nb);
        return pack12(c, nr, ng, nb);
    }
    // The moving ones, split so the HSL work runs once a colour and a cell only turns the hue.
    // Holo: halfway to blue, s x 1.3, l pulled to 0.4 .. 1; then hue + res, x (0.9, 0.8, 1.2), mixed in by d.
    // Polychrome: r and g a little desaturated, s raised to at most 0.6, l kept; then hue + its offset.
    struct Pre { uint16_t c; int r, g, b, h, t, s, d; };
    static Pre prep(uint16_t c, bool holo) {
        Pre p{c, 0, 0, 0, 0, 0, 0, 0};
        if (!(c & 0x7fff)) return p;
        rgb12(c, p.r, p.g, p.b);
        const int hi = p.r > p.g ? (p.r > p.b ? p.r : p.b) : (p.g > p.b ? p.g : p.b), lo = p.r < p.g ? (p.r < p.b ? p.r : p.b) : (p.g < p.b ? p.g : p.b);
        Hsl h;
        if (holo) {
            h = toHsl(p.r / 2, p.g / 2, p.b / 2 + 2048);
            h.s = h.s * sh::kHoloSat / 10 > 4096 ? 4096 : h.s * sh::kHoloSat / 10, h.l = h.l * sh::kHoloLight / 10 + sh::kHoloFloor;
            p.d = 819 + 3 * (hi - lo) / 10 + hi / 10;
        } else {
            const int sat = 4096 - ((sh::kPolySpan - (hi - lo)) / 20 > 0 ? (sh::kPolySpan - (hi - lo)) / 20 : 0);
            h = toHsl(p.r * sat >> 12, p.g * sat >> 12, p.b);
            h.s = h.s + 2048 < sh::kPolyMax ? h.s + 2048 : sh::kPolyMax;
        }
        p.h = h.h, p.t = h.l < 2048 ? (h.s * h.l >> 12) + h.l : h.s + h.l - (h.s * h.l >> 12), p.s = 2 * h.l - p.t;
        return p;
    }
    static uint16_t turn(const Pre& p, int off, bool holo) {
        if (!(p.c & 0x7fff)) return p.c;
        auto hue = [&](int h) {
            const int hs = (h & 4095) * 6;
            return hs < 4096 ? ((p.t - p.s) * hs >> 12) + p.s : hs < 12288 ? p.t : hs < 16384 ? ((p.t - p.s) * (16384 - hs) >> 12) + p.s : p.s;
        };
        const int h = p.h + off, r = hue(h + 1365), g = hue(h), b = hue(h - 1365);
        if (!holo) return pack12(p.c, r, g, b);
        return pack12(p.c, p.r + ((r * 9 / 10 - p.r) * p.d >> 12), p.g + ((g * 8 / 10 - p.g) * p.d >> 12), p.b + ((b * 12 / 10 - p.b) * p.d >> 12));
    }
    // A card's recoloured CLUTs, kept while it's on screen. Playing cards (8bpp): two per row 496..511 (x 0 and 480), its
    // cells' CLUTs 16 apart, overlapping: center and front each use one 16-entry block of kSmallClut, the centers'
    // 7 blocks from the fronts' (png2psx.py pack_layers), and only those entries are written. Art (4bpp):
    // one per row 240..253 from x 320, cells 16 apart. Cell kBand holds the debuff band.
    struct EdSlot {
        uint16_t uid;
        uint8_t ed;
        bool debuff;
        int16_t src;  // center * 64 + front + 1 (0: Stone, no front), or the art tile (kNegative set if so)
        int16_t stride;
        int x;
        uint32_t used = 0, done = 0;  // the frame it was last drawn; the frame its CLUTs were last written (0: never)
        bool kicked;
    };
    static constexpr int kCardEd = 32, kArtEd = 14, kEdCardY = 496, kEdArtY = 240, kEdArtX = 320, kEdOverY = 255;
    static constexpr int kCardBand = 6, kArtBand = 35;  // art: x 320 + 36 x 16 stays left of the shine frames (x 960)
    static constexpr int kEdHalf = 480;  // two cards a row: x 0 and 480, each 7 cells x 16 + 256 = 352 wide
    EdSlot m_edCard[kCardEd], m_edArt[kArtEd];
    static int edClutX(bool card, int k) { return card ? k % 2 * kEdHalf : kEdArtX; }
    static int edClutY(bool card, int k) { return card ? kEdCardY + k / 2 : kEdArtY + k; }
    static void edGrid(const Fx& f, bool card, int& gx, int& gy) {
        gx = gy = 1;
        if (f.ed == kHoloFx) gx = card ? 2 : 5, gy = card ? 3 : 7;
        else if (f.ed == kPolyFx) gx = card ? 2 : 3, gy = card ? 3 : 4;
    }
    EdSlot* edSlot(bool card, const Fx& f, int src, int x) {
        EdSlot* pool = card ? m_edCard : m_edArt;
        EdSlot* s = nullptr;
        for (int i = 0; i < (card ? kCardEd : kArtEd); i++) {
            EdSlot& e = pool[i];
            if (e.used && e.uid == f.uid && e.src == src && e.ed == f.ed && e.debuff == f.debuff) { s = &e; break; }
            if (e.used + 1 < m_real && (!s || e.used < s->used)) s = &e;  // not drawn this frame or the last
        }
        if (!s) {  // all taken: share one with the same picture and edition, at its phase (nobody sees it in a crowd)
            for (int i = 0; i < (card ? kCardEd : kArtEd); i++)
                if (pool[i].done && pool[i].src == src && pool[i].ed == f.ed && pool[i].debuff == f.debuff) return pool[i].used = m_real, &pool[i];
            return nullptr;  // shortcut: past 32 different cards or 14 Jokers with editions on screen, the rest show plain
        }
        if (s->uid != f.uid || s->src != src || s->ed != f.ed || s->debuff != f.debuff || !s->used) {
            *s = {f.uid, f.ed, f.debuff, int16_t(src), 16, x, 0, 0, false};
        }
        s->used = m_real, s->x = x, s->kicked = f.kick != 0;
        return s;
    }
    // At the start of a frame, before anything is drawn: the CLUTs of the slots drawn last frame. Foil's cast and the
    // band don't move: written once. Holo and polychrome every 16 frames at rest (x moves 1/28 a second), every 2nd
    // while juiced. At most kEdBudget work a frame (an art holo update is 4, a card's 2, a still one 1), the slots taken in turn.
    // docs/settings-menu.md 3: b_high_contrast_cards. The faces' CLUT entries patched toward 8BitDeck_opt2 (png2psx.py
    // contrast_patch), and the UI's suit colours from gc::SO_1 to gc::SO_2, for the UI's suit colours.
    uint16_t smallColour(int i) const {
        if (m_book.p.highContrast) for (const ClutPatch& c : kContrastPatch) if (c.page == 255 && c.index == i) return c.colour;
        return kSmallClut[i];
    }
    static constexpr uint32_t kSuitSO[2][4] = {{gc::SO_1_Hearts, gc::SO_1_Clubs, gc::SO_1_Diamonds, gc::SO_1_Spades}, {gc::SO_2_Hearts, gc::SO_2_Clubs, gc::SO_2_Diamonds, gc::SO_2_Spades}};  // by Suit: hearts, clubs, diamonds, spades
    uint32_t suitHex(int s) const { return kSuitSO[m_book.p.highContrast][s]; }
    // The peek deck's rows: the suit 30% of the way to the panel (gc::L_BLACK), its zeros 12% of the way on to white.
    psyqo::Color suitRow(int s, bool zero) const {
        const uint32_t h = suitHex(s);
        auto ch = [&](int sh, int panel) { const int v = ((h >> sh & 255) * 7 + panel * 3) / 10; return uint8_t(zero ? v + (255 - v) * 12 / 100 : v); };
        return {{.r = ch(16, gc::L_BLACK >> 16 & 255), .g = ch(8, gc::L_BLACK >> 8 & 255), .b = ch(0, gc::L_BLACK & 255)}};
    }
    void uploadCluts() {  // before anything is drawn, at boot, on each toggle and on a new face card art
        alignas(4) uint16_t buf[256];
        for (int p = 0; p <= kPages; p++) {  // p == kPages: kSmallClut
            const int page = p == kPages ? 255 : p;
            __builtin_memcpy(buf, p == kPages ? kSmallClut : kCluts[p], sizeof(buf));
            bool any = false;
            if (m_book.p.highContrast) for (const ClutPatch& c : kContrastPatch) if (c.page == page) buf[c.index] = c.colour, any = true;
            if (!any && !m_contrastWas) continue;  // nothing changes on this row
            viewer.gpu().uploadToVRAM(buf, psyqo::Rect{.pos = {{.x = int16_t(p == kPages ? kSmallClutX : 0), .y = int16_t(p == kPages ? kSmallClutY : kClutY + p)}},
                                                       .size = {{.w = 256, .h = 1}}});
        }
        m_contrastWas = m_book.p.highContrast;
        m_bigSkin = -1;  // its CLUT row may just have been written
        uploadSkins();
        for (EdSlot& e : m_edCard) e.done = 0;  // the cards' edition cells copied the old colours
    }
    bool m_contrastWas = false;
    static constexpr int kEdBudget = 4;
    int m_edNext = 0;
    void edUpdate() {
        int budget = kEdBudget;
        for (int n = 0; n < kCardEd + kArtEd && budget > 0; n++) {
            const int i = (m_edNext + n) % (kCardEd + kArtEd);
            const bool card = i < kCardEd;
            EdSlot& s = card ? m_edCard[i] : m_edArt[i - kCardEd];
            if (!s.used || s.used + 1 < m_real) continue;
            const bool moves = s.ed == kHoloFx || s.ed == kPolyFx;
            if (s.done && (!moves || m_real - s.done < (s.kicked ? 2u : 16u))) continue;
            edWrite(s, card, card ? i : i - kCardEd);
            s.done = m_real;
            budget -= card ? (moves ? 2 : 1) : s.ed == kHoloFx ? 4 : 2;  // a card's holo or polychrome: two layers, up to 30 entries
            m_edNext = i + 1;
        }
    }
  public:
    // Its cells on their way to VRAM: a slice of kTexels of its own, past the JSON's (createScene checks it).
    static constexpr int kEdBufAt = 2 * save::kMax + 16 * 128 + debug::kJsonMax, kEdBufSize = 960 * 2;  // past the JSON (Viewer::createScene)
  private:
    void edWrite(const EdSlot& s, bool card, int k) {
        uint16_t* const buf = reinterpret_cast<uint16_t*>(const_cast<uint8_t*>(kTexels) + kEdBufAt);
        uint16_t art[16];
        const uint16_t* base = art;
        uint8_t both[32];
        const uint8_t* idx = nullptr;
        const uint16_t* skin = card ? skinClut(s.src % 64 - 1) : nullptr;  // its front's own 16 colours, in a block of the fronts' (9..15)
        auto small = [&](int i) { return skin && i >= 9 * 16 ? skin[i % 16] : smallColour(i); };
        int n = 16;
        if (card) {  // the center's entries, then the front's
            base = kSmallClut, idx = both, n = 0;
            for (int l : {kCenterLayer + s.src / 64, s.src % 64 && !skin ? kFrontLayer + s.src % 64 - 1 : -1})
                for (int e = l < 0 ? 0 : kLayerUsedAt[l]; l >= 0 && e < kLayerUsedAt[l + 1]; e++) both[n++] = kLayerUsed[e];
            const int front = s.src % 64 - 1;
            for (int e = 1; skin && e < 16; e++) both[n++] = uint8_t((skinBlock(front / 13) + front % 13 - 9) * 16 + e);
        } else for (int e = 0; e < 16; e++) art[e] = s.src & kNegative ? negative(kArtCluts[s.src & ~kNegative][e]) : kArtCluts[s.src][e];
        const Fx f{s.ed, s.debuff, s.uid, 0, false};
        int gx, gy;
        edGrid(f, card, gx, gy);
        const int band = card ? kCardBand : kArtBand;
        auto put = [&](int cell, auto colour) {
            uint16_t* out = buf + cell * s.stride;
            for (int e = 0; e < n; e++) out[idx ? idx[e] : e] = colour(e, idx ? small(idx[e]) : base[e]);
        };
        if (s.ed == kFoilFx) put(0, [](int, uint16_t c) { return still(c, false); });
        if (s.ed == kHoloFx || s.ed == kPolyFx) {
            const bool holo = s.ed == kHoloFx;
            Pre pre[32];
            for (int e = 0; e < n; e++) pre[e] = prep(idx ? small(idx[e]) : base[e], holo);
            const int y16 = int(m_real % 1500000 * 16 / 60);  // y in 1/16 s; wraps every 7 hours
            const int t16 = y16 * (holo ? sh::kHoloTime : sh::kPolyTime) + y16 * (holo ? sh::kHoloTimeK : sh::kPolyTimeK) / 1000 + s.uid * 108 % 3000 * 16;  // the shader's y factor + time
            const Drift o = drift(t16);
            const int x = s.x % sh::kHuePeriod;  // the hue wave repeats every kHuePeriod (2 pi / its frequency, 1/4096)
            for (int c = 0; c < gx * gy; c++) {
                const int fv = field((c % gx * 2 + 1) * 2048 / gx, (c / gx * 2 + 1) * 2048 / gy, holo ? 250 : 50, o);
                const int res = 2048 + cosR(x * sh::kHueFreq / 1000 + (fv - 2048) * 3217 / 1024) / 2;
                const int off = holo ? res : res + int(m_real % sh::kPolyYPeriod * 4096 / sh::kPolyYPeriod);  // polychrome: + its slow y drift
                put(c, [&](int e, uint16_t) { return turn(pre[e], off, holo); });
            }
        }
        if (s.debuff) put(band, [](int, uint16_t c) { return still(c, true); });
        for (int c = 0; c <= band; c++) buf[c * 16] = 0;  // entry 0, see-through: no layer's block uses these
        const int w = card ? band * s.stride + 256 : (band + 1) * 16;
        viewer.gpu().uploadToVRAM(buf, psyqo::Rect{.pos = {{.x = int16_t(edClutX(card, k)), .y = int16_t(edClutY(card, k))}},
                                                   .size = {{.w = int16_t(w), .h = 1}}});
    }
    // The part p (corners in 1/den of q) of q, its texels with it.
    static void part(psyqo::Prim::TexturedQuad& o, const psyqo::Prim::TexturedQuad& q, const int (&p)[4][2], int den) {
        const int u0 = q.uvA.u, v0 = q.uvA.v, u1 = q.uvD.u, v1 = q.uvD.v;
        o.pointA = corner(q, p[0][0], p[0][1], den), o.pointB = corner(q, p[1][0], p[1][1], den);
        o.pointC = corner(q, p[2][0], p[2][1], den), o.pointD = corner(q, p[3][0], p[3][1], den);
        o.uvA = {.u = uint8_t(u0 + (u1 - u0) * p[0][0] / den), .v = uint8_t(v0 + (v1 - v0) * p[0][1] / den)};
        o.uvB = {.u = uint8_t(u0 + (u1 - u0) * p[1][0] / den), .v = uint8_t(v0 + (v1 - v0) * p[1][1] / den)};
        o.uvC.u = uint8_t(u0 + (u1 - u0) * p[2][0] / den), o.uvC.v = uint8_t(v0 + (v1 - v0) * p[2][1] / den);
        o.uvD.u = uint8_t(u0 + (u1 - u0) * p[3][0] / den), o.uvD.v = uint8_t(v0 + (v1 - v0) * p[3][1] / den);
    }
    // Draws the layers q[0..n) (a card's center and front, or an art tile) with f's edition: the cells of their
    // recoloured CLUTs, else the layers themselves; then the overlay over q[0], B + F/4. rot: the card's turn, raw.
    // src: as EdSlot's. Returns the slot, for edCross once whatever sits between (seal, stickers) is drawn.
    EdSlot* edDraw(const Fx& f, int rot, bool card, int src, const psyqo::Prim::TexturedQuad* q, int n) {
        const int x = edX(f, rot);
        const bool cells = f.debuff || (f.ed >= kFoilFx && f.ed <= kPolyFx);
        EdSlot* s = cells ? edSlot(card, f, src, x) : nullptr;
        const int k = s ? int(card ? s - m_edCard : s - m_edArt) : 0;
        for (int l = 0; l < n; l++) {
            if (!(s && s->done && f.ed >= kFoilFx && f.ed <= kPolyFx)) { viewer.gpu().sendPrimitive(q[l]); continue; }
            int gx, gy;
            edGrid(f, card, gx, gy);
            // The cells share their corners: a row of them at a time, so that each is worked out once.
            psyqo::Vertex row[2][6];
            uint8_t us[6];
            for (int c = 0; c <= gx; c++) us[c] = uint8_t(q[l].uvA.u + (q[l].uvD.u - q[l].uvA.u) * c / gx);
            for (int cy = -1; cy < gy; cy++) {
                psyqo::Vertex *const top = row[cy & 1], *const foot = row[~cy & 1];
                const int v = (cy + 1) * 4096 / gy;
                for (int c = 0; c <= gx; c++) foot[c] = cornerAt(q[l], c * 4096 / gx, v);
                const int v0 = q[l].uvA.v + (q[l].uvD.v - q[l].uvA.v) * cy / gy, v1 = q[l].uvA.v + (q[l].uvD.v - q[l].uvA.v) * (cy + 1) / gy;
                psyqo::Prim::TexturedQuad o = q[l];
                for (int cx = 0; cy >= 0 && cx < gx; cx++) {
                    o.pointA = top[cx], o.pointB = top[cx + 1], o.pointC = foot[cx], o.pointD = foot[cx + 1];
                    o.uvA = {.u = us[cx], .v = uint8_t(v0)}, o.uvB = {.u = us[cx + 1], .v = uint8_t(v0)};
                    o.uvC.u = us[cx], o.uvC.v = uint8_t(v1), o.uvD.u = us[cx + 1], o.uvD.v = uint8_t(v1);
                    o.clutIndex = psyqo::PrimPieces::ClutIndex((edClutX(card, k) + (cy * gx + cx) * s->stride) / 16, edClutY(card, k));
                    viewer.gpu().sendPrimitive(o);
                }
            }
        }
        edOverlay(f, x, q[0]);
        return s;
    }
    // The debuff cross over the layers q[0..n): the bands |u + v - 1| < 0.1 and their mirror, their tips cut off, in
    // the band CLUT of s; flat red until s's CLUTs are written.
    void edCross(const Fx& f, bool card, const EdSlot* s, const psyqo::Prim::TexturedQuad* q, int n) {
        if (!f.debuff) return;
        const int k = s ? int(card ? s - m_edCard : s - m_edArt) : 0;
        for (int b = 0; b < 2; b++) {
            auto mu = [&](int pu) { return b ? 10 - pu : pu; };
            const int p[4][2] = {{mu(9), 0}, {mu(10), 1}, {mu(0), 9}, {mu(1), 10}};
            if (!(s && s->done)) {
                psyqo::Prim::Quad r(rgb(0xd05050));
                r.pointA = corner(q[0], p[0][0], p[0][1], 10), r.pointB = corner(q[0], p[1][0], p[1][1], 10);
                r.pointC = corner(q[0], p[2][0], p[2][1], 10), r.pointD = corner(q[0], p[3][0], p[3][1], 10);
                viewer.gpu().sendPrimitive(r);
                continue;
            }
            for (int l = 0; l < n; l++) {
                psyqo::Prim::TexturedQuad o = q[l];
                part(o, q[l], p, 10);
                o.clutIndex = psyqo::PrimPieces::ClutIndex((edClutX(card, k) + (card ? kCardBand : kArtBand) * s->stride) / 16, edClutY(card, k));
                o.setColor(grey(0x80));
                viewer.gpu().sendPrimitive(o);
            }
        }
    }
    // The overlays: foil's rings and the shines by x, holo's lattice still.
    void edOverlay(const Fx& f, int x, const psyqo::Prim::TexturedQuad& q) {
        if (f.ed < kFoilFx || f.ed == kPolyFx) return;
        constexpr int kTurn = 25736;  // 2 pi in 1/4096
        const int phase = (x % kTurn + kTurn) % kTurn;
        int u, v, pageY = 0, clut;
        if (f.ed == kFoilFx) {
            const int fr = phase * kFoilFrames / kTurn;
            u = fr % 8 * 32, v = 192 + fr / 8 * 32, pageY = 1, clut = 0;
        } else if (f.ed == kHoloFx) {
            u = 192, v = 0, clut = 1;
        } else {
            const int fr = phase * kShineFrames / kTurn;
            u = fr % 8 * 32, v = 216, clut = 2 + f.ed - kNegativeFx;
        }
        psyqo::Prim::TexturedQuad o = q;
        o.setColor(grey(0x80)).setSemiTrans();
        o.tpage = {};
        o.tpage.setPageX(15).setPageY(pageY).set(psyqo::Prim::TPageAttr::Tex4Bits).set(psyqo::Prim::TPageAttr::FullBackAndQuarterFront);
        o.clutIndex = psyqo::PrimPieces::ClutIndex(clut, kEdOverY);
        o.uvA = {.u = uint8_t(u), .v = uint8_t(v)}, o.uvB = {.u = uint8_t(u + 31), .v = uint8_t(v)};  // + 31: 256 would wrap
        o.uvC.u = uint8_t(u), o.uvC.v = uint8_t(v + 31), o.uvD.u = uint8_t(u + 31), o.uvD.v = uint8_t(v + 31);
        viewer.gpu().sendPrimitive(o);
    }
    // Debuffed: about 10% darker with a faint red (debuff.fs outside its cross); bright as in smallCardRot.
    static psyqo::Color cardTint(const run::Card& c, int bright = 0x80) {
        psyqo::Color t = c.edition == run::Edition::Negative ? rgb(0x404858) : c.debuffed ? rgb(0x706666) : rgb(0x808080);
        t.r = uint8_t(t.r * bright / 0x80), t.g = uint8_t(t.g * bright / 0x80), t.b = uint8_t(t.b * bright / 0x80);
        return t;
    }
    // The art of Jokers, consumables, Vouchers, packs and Tags (art.h), in a VRAM cache: 4bpp page 15 (x 960..1023) below
    // the menu's swirl, rows 120..215 and 256..447, 7 tiles of 9 halfwords a row; their CLUTs on the free row 254.
    static constexpr int kArtSlots = 42, kArtClutY = 254;
    int16_t m_artTile[kArtSlots];
    uint32_t m_artUsed[kArtSlots] = {};
    // negative.fs on one colour: lightness inverted, hue mirrored and turned, then a share of L_BLACK added (sh::kNegHue, sh::negLift).
    static uint16_t negative(uint16_t c) {
        if (!(c & 0x7fff)) return c;
        const float r = (c & 31) / 31.f, g = (c >> 5 & 31) / 31.f, b = (c >> 10 & 31) / 31.f;
        const float hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b), d = hi - lo;
        float l = (hi + lo) / 2, h = 0, sat = 0;
        if (d > 0) {
            sat = l < 0.5f ? d / (hi + lo) : d / (2 - hi - lo);
            h = (hi == r ? (g - b) / d : hi == g ? (b - r) / d + 2 : (r - g) / d + 4) / 6;
        }
        l = 1 - l, h = sh::kNegHue - h;
        const float t = l < 0.5f ? sat * l + l : sat + l - sat * l, s = 2 * l - t;
        auto hue = [&](float x) {
            x -= int(x + 2) - 2;  // into 0..1
            const float hs = x * 6;
            return hs < 1 ? (t - s) * hs + s : hs < 3 ? t : hs < 4 ? (t - s) * (4 - hs) + s : s;
        };
        auto q = [](float v, float lift) { const int i = int((v + lift) * 31 + 0.5f); return i > 31 ? 31 : i; };
        return uint16_t((c & 0x8000) | q(hue(h - 1 / 3.f), sh::negLift(fs::NEG_BLACK_B)) << 10 | q(hue(h), sh::negLift(fs::NEG_BLACK_G)) << 5 | q(hue(h + 1 / 3.f), sh::negLift(fs::NEG_BLACK_R)));
    }
    // A Negative tile is cached apart from the plain one, with its CLUT run through negative().
    static constexpr int kNegative = 0x2000;
    bool artResident(int tile) const { for (int s = 0; s < kArtSlots; s++) if (m_artTile[s] == tile) return true; return false; }
    int artSlot(int tile) {
        int slot = 0;
        for (int s = 0; s < kArtSlots; s++) {
            if (m_artTile[s] == tile) { m_artUsed[s] = m_frames + 1; return s; }
            if (m_artUsed[s] < m_artUsed[slot]) slot = s;
        }
        // The least recently drawn; never one drawn this frame. shortcut: past 42 tiles on one screen, the oldest
        // of this frame is replaced and drawn wrong; page the screens that could show more (the collection) first.
        m_artTile[slot] = int16_t(tile), m_artUsed[slot] = m_frames + 1, m_perf.vram += 18 * kArtH;
        const bool neg = tile & kNegative;
        tile &= ~kNegative;
        const int y = slot / 7 < 2 ? 120 + slot / 7 * 48 : 256 + (slot / 7 - 2) * 48, chip = tile - kChipArt;  // a blind chip: 34 rows
        viewer.gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(chip >= 0 ? kChipTexels[chip] : kArtTexels[tile]),
                                  psyqo::Rect{.pos = {{.x = int16_t(960 + slot % 7 * 9), .y = int16_t(y)}}, .size = {{.w = 9, .h = int16_t(chip >= 0 ? kChipSize : kArtH)}}});
        uint16_t clut[16];
        for (int i = 0; i < 16; i++) clut[i] = chip >= 0 ? kChipCluts[chip / kChipFrames][i] : neg ? negative(kArtCluts[tile][i]) : kArtCluts[tile][i];
        viewer.gpu().uploadToVRAM(clut, psyqo::Rect{.pos = {{.x = int16_t(slot * 16), .y = kArtClutY}}, .size = {{.w = 16, .h = 1}}});
        return slot;
    }
    // Tags and blind chips are kTagSize square; the shop sign's tiles use 32 of their 36 columns.
    static bool square(int tile) { return tile >= kChipArt || (tile >= kTagArt && tile < kTagArt + 24); }
    // One tile at (x, y), w x h, with its floating layer if it has one.
    // While m_burn >= 0 (0..256) it is partly burnt away (burnStart), and it throws sparks.
    int m_burn = -1;
    psyqo::Color m_burnEdge = kGold;
    void art(int tile, int x, int y, int w = kArtW, int h = kArtH, psyqo::Color tint = grey(0x80), Fx f = {}) {
        const int key = f.ed == kNegativeFx ? tile | kNegative : tile, slot = artSlot(key), u = slot % 7 * kArtW, v = slot / 7 < 2 ? 120 + slot / 7 * 48 : (slot / 7 - 2) * 48;
        const int uw = square(tile) ? kTagSize : tile >= kSignArt && tile < kSignArt + kSignTiles ? kSignCut : kArtW, vh = square(tile) ? kTagSize : kArtH;
        EdSlot* es = nullptr;
        const int px = x + w / 2, py = y + h / 2;
        int rot = f.rot;
        pose(f, tile + f.uid * 1024, w, h, rot);
        const int c = icos(rot), sn = isin(rot);
        psyqo::Prim::TexturedQuad q(burnTint(tint));
        q.tpage.setPageX(15).setPageY(slot / 7 >= 2).set(psyqo::Prim::TPageAttr::Tex4Bits);
        q.clutIndex = psyqo::PrimPieces::ClutIndex(slot, kArtClutY);
        q.pointA = place(px, py, -w / 2, -h / 2, c, sn), q.pointB = place(px, py, w - w / 2, -h / 2, c, sn);
        q.pointC = place(px, py, -w / 2, h - h / 2, c, sn), q.pointD = place(px, py, w - w / 2, h - h / 2, c, sn);
        texels(q, u, v, uw, vh, rot);
        const bool sign = tile >= kSignArt && tile < kSignArt + kSignTiles;
        if (f.high && !sign && m_burn < 100) shadow(q, square(tile) ? 5 : f.high);  // Tags and chips lie lower
        if (m_burn >= 0) {
            burnStart(q);
            viewer.gpu().sendPrimitive(q);
            burnEnd(q);
        } else {
            if (f) es = edDraw(f, rot, false, key, &q, 1);
            else viewer.gpu().sendPrimitive(q);
            if (f.stickers) {  // the stickers, in front of the edition and behind the floating layer (card-layers.md 4.4)
                constexpr int kTurn = 25736;
                const int fr = (edX(f, 0) % kTurn + kTurn) % kTurn * kShineSteps / kTurn;
                for (int st = 0; st < 3; st++)
                    if (f.stickers >> st & 1) viewer.gpu().sendPrimitive(layerQuad(kStickerLayer + st * kShineSteps + fr, px, py, w, h, rot, tint));
            }
        }
        if (m_burn >= 0 && m_burn < 230) spark(px, py, w / 2, h / 2, m_burnEdge);
        for (auto [base, soul] : kSoulArt) {
            if (base != tile) continue;
            Fx g;  // it moves with the card
            g.uid = f.uid, g.rot = int16_t(rot), g.high = 0;
            if (tile == jokerArt(run::J_070) && m_burn < 0) {  // hologram.fs: a cyan glow round the figure, glitching sideways
                // shortcut: the glow is a cyan copy 1 px bigger behind it, not a blur
                art(soul, px - w / 2 - 1, py - h / 2 - 1, w + 2, h + 2, rgb(0x3090a0), g);
                art(soul, px - w / 2 + (m_real % 53 < 4 ? (m_real & 2 ? 1 : -1) : 0), py - h / 2, w, h, tint, g);
            } else {
                art(soul, px - w / 2, py - h / 2, w, h, tint, g);
            }
        }
        if (f && m_burn < 0) edCross(f, false, es, &q, 1);  // over the base tile only
    }
    // B5: particles (engine/particles.lua): small squares that drift out from a box, shrink and go.
    struct Particle { int16_t x, y, vx, vy; uint8_t life, max; psyqo::Color c; };
  public:
    // In kTexels too, past edWrite's slice; createScene clears it once its pages are up.
    static constexpr int kPartsAt = kEdBufAt + kEdBufSize, kParts = 64, kPartsSize = kParts * sizeof(Particle);
    // And m_seeds.keys, past the particles: 20 KB, set in createScene. Key holds a double, kTexels is only 4-byte aligned: up to 4 bytes of slack.
    static constexpr int kKeysAt = kPartsAt + kPartsSize, kKeysSize = luarng::Seeds::kKeys * sizeof(luarng::Seeds::Key);
    void seedKeys() { m_seeds.keys = reinterpret_cast<luarng::Seeds::Key*>((uintptr_t(kTexels) + kKeysAt + 7) & ~uintptr_t(7)); }
    static uint8_t* partsAt() { return const_cast<uint8_t*>(kTexels) + kPartsAt; }
  private:
    Particle (&m_parts)[kParts] = *reinterpret_cast<Particle (*)[kParts]>(partsAt());
    void spark(int cx, int cy, int rx, int ry, psyqo::Color c, int speed = 12) {  // speed in 1/16 px a frame
        if (m_shiftY) return;  // left behind by something sliding in, they'd look like debris
        for (Particle& p : m_parts) {
            if (p.life) continue;
            const int a = int((m_frames * 2654435761u) >> 22) & 2047, r = int((m_frames * 40503u) >> 8) & 15;  // a turn and a spread
            p = {int16_t((cx + rx * icos(a) / 4096 * r / 16) * 16), int16_t((cy + ry * isin(a) / 4096 * r / 16) * 16),
                 int16_t(speed * icos(a) / 4096), int16_t(speed * isin(a) / 4096), 26, 26, c};
            return;
        }
    }
    void drawParticles() {
        for (Particle& p : m_parts) {
            if (!p.life) continue;
            p.x = int16_t(p.x + p.vx), p.y = int16_t(p.y + p.vy), p.life--;
            const int size = 1 + 3 * p.life / p.max;
            rect(p.x / 16 - size / 2, p.y / 16 - size / 2, size, size, p.c);
        }
    }
    // Things burning away after they've left the run (a sold Joker, a used card): Card:start_dissolve, 0.7 s.
    struct Burning { int16_t tile, x, y, w, h; uint32_t at; psyqo::Color tint; run::Card card; bool pinch; };  // tile -1: the card
    Burning m_burning[6] = {};
    // who: the Joker's name, for its notes (the Jokers that disable the boss, make a tag when sold, or copy a Joker when sold) to be said where it was (F4)
    struct Sold { int16_t tile, x, y; uint32_t at; const char* who; } m_sold = {};  // card.lua:1601 sell_card: it waits 0.2 s, then coin2 and the dissolve
    void sold(int tile, int x, int y, const char* who) {
        if (m_sold.at) sound.play(snd::kCoin2), dissolve(m_sold.tile, m_sold.x, m_sold.y);  // two sales in 0.2 s: the first goes now
        m_sold = {int16_t(tile), int16_t(x), int16_t(y), m_frames, who};
    }
    // Card:start_materialize, 0.6 s: what appears (a shop filled or rerolled, a pack opened) burns in from nothing.
    uint32_t m_appearAt = 0, m_shopAt = 0;
    // The drawing offset PSYQo set for this buffer, moved by (dx, dy): what follows is drawn shifted.
    int m_shiftY = 0;
    int16_t m_roomX = 0, m_roomY = 0;  // the room's shake, in every offset
    void shift(int dx, int dy) {
        m_shiftY = dy, dx += m_roomX, dy += m_roomY;
        // 11 bits each: PSYQo doesn't mask them, and a negative one would overwrite the command (the GPU then ignores it)
        viewer.gpu().sendPrimitive(psyqo::Prim::DrawingOffset(psyqo::Vertex{{.x = int16_t(dx & 0x7ff), .y = int16_t((viewer.gpu().getParity() ? 256 : 0) + dy & 0x7ff)}}));
    }
    // Cash out (G.FUNCS.evaluate_round, add_round_eval_row): one row at a time, 0.5 s apart, each $ coming one by one.
    uint32_t m_cashAt = 0;
    // Blind select's panels rise in (from m_blindAt); a chosen blind's chip flies to the sidebar (Blind:set_blind, 0.3 s);
    // the Boss's text box juices when its effect fires (Blind:juice_up).
    uint32_t m_blindAt = 0, m_flyAt = 0, m_bossJuiceAt = 0;
    // Blind:alert_debuff: the Boss's rule is told once the hand is dealt (m_bossSayDue), from m_bossSayAt; Play waits 1 s.
    uint32_t m_bossSayAt = 0;
    bool m_bossSayDue = false, m_wasDisabled = false;
    void wiggle() { m_bossJuiceAt = m_frames, sound.play(snd::kTarot2, q(0.76), q(0.4), 4); }  // Blind:wiggle
    int16_t m_flyX = 0, m_flyY = 0;
    // G.FUNCS.flame_handler: flames behind chips and mult once the hand's chips x mult reaches the target. Their strength
    // follows log5(score) - 2 on a damped spring, and they play faster when strong.
    float m_flame = 0, m_flameVel = 0, m_flameTime = 0, m_flameChange = 0;  // change: its strength while still rising, smoothed (ambientFire3)
    void drawFlames(double score) {
        float want = 0;
        if (m_screen == Screen::Table && score >= m_run.target() && m_run.target() > 0 && score >= 1) {
            int e = 0;  // log2 by exponent and mantissa, near enough for a flame
            double m = score;
            while (m >= 2) m /= 2, e++;
            want = float((e + (m - 1)) / 2.321928 - 2);
            if (want < 0) want = 0;
        }
        constexpr float kExp = 0.993356f;  // exp(-0.4 / 60)
        if (m_flameVel < 0) m_flameVel *= 1 - 10.f / 60;
        m_flameVel = (1 - kExp) * (want - m_flame) * 25.f / 60 + kExp * m_flameVel;
        m_flame = m_flame + m_flameVel > 0 ? m_flame + m_flameVel : 0;
        m_flameTime += (1 + m_flame * 0.2f) / 60;
        m_flameChange = m_flameChange * (1 - 4.f / 60) + 4.f / 60 * (m_flame < want ? m_flame : 0);
        if (m_flame < 0.1f) return;
        // Two neighbouring frames 0.1 s apart, cross-faded by the time between them (w in 1/128ths), as the swirl is.
        const int at = int(m_flameTime * 10 * 128), f = at / 128 % kFlameFrames;
        for (int k = 0; k < 2; k++)
            viewer.gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(kFlame[(f + k) % kFlameFrames]),
                                      psyqo::Rect{.pos = {{.x = kFlameX, .y = int16_t(k ? kFlameBY : 0)}}, .size = {{.w = kFlameW / 4, .h = kFlameH}}});
        const int h = 40 + int(m_flame * 16) < 100 ? 40 + int(m_flame * 16) : 100;  // shortcut: one precomputed strength, stretched
        for (int i = 0; i < 2; i++) flame(i, 1 + i * 50, 150 - h, 56, h, m_shiftY ? 0 : at % 128);
    }
    // One flame, frame A (row 0) faded into B (row kFlameBY) by fade/128: out = X_A - w X_A + w X_B, where X is the frame over
    // the panel. The panel under the frames' texels is copied aside first (kFlameS*), piece by piece, and the mask bit
    // tells a frame's pixels from the panel's. A pixel neither frame covers gets w x panel taken off and put back: as it was.
    struct VramCopy { uint32_t cmd = 0x80000000; psyqo::Vertex src, dst, size; };
    void flame(int i, int x, int y, int w, int h, int fade) {
        using namespace psyqo::Prim;
        auto& gpu = viewer.gpu();
        auto mode = [](int m) {
            psyqo::PrimPieces::TPageAttr a;
            a.setPageX(15).setPageY(0).set(TPageAttr::Tex4Bits);
            if (m >= 0) a.set(TPageAttr::SemiTrans(m));
            return a;
        };
        auto frame = [&](int fv, int mod, int m) {  // m < 0: opaque
            TexturedQuad q(grey(mod));
            if (m >= 0) q.setSemiTrans();
            q.tpage = mode(m), q.clutIndex = psyqo::PrimPieces::ClutIndex(0, kFlameClutY + i);
            const uint8_t u = (kFlameX - 960) * 4, v = uint8_t(fv);
            q.pointA = {{.x = int16_t(x), .y = int16_t(y)}}, q.pointB = {{.x = int16_t(x + w), .y = int16_t(y)}};
            q.pointC = {{.x = int16_t(x), .y = int16_t(y + h)}}, q.pointD = {{.x = int16_t(x + w), .y = int16_t(y + h)}};
            q.uvA = {.u = u, .v = v}, q.uvB = {.u = uint8_t(u + kFlameW), .v = v};
            q.uvC.u = u, q.uvC.v = uint8_t(v + kFlameH), q.uvD.u = uint8_t(u + kFlameW), q.uvD.v = uint8_t(v + kFlameH);
            gpu.sendPrimitive(q);
        };
        if (fade == 0) return frame(0, 0x80, -1);  // frame A alone, as before the blend
        // The texels' box on screen, a pixel spare each side, in pieces the copy's room holds.
        const int x0 = x + kFlameBox[0] * w / kFlameW - 1, x1 = x + (kFlameBox[2] * w + kFlameW - 1) / kFlameW + 1;
        const int y0 = y + kFlameBox[1] * h / kFlameH - 1, y1 = y + (kFlameBox[3] * h + kFlameH - 1) / kFlameH + 1;
        const int base = gpu.getParity() ? 256 : 0, ph = y1 - y0 < kFlameSH ? y1 - y0 : kFlameSH;
        for (int px = x0; px < x1; px += kFlameSW) {
            const int pw = x1 - px < kFlameSW ? x1 - px : kFlameSW;
            auto panel = [&](int m) {  // the copy, times w, back where it came from
                TPage tp;
                tp.attr.setPageX(15).setPageY(0).set(TPageAttr::Tex16Bits).set(TPageAttr::SemiTrans(m));
                gpu.sendPrimitive(tp);
                Sprite s(grey(fade));
                s.setSemiTrans();
                s.position = {{.x = int16_t(px), .y = int16_t(y0)}}, s.size = {{.x = int16_t(pw), .y = int16_t(ph)}};
                s.texInfo.u = kFlameSX - 960, s.texInfo.v = kFlameSY;
                gpu.sendPrimitive(s);
            };
            auto addBlack = [&](int rx, int ry) {  // the colours stay; the mask bits go to MaskControl's setting
                TPage tp;
                tp.attr = mode(TPageAttr::FullBackAndFullFront);
                gpu.sendPrimitive(tp);
                Rectangle r(grey(0));
                r.setSemiTrans();
                r.position = {{.x = int16_t(rx), .y = int16_t(ry)}}, r.size = {{.x = int16_t(pw), .y = int16_t(ph)}};
                gpu.sendPrimitive(r);
            };
            auto area = [&](int ax, int ay) {
                gpu.sendPrimitive(DrawingAreaStart(psyqo::Vertex{{.x = int16_t(ax), .y = int16_t(ay)}}));
                gpu.sendPrimitive(DrawingAreaEnd(psyqo::Vertex{{.x = int16_t(ax + pw), .y = int16_t(ay + ph)}}));
            };
            auto unmark = [&]() { addBlack(px, y0); };
            gpu.sendPrimitive(MaskControl());
            VramCopy c;
            c.src = {{.x = int16_t(px + m_roomX), .y = int16_t(base + y0 + m_roomY)}}, c.dst = {{.x = kFlameSX, .y = kFlameSY}}, c.size = {{.x = int16_t(pw), .y = int16_t(ph)}};
            gpu.sendPrimitive(c);
            // The copy's texels need bit 15 to blend. A copy under ForceSet sets it on a PS1 but not in PCSX-Redux: this does both.
            area(kFlameSX, kFlameSY);
            gpu.sendPrimitive(MaskControl(MaskControl::ForceSet));
            addBlack(kFlameSX - m_roomX, kFlameSY - base - m_roomY);
            gpu.sendPrimitive(FlushCache());
            area(px + m_roomX, base + y0 + m_roomY);
            gpu.sendPrimitive(MaskControl());
            unmark();
            gpu.sendPrimitive(MaskControl(MaskControl::ForceSet));
            frame(0, 0x80, -1);  // X_A, A's pixels marked
            gpu.sendPrimitive(MaskControl());
            frame(0, fade, TPageAttr::FullBackSubFullFront);  // - w A
            gpu.sendPrimitive(MaskControl(MaskControl::Test::Yes));
            panel(TPageAttr::FullBackSubFullFront);  // - w panel, elsewhere
            gpu.sendPrimitive(MaskControl());
            unmark();
            gpu.sendPrimitive(MaskControl(MaskControl::ForceSet));
            frame(kFlameBY, fade, TPageAttr::FullBackAndFullFront);  // + w B, B's pixels marked
            gpu.sendPrimitive(MaskControl(MaskControl::Test::Yes));
            panel(TPageAttr::FullBackAndFullFront);  // + w panel, elsewhere
            gpu.sendPrimitive(MaskControl());
        }
        Scissor s;
        gpu.getScissor(s);
        gpu.sendPrimitive(s.start), gpu.sendPrimitive(s.end);
    }
    // A screen's panel dropping out before the next comes in (toggle_shop, cash_out, select_blind: its offset.y goes off the
    // room): input waits, then the change itself runs.
    static constexpr int kLeave = 18;
    uint32_t m_leaveAt = 0;
    void (MainScene::*m_leaveThen)() = nullptr;
    void leave(void (MainScene::*then)()) { if (!m_leaveAt) m_leaveAt = m_frames, m_leaveThen = then; }
    int leaving() const { const int t = m_leaveAt ? int(m_frames - m_leaveAt) : 0; return t * t * 240 / (kLeave * kLeave); }
    static int rise(int t) { return t < 20 ? (20 - t) * (20 - t) / 3 : 0; }
    // A card just bought gliding from the shelf to its place in the sidebar's row (0.3 s); drawn last.
    struct Flying { int16_t tile = -1, x0, y0, x1, y1, row, index; uint32_t at; psyqo::Color tint; Fx fx; } m_flying;
    bool flying(int row, int index) const { return m_flying.tile >= 0 && m_flying.row == row && m_flying.index == index && int(m_frames - m_flying.at) < 18; }
    // Card:redeem: the Voucher in the middle of the shop, named and k_redeemed_ex, juiced, then burnt away (1.2 s).
    int8_t m_redeemed = -1;
    uint32_t m_redeemAt = 0;
    // Tag:yep: a Tag going, at the bottom of the column; after 0.4 s its result covers it, and it's gone at 0.7 s.
    struct FiredTag { int8_t id; uint32_t at; char text[16]; bool nope = false; } m_fired[6] = {};
    void drawTags(int x, int y, int dx = 0, int dy = 18);  // a row or a column from (x, y)
    struct CashRow { const char* name; int dollars; psyqo::Color c; int8_t slot = -1; };  // slot: the Joker that pays it
    int cashRows(CashRow* rows) const {
        int n = 0;
        rows[n++] = {m_run.savedRound ? ph_mr_bones : m_run.def().name, m_run.savedRound ? 0 : m_run.reward(), m_run.savedRound ? kRed : blindColour(m_run.blind)};
        if (m_run.handsPay()) { static char b[40]; char k[4]; snprintf(k, sizeof(k), "%d", m_run.deck == run::DK_04 ? run::DK_04_extra_hand_bonus : 1); snprintf(b, sizeof(b), v_remaining_hand_money, k); rows[n++] = {b, m_run.handsPay(), kBlue}; }
        if (m_run.discardsPay()) { static char b[40]; char k[4]; snprintf(k, sizeof(k), "%d", run::DK_04_extra_discard_bonus); snprintf(b, sizeof(b), v_remaining_discard_money, k); rows[n++] = {b, m_run.discardsPay(), kRed}; }
        for (int i = 0; i < m_run.jokers.count && n < 9; i++)
            if (const int d = m_run.jokerPay(i)) rows[n++] = {run::jokerName(m_run.jokers.list[i].id), d, kImportant, int8_t(i)};  // its name in FILTER, no number
        if (m_run.investment() && n < 10) rows[n++] = {kTagNames[6], m_run.investment(), kGold};  // the Tag that pays after the boss
        if (m_run.interest() && n < 10) {
            static char b[40], r[8], most[8];
            snprintf(r, sizeof(r), "%d", m_run.interestRate()), snprintf(most, sizeof(most), "%d", m_run.interestRate() * m_run.interestMost());
            snprintf(b, sizeof(b), v_interest, r, "5", most), rows[n++] = {b, m_run.interest(), kGold};
        }
        return n;
    }
    static constexpr int kCashRow = 30;  // 0.5 s
    // level_up_hand (common_events.lua:464): the hand box shows the hand at its old level; 0.9 s apart, mult then chips
    // jump to the new values with their "+n", then the level. Starts when the table is next on screen (at 0 until then).
    struct LevelUp { int8_t type = -1; uint32_t at; run::HandState old; } m_levelUp;  // type kAllHands: the Spectral that levels every hand
    bool levelShowing() const { return m_levelUp.type != -1 && int(m_frames - m_levelUp.at) >= 0; }
    struct { int8_t joker = -1; uint32_t at; } m_levelBy;  // the Joker that shakes with m_levelUp's beats (J_144), for the show starting at `at`
    // level_up_hand on the hand box when no card was used (TG_23, J_144): the first hand whose level changed since `was`.
    void showLevelUp(const run::HandState* was, int in, int joker = -1) {
        for (int t = 0; t < run::kHandTypes; t++)
            if (m_run.handTypes.state[t].level != was[t].level) { m_levelUp = {int8_t(t), m_frames + in, was[t]}, m_levelBy = {int8_t(joker), m_levelUp.at}; return; }
    }
    // Card:use_consumeable's event queue, replayed (consumable-animations.md): the rule is applied at once, and this
    // draws the old state until each beat. Frames from `at`; the effect's beats start kUseIn after (a 0.2 s delay).
    static constexpr int kUseIn = 12, kNoBeat = 30000, kAllHands = -2, kNopeHold = 90, kNopeOut = 20;  // k_nope_ex: 1.5 s, then 1/3 s out
    enum UseKind : uint8_t { kUseOther, kUseFlip, kUsePop };
    struct UseShow {
        uint32_t at = 0;                      // 0: nothing playing
        int16_t tile, x0, y0;                 // the used card, and where it was taken from
        run::Set set;
        uint8_t id;
        UseKind kind;
        bool all, nope, close, settle;        // all: the Spectrals that change every card's suit or rank (every change on one frame); close: leavePack after
        uint8_t ids[kHand], n;                // the cards it changes, in screen order, and their faces before
        run::Card old[kHand];
        uint8_t gone[kHand], goneN;           // hand cards destroyed, where they were
        int16_t goneX[kHand], goneY[kHand];
        uint8_t made[kHand], madeN;           // hand cards it made
        int16_t popAge = -1, newAge = -1;     // the Joker whose edition pops, the Joker it made (by age)
        run::Edition popOld;
        int8_t itemsFrom = -1;                // tray items from here on were made by it
        int money;                            // the money before
        int16_t pop, gone_, made_, money_, burn, end, juiceAt[3];
    } m_use;
    bool using_() const { return m_use.at && int(m_frames - m_use.at) < m_use.end; }
    // A use's shake, `a` game ticks in: 0.4 s of real time at any speed, so it stays visible at 4
    int useJuice(int a, int amount) const { a = a * 4 / speedQ(); return a >= 0 && a < 24 ? juice(a, amount) : 0; }
    int speedQ() const { static constexpr uint8_t kSpeedQ[4] = {2, 4, 8, 16}; return kSpeedQ[m_book.p.gameSpeed & 3]; }  // game ticks a frame at the Game Speed, in quarters (0.5, 1, 2, 4)
    int useT() const { return using_() ? int(m_frames - m_use.at) : kNoBeat; }
    // 2.1's flip: card k turns face down, changes while showing its back, and turns back up.
    int flipDown(int k) const { return kUseIn + 24 + 9 * (k + 1); }
    int flipChange(int k) const { return flipDown(m_use.n - 1) + 14 + 12 + (m_use.all ? 0 : 6 * (k + 1)); }
    int flipUp(int k) const { return flipChange(m_use.n - 1) + 9 * (k + 1); }
    // A hand card the show changes: its width in 1/256 (flipping), its old face or back swapped in while that shows
    // (put `keep` back after drawing), and its juice in % on the beat it changes.
    int useCard(int id, run::Card& keep, int& grow) {
        const int t = useT();
        for (int k = 0; t < kNoBeat && k < m_use.n; k++) {
            if (m_use.ids[k] != id) continue;
            if (m_use.kind == kUsePop) {
                if (t < m_use.pop) keep = m_run.cards[id], m_run.cards[id] = m_use.old[k];
                else if (const int g = useJuice(t - m_use.pop, m_use.set == run::Set::Spectral && m_use.id == run::SP_05 ? 30 : 12)) grow = g;
                return 256;
            }
            if (m_use.kind != kUseFlip) return 256;
            const int d = flipDown(k), u = flipUp(k);
            if (t < d) { keep = m_run.cards[id], m_run.cards[id] = m_use.old[k]; return 256; }  // the rule ran already: its old face until it turns
            if (t >= u + 14) { if (const int g = useJuice(t - u - 14, 12)) grow = g; return 256; }
            keep = m_run.cards[id];
            if (t < flipChange(k)) m_run.cards[id] = m_use.old[k];
            const int f = t < u ? t - d : t - u;  // 14 frames each way: pinch to 0, open the other side
            if ((t < u && f >= 7) || (t >= u && f < 7)) m_run.cards[id].faceDown = true;
            const int c = icos((f < 14 ? f : 14) * 1024 / 14);
            return t >= d + 14 && t < u ? 256 : (c < 0 ? -c : c) * 256 / 4096;
        }
        return 256;
    }
    static psyqo::Color rarityColour(int id) {  // G.C.RARITY
        constexpr uint32_t k[4] = {gc::RARITY_1, gc::RARITY_2, gc::RARITY_3, gc::RARITY_4};
        return rgb(k[(run::kJokerSales[id].rarity - 1) & 3]);
    }
    static psyqo::Color setColour(run::Set set) { return rgb(set == run::Set::Tarot ? gc::SECONDARY_SET_Tarot : set == run::Set::Planet ? gc::SECONDARY_SET_Planet : gc::SECONDARY_SET_Spectral); }
    // Plays a use: useBefore snapshots what the screen shows; run the rule; useAfter lays out section 2's beats.
    // owned: from the tray (it leaves the items before the rule runs).
    struct UseSnap { uint8_t hand[kHand]; int16_t x[kHand], y[kHand]; int had, jn, items0, level; struct J { uint16_t age; uint8_t id; run::Edition edition; bool debuffed; } jokers[run::kMaxJokers]; run::HandState was; bool flip, pop; } m_snap;
    void useBefore(run::Set set, int id, int x, int y, const uint8_t* picked, int n, bool owned) {
        m_book.discover(prof::Kind(int(set)), id), m_book.used(prof::Kind(int(set)), id);  // set_consumeable_usage
        if (!owned && m_screen == Screen::Pack) m_book.add(set == run::Set::Tarot ? prof::kTarotReadingUsed : prof::kPlanetariumUsed, set != run::Set::Spectral);
        UseShow& u = m_use;
        u = UseShow{};
        u.at = m_frames, u.tile = int16_t(itemArt(set, id)), u.x0 = int16_t(x), u.y0 = int16_t(y), u.set = set, u.id = uint8_t(id), u.money = m_run.money;
        const bool spectral = set == run::Set::Spectral, tarot = set == run::Set::Tarot;
        u.all = spectral && (id == run::SP_07 || id == run::SP_08);
        const bool flip = u.all || (tarot && run::kTarotDefs[id].select && id != run::TA_13);
        const bool pop = spectral && (run::kSpectralDefs[id].seal != run::Seal::None || id == run::SP_05);
        u.kind = flip ? kUseFlip : pop ? kUsePop : kUseOther;
        for (int k = 0, m = u.all ? m_handCount : n; (flip || pop) && k < m; k++) {
            const int c = u.all ? m_hand[k] : picked[k];
            u.ids[u.n] = uint8_t(c), u.old[u.n++] = m_run.cards[c];
        }
        UseSnap& z = m_snap;
        z.had = m_handCount, z.flip = flip, z.pop = pop;
        for (int k = 0; k < z.had; k++)
            z.hand[k] = m_hand[k], z.x[k] = int16_t(m_mo[m_hand[k]].x / 16), z.y[k] = int16_t(m_mo[m_hand[k]].y / 16 - (m_screen == Screen::Table ? m_lift[k] / 16 : 0));
        z.jn = m_run.jokers.count, z.items0 = m_run.itemCount - owned;
        for (int i = 0; i < z.jn; i++) { const run::Joker& j = m_run.jokers.list[i]; z.jokers[i] = {j.age, uint8_t(j.id), j.edition, j.debuffed}; }
        z.level = set == run::Set::Planet ? run::kPlanetHands[id] : spectral && id == run::SP_18 ? kAllHands : -1;
        z.was = z.level >= 0 ? m_run.handTypes.state[z.level] : run::HandState{};
    }
    void useAfter() {
        UseShow& u = m_use;
        const UseSnap& z = m_snap;
        const int had = z.had, jn = z.jn, items0 = z.items0, level = z.level, id = u.id;
        const uint8_t* hand0 = z.hand;
        const int16_t *hx = z.x, *hy = z.y;
        const UseSnap::J* jokers0 = z.jokers;
        const run::HandState& was = z.was;
        const bool flip = z.flip, pop = z.pop, spectral = u.set == run::Set::Spectral, tarot = u.set == run::Set::Tarot;
        for (int k = 0; k < had; k++) {
            bool kept = false;
            for (int i = 0; i < m_handCount; i++) kept |= m_hand[i] == hand0[k];
            if (!kept) u.gone[u.goneN] = hand0[k], u.goneX[u.goneN] = hx[k], u.goneY[u.goneN++] = hy[k];
        }
        for (int i = 0; i < m_handCount; i++) {
            bool there = false;
            for (int k = 0; k < had; k++) there |= m_hand[i] == hand0[k];
            if (!there) u.made[u.madeN++] = m_hand[i];
        }
        // Jokers: gone ones burn away where they were (only the table and pack draw that row); a changed edition pops;
        // a new one burns in. shortcut: the edition-giving Spectral's go at once, not on its pop 0.4 s later
        const run::Jokers& now = m_run.jokers;
        for (int i = 0; i < jn; i++) {
            int at = -1;
            for (int k = 0; k < now.count; k++) if (now.list[k].age == jokers0[i].age) at = k;
            const int step = jn > 1 ? (148 - kArtW) / (jn - 1) < 38 ? (148 - kArtW) / (jn - 1) : 38 : 0;
            if (at < 0 && (m_screen == Screen::Table || m_screen == Screen::Pack))
                dissolve(jokerArt(jokers0[i].id), 112 + 2 + i * step, 5, jokers0[i].debuffed ? rgb(0x706666) : grey(0x80));
            else if (at >= 0 && now.list[at].edition != jokers0[i].edition) u.popAge = int16_t(jokers0[i].age), u.popOld = jokers0[i].edition;
        }
        for (int k = 0; k < now.count; k++) {
            bool old = false;
            for (int i = 0; i < jn; i++) old |= now.list[k].age == jokers0[i].age;
            if (!old) u.newAge = int16_t(now.list[k].age);
        }
        if (m_run.itemCount > items0) u.itemsFrom = int8_t(items0);
        u.nope = tarot && id == run::TA_11 && u.popAge < 0;
        m_noteT = u.nope ? 0 : 1;  // k_nope_ex is the big text instead
        constexpr int E = kUseIn;
        u.pop = u.gone_ = u.made_ = u.money_ = u.juiceAt[0] = u.juiceAt[1] = u.juiceAt[2] = kNoBeat;
        int last;
        if (flip) u.juiceAt[0] = E + 24, last = flipUp(u.n - 1) + 14 + 12 + 30;
        else if (pop) {
            const bool aura = id == run::SP_05;
            u.pop = int16_t(E + (aura ? 24 : 6)), u.juiceAt[0] = int16_t(aura ? E + 24 : E), last = u.pop + 42;
        } else if (level != -1) {  // the hand box's own beats: 0.3 s in, then 0.9 s apart
            m_levelUp = {int8_t(level), m_frames + E + 18, was};
            for (int j = 0; j < 3; j++) u.juiceAt[j] = int16_t(E + 18 + 54 * (j + 1));
            last = E + 18 + 4 * 54 - 12;
        } else if (u.goneN || u.madeN) {
            const bool cryptid = spectral && id == run::SP_16;
            u.juiceAt[0] = cryptid ? E : E + 24;
            if (u.goneN) u.gone_ = int16_t(E + (tarot ? 36 : 30));
            if (u.madeN) u.made_ = int16_t(cryptid ? E : E + 72);
            if (spectral && id == run::SP_10) u.money_ = E + 60;
            last = (u.madeN ? u.made_ + 36 : u.money_ < kNoBeat ? u.money_ : u.gone_ + 21) + 18;
        } else if (u.popAge >= 0 || u.newAge >= 0 || u.nope) {
            u.pop = int16_t(E + (spectral && id == run::SP_11 ? 45 : 24)), u.juiceAt[0] = u.pop;
            if (spectral && id == run::SP_06) u.money_ = u.pop;
            last = u.pop + (u.nope ? kNopeHold + kNopeOut : 48);
        } else if (u.itemsFrom >= 0) {
            u.made_ = E + 24;
            const int made = m_run.itemCount - items0;
            for (int j = 0; j < 3 && j < made; j++) u.juiceAt[j] = int16_t(u.made_ + 24 * j);
            last = u.made_ + 24 * (made - 1) + 36 + 12;
        } else {
            u.juiceAt[0] = E + 24;
            if (m_run.money != u.money || (tarot && id == run::TA_10)) u.money_ = E + 24;  // the Tarot that doubles money, at $0, still says +$0
            last = E + 60;
        }
        u.burn = int16_t(last), u.end = int16_t(last + 42 + 12);  // the used card's dissolve, then end_consumeable's 0.2 s
    }
    // The used card on the stage (5/4 size, over the middle), k_nope_ex, and the hand cards it destroys until they go.
    // set_alerts' red "!" circle, centred on (cx, cy).
    void badge(int cx, int cy) {  // 9 px round
        for (int r = -4; r <= 4; r++) { const int h = r * r > 9 ? 2 : r * r > 4 ? 3 : 4; rect(cx - h, cy + r, 2 * h + 1, 1, kRed); }
        label(cx + 1, cy - 4, "!", kText, 1);
    }
    bool anyUnseen() const { for (int k = 0; k < prof::kKinds; k++) if (m_book.anyUnseen(prof::Kind(k))) return true; return false; }
    // What a profile item looks like: its art (a Deck: its back), at (x, y) in w x h.
    void itemArt(prof::Kind k, int id, int x, int y, int w, int h) {
        switch (k) {
            case prof::kJoker: return art(jokerArt(prof::jokerId(id)), x, y, w, h);
            case prof::kTarot: case prof::kPlanet: case prof::kSpectral: return art(itemArt(run::Set(int(k)), id), x, y, w, h);
            case prof::kVoucher: return art(kVoucherArt + id, x, y, w, h);
            case prof::kBooster: return art(kBoosterArt + id, x, y, w, h);
            case prof::kTag: return art(kTagArt + id, x + (w - kTagSize) / 2, y + (h - kTagSize) / 2, kTagSize, kTagSize);
            case prof::kBlind: return art(kChipArt + id * kChipFrames, x + (w - kChipSize) / 2, y + (h - kChipSize) / 2, kChipSize, kChipSize);
            case prof::kDeck: return smallCardRot(kBackLayer + id, x + w / 2, y + h / 2, w, h, 0);
            default: roundRect(x, y, w, h, kUiBlack);
        }
    }
    static const char* itemKind(prof::Kind k) { return k == prof::kJoker ? k_joker : k == prof::kVoucher ? k_voucher : b_deck; }
    static const char* itemName(prof::Kind k, int id) {
        switch (k) {
            case prof::kJoker: return kJokerNames[id];
            case prof::kTarot: return kTarotNames[id];
            case prof::kPlanet: return kPlanetNames[id];
            case prof::kSpectral: return kSpectralNames[id];
            case prof::kVoucher: return kVoucherNames[id];
            case prof::kDeck: return kDecks[id].name;
            case prof::kTag: return kTagNames[id];
            case prof::kBlind: return kBlindDefs[id].name;
            case prof::kEdition: return id ? kEditionNames[id] : kBaseEditionName;
            default: return kPackNames[int(run::packDef(id).kind) * 3 + run::packDef(id).size];
        }
    }
    // notify_alert (9.A): slides in from the right, holds 3 s, slides out; one at a time, over every screen.
    // A mini Jimbo at the bottom right while the memory card is being written: held 40 frames past the end so it can be read.
    uint8_t m_writes = 0;  // writeFile calls not called back yet
    uint32_t m_savingTo = 0;
    void drawSaving() {
        if (m_writes || m_diffBusy) m_savingTo = m_frames + 40;
        if (m_frames >= m_savingTo) return;
        const int y = m_screen == Screen::Menu ? 188 : 214;  // on the menu, over the trophy button's corner, not on it
        roundRect(252, y, 64, 22, kUiBlack);
        art(jokerArt(run::J_001), 254, y + 1, 15, 20);
        label(292, y + 6, (m_frames / 20) % 2 ? "Saving.." : "Saving", kText, 1);
    }
    void drawToast() {
        prof::Book& b = m_book;
        if (!b.toastCount) return;
        const bool ach = b.toasts[0].kind == prof::kAchievementNote;
        if (!b.toastAt && ach && m_scoreT) return;  // unlock_achievement's event waits until not HAND_PLAYED
        if (!b.toastAt) b.toastAt = m_frames;
        const int t = int(m_frames - b.toastAt);
        if (t >= 192) {
            for (int i = 1; i < b.toastCount; i++) b.toasts[i - 1] = b.toasts[i];
            b.toastCount--, b.toastAt = 0;
            return;
        }
        const prof::Note n = b.toasts[0];
        if (ach) {  // create_UIBox_notify_alert's achievement: the trophy, its name, k_achievement, k_unlocked_ex
            const char* name = kAchievementNames[n.id];
            const int tw = textW(name, 1) > textW(k_achievement, 1) ? textW(name, 1) : textW(k_achievement, 1), w = tw + 40 > 122 ? tw + 40 : 122;
            const int x = t < 6 ? 320 - (w + 2) * t / 6 : t >= 186 ? 318 - w + (w + 2) * (t - 186) / 6 : 318 - w;
            roundRect(x, 8, w, 40, kPanel);
            roundRect(x + 2, 10, w - 4, 36, kUiBlack);
            icon(kTrophy, x + 6, 15, 24);
            text(x + 34, 12, name, kText, 1);
            text(x + 34, 23, k_achievement, kOrange, 1);
            text(x + 34, 33, k_unlocked_ex, kOrange, 1);
            return;
        }
        const int x = t < 6 ? 320 - 124 * t / 6 : t >= 186 ? 196 + 124 * (t - 186) / 6 : 196;
        roundRect(x, 8, 122, 40, kPanel);
        roundRect(x + 2, 10, 118, 36, kUiBlack);
        itemArt(prof::Kind(n.kind), n.id, x + 5, 13, 22, 30);
        text(x + 32, 16, n.kind == prof::kDeck && n.id == 15 ? b_challenges : itemKind(prof::Kind(n.kind)), kOrange, 1);  // set_challenge_unlock's
        text(x + 32, 28, k_unlocked_ex, kText, 1);
    }
    // create_unlock_overlay (9.B): each pending unlock as a panel at the menu; Cross goes on to the next.
    uint32_t m_unlockAt = 0;  // when the unlock panel on screen appeared, 0 = not yet
    void drawUnlock() {
        const prof::Note n = m_book.p.pending[0];
        const prof::Kind k = prof::Kind(n.kind);
        rect(-6, -6, 332, 252, rgb(0x101418));
        roundRect(40, 20, 240, 200, kPanel);
        if (!m_unlockAt) m_unlockAt = m_frames;  // DynaText pop_in + bump: k_joker at 0.3 s, k_unlocked_ex at 0.6 s
        if (k == prof::kDeck) dynaText(160, 28, fmt("%s %s", kDecks[n.id].name, k_unlocked_ex), kGold, m_unlockAt + 6);
        else dynaText(160, 24, itemKind(k), kBlue, m_unlockAt + 18), dynaText(160, 40, k_unlocked_ex, kRed, m_unlockAt + 36);  // stacked, as create_UIBox_card_unlock
        itemArt(k, n.id, 160 - kArtW, k == prof::kDeck ? 52 : 58, kArtW * 2, kArtH * 2);
        if (k == prof::kDeck) description(kDecks[n.id], 70, 156, 180);
        else {  // as drawInfo's panel: light text on dark reads on a TV, dark shadowed text on white doesn't
            const char* text = k == prof::kJoker ? kJokerTexts[n.id] : kVoucherTexts[n.id];
            const int lines = wrapped(160, 0, 200, text, kText, false), h = 26 + 7 * lines, y = 200 - h;
            roundRect(50, y - 2, 220, h + 4, kText), roundRect(52, y, 216, h, rgb(0x2c3537));
            label(160, y + 5, itemName(k, n.id), kText, 2), wrapped(160, y + 21, 200, text, kJokerGrey);
        }
        label(160, 206, fmt("X %s", b_continue), kText, 1);
    }
    // The collection (8): a page of tabs, then each tab's grid, paged. m_tab -1: the tabs; m_row: the tab cursor there.
    int m_tab = -1;
    static constexpr prof::Kind kTabs[10] = {prof::kJoker, prof::kDeck, prof::kVoucher, prof::kTarot, prof::kPlanet, prof::kSpectral,
                                             prof::kEdition, prof::kBooster, prof::kTag, prof::kBlind};
    static constexpr const char* kTabNames[10] = {b_jokers, b_decks, b_vouchers, b_tarot_cards, b_planet_cards, b_spectral_cards,
                                                  b_editions, b_booster_packs, b_tags, b_blinds};
    struct Grid { int cols, rows, w, h; };
    static Grid grid(prof::Kind k) {
        switch (k) {
            case prof::kTag: return {6, 4, 44, 34};
            case prof::kBlind: return {6, 5, 44, 30};
            case prof::kEdition: return {5, 1, 56, 56};
            case prof::kVoucher: case prof::kBooster: return {4, 2, 64, 56};
            case prof::kTarot: case prof::kPlanet: case prof::kSpectral: return {6, 2, 48, 56};
            default: return {5, 3, 56, 52};
        }
    }
    bool lockedItem(prof::Kind k, int id) const {
        return (k == prof::kJoker || k == prof::kVoucher || k == prof::kDeck) && m_book.locked(k, id);
    }
    // G.UIDEF.collection (L:3497): the left column (Jokers, Decks, Vouchers, then the consumables in a BLACK group), the right
    // one (Enhanced Cards and Seals left out: no pages for them). Index = kTabs; 10 is Back.
    struct ColButton { int16_t x, y, w, h; };
    static constexpr ColButton kColButtons[10] = {{30, 16, 124, 30}, {30, 50, 124, 22}, {30, 76, 124, 22}, {44, 107, 106, 22}, {44, 131, 106, 22},
                                                   {44, 155, 106, 22}, {166, 43, 124, 22}, {166, 69, 124, 22}, {166, 95, 124, 22}, {166, 121, 124, 34}};
    void drawCollection() {
        if (m_collectionReturn.on) drawFelt(); else drawSwirl();
        if (m_tab < 0) {
            frame(20, 8, 280, 224);
            roundRect(30, 102, 124, 80, kUiBlack);
            for (int i = 0; k_cap_consumables[i]; i++) label(37, 105 + i * 7, (const char[]){k_cap_consumables[i], 0}, kPanel, 1);  // shortcut: stacked, tinyfont can't turn
            for (int i = 0; i < 10; i++) {
                const ColButton& b = kColButtons[i];
                const prof::Kind k = kTabs[i];
                box(b.x, b.y, b.w, b.h, i < 3 || i > 5 ? kRed : rgb(i == 3 ? gc::SECONDARY_SET_Tarot : i == 4 ? gc::SECONDARY_SET_Planet : gc::SECONDARY_SET_Spectral), i == m_row);
                const int ty = b.y + (b.h - 19) / 2, sc = textW(kTabNames[i], 2, true) <= b.w - 6 ? 2 : 1;
                label(b.x + b.w / 2, ty + (sc == 2 ? 0 : 2), kTabNames[i], kText, sc, true);
                label(b.x + b.w / 2, ty + 12, fmt("%d / %d", m_book.count(k), prof::kKindSize[k]), kText, 1);
                if (m_book.anyUnseen(k)) badge(b.x + b.w - 1, b.y + 1);
            }
            backButton(25, 204, 270, m_row == 10);
            return;
        }
        const prof::Kind k = kTabs[m_tab];
        frame(6, 4, 308, 230);
        backButton(11, 206, 298, false);
        if (k == prof::kDeck) {  // the Decks page is the run setup's deck carousel
            deckCycle(m_at, 60, false, false);
            m_book.see(k, m_at);
            return;
        }
        const Grid g = grid(k);
        const int per = g.cols * g.rows, page = m_at / per, pages = (prof::kKindSize[k] + per - 1) / per;
        roundRect(14, 10, 292, 168, kUiBlack);
        if (pages > 1) {  // create_option_cycle: red < > and a red k_page n/N, the L1 / R1 pips outside
            const char* pg = fmt("%s %d/%d", k_page, page + 1, pages);
            const int mw = textW(pg, 2, true) + 12 > 72 ? textW(pg, 2, true) + 12 : 72, l = 160 - mw / 2;
            box(l - 14, 182, 12, 18, kRed, false), label(l - 8, 187, "<", kText, 1);
            box(l, 182, mw, 18, kRed, false), label(160, 186, pg, kText, 2, true);
            box(l + mw + 2, 182, 12, 18, kRed, false), label(l + mw + 8, 187, ">", kText, 1);
            pip(Pad::Button::L1, l - 25, 191), pip(Pad::Button::R1, l + mw + 25, 191);
        }
        const int x0 = 160 - g.cols * g.w / 2;
        for (int i = page * per; i < (page + 1) * per && i < prof::kKindSize[k]; i++) {
            const int w = k == prof::kTag || k == prof::kBlind ? 34 : kArtW, h = k == prof::kTag || k == prof::kBlind ? 28 : kArtH;
            const int c = (i - page * per) % g.cols, r = (i - page * per) / g.cols, ax = x0 + c * g.w + (g.w - w) / 2;
            const int y = 10 + (168 - g.rows * g.h) / 2 + r * g.h + (g.h - h) / 2;
            if (i == m_at) outline(ax, y, w, h);
            if (lockedItem(k, i)) roundRect(ax, y, w, h, rgb(0x3a4446)), label(ax + w / 2, y + h / 2 - 4, k_locked, kInactive, 1);
            else if (!m_book.discovered(k, i) && k == prof::kBlind) roundRect(ax, y, w, h, rgb(0x5b6c6e)), label(ax + w / 2, y + h / 2 - 6, "?", kText);
            else if (!m_book.discovered(k, i)) {
                // the set's undiscovered back, drawn: a rim in its colour round 40% of it on BLACK, as the see-through
                // j_/t_/p_/s_/v_undiscovered sprites look on this panel. shortcut: no art (no RAM for 7 more tiles).
                static constexpr uint32_t kBack[10] = {0x6a8ad0, 0, 0xd8dde6, 0xdba73f, 0x9fd3dd, 0xc4c9d4, 0x6a8ad0, 0xd8dde6, 0xd8dde6, 0};
                const psyqo::Color rim = rgb(kBack[m_tab]);
                roundRect(ax, y, w, h, rim), roundRect(ax + 2, y + 2, w - 4, h - 4, mixColour(kUiBlack, rim, k == prof::kJoker ? 160 : 102));
                label(ax + w / 2, y + h / 2 - 5, "?", kText, 2, true);
            } else if (k == prof::kEdition) art(jokerArt(run::J_001), ax, y, w, h, grey(0x80), Fx{uint8_t(i)});
            else itemArt(k, i, ax, y, w, h);
            if (k == prof::kJoker && m_book.p.jokerWin[i] && !lockedItem(k, i))  // shortcut: a dot in the stake's colour, not the win sticker
                roundRect(ax + w - 8, y + h - 8, 7, 7, rgb(kStakeColours[m_book.p.jokerWin[i] - 1]));
            if (m_book.unseen(k, i)) badge(ax + w - 2, y + 2);
            if (i == m_at) focusAt(ax, y, w, h);
        }
        const char* text = "";
        const bool locked = lockedItem(k, m_at), hidden = locked || !m_book.discovered(k, m_at);
        if (locked) text = k == prof::kJoker ? kJokerUnlock[m_at] : k == prof::kVoucher ? kVoucherUnlock[m_at] : "";
        else if (hidden) text = kUndiscoveredTexts[k];
        else switch (k) {
            case prof::kJoker: text = kJokerTexts[m_at]; break;
            case prof::kTarot: text = m_collectionReturn.on ? currently(kTarotTexts[m_at], kTarotNow[m_at], kTarotNowAt[m_at], m_run.temperance()) : kTarotTexts[m_at]; break;
            case prof::kPlanet: text = kPlanetTexts[m_at]; break;
            case prof::kSpectral: text = kSpectralTexts[m_at]; break;
            case prof::kVoucher: text = kVoucherTexts[m_at]; break;
            case prof::kTag: text = kTagTexts[m_at]; break;
            case prof::kBlind: text = kBlindDefs[m_at].effect; break;
            default: break;
        }
        run::Offer o;  // the type pill, for the sets that have one
        psyqo::Color pc;
        if (k == prof::kJoker) o.set = run::Set::Joker, o.joker.id = run::JokerId(prof::jokerId(m_at));
        else if (k == prof::kTarot || k == prof::kPlanet || k == prof::kSpectral) o.set = run::Set(int(k));
        balloon(locked ? k_locked : hidden ? k_not_discovered : itemName(k, m_at), text, hidden || o.set == run::Set::None ? nullptr : pillFor(o, pc), pc);
        m_fx = -1;
        m_book.see(k, m_at);  // looked at: the "!" goes
    }
    void onCollectionEvent(const Pad::Event& e) {
        using B = Pad::Button;
        if (m_tab < 0) {
            if ((e.button == B::Circle || (e.button == B::Cross && m_row == 10)) && m_collectionReturn.on) {  // opened from the pause: back to it, and the run as it was
                m_screen = m_collectionReturn.screen, m_row = m_collectionReturn.row, m_at = m_collectionReturn.at, m_collectionReturn.on = false;
                openOptions(true, kOptCollection);
                return;
            }
            if (e.button == B::Circle || (e.button == B::Cross && m_row == 10)) { m_screen = Screen::Menu, m_cursor = 2; return; }
            // the nearest button across; Down off a column's foot (and Up off its head) is Back
            static constexpr int8_t kAcross[10] = {6, 6, 7, 8, 9, 9, 1, 2, 3, 4};
            if ((e.button == B::Left || e.button == B::Right) && m_row < 10) m_row = kAcross[m_row];
            if (e.button == B::Up) m_row = m_row == 10 ? 5 : m_row == 0 || m_row == 6 ? 10 : m_row - 1;
            if (e.button == B::Down) m_row = m_row == 10 ? 0 : m_row == 5 || m_row == 9 ? 10 : m_row + 1;
            if (e.button == B::Cross) m_tab = m_row, m_at = 0;
            return;
        }
        const prof::Kind k = kTabs[m_tab];
        const Grid g = grid(k);
        const int n = prof::kKindSize[k], per = g.cols * g.rows;
        int at = m_at;
        if (e.button == B::Circle) { m_tab = -1; return; }
        if (e.button == B::Left) at--;
        if (e.button == B::Right) at++;
        if (e.button == B::Up) at -= g.cols;
        if (e.button == B::Down) at += g.cols;
        if (e.button == B::L1) at -= per;
        if (e.button == B::R1) at += per;
        if (at >= 0 && at < n) m_at = at;
    }
    void drawUse() {
        const int t = useT();
        if (t >= kNoBeat) return;
        const UseShow& u = m_use;
        const int ow = kArtW * 5 / 4, oh = kArtH * 5 / 4, sx = 214 - ow / 2, sy = m_screen == Screen::Pack ? 54 : 70;
        for (int k = 0; k < u.goneN; k++) {
            const run::Card& c = m_run.cards[u.gone[k]];
            if (t < u.gone_) runCard(c, u.goneX[k] + kSmallW / 2, u.goneY[k] + kSmallH / 2, kSmallW, kSmallH, 0, cardTint(c), fx(c));
            else if (t == u.gone_) dissolveCard(c, u.goneX[k], u.goneY[k]);
        }
        if (t == u.burn) dissolve(u.tile, sx, sy, grey(0x80), ow, oh);
        if (t >= u.burn) return;
        const int f = t < kUseIn ? t * 256 / kUseIn : 256, e = 256 - (256 - f) * (256 - f) / 256;  // eased out, as the pack's glide
        int g = 0;
        for (int j = 0; j < 3; j++) if (const int a = useJuice(t - u.juiceAt[j], 20)) g = a;
        const int w = (kArtW + (ow - kArtW) * e / 256) * (100 + g) / 100, h = (kArtH + (oh - kArtH) * e / 256) * (100 + g) / 100;
        const int cx = u.x0 + kArtW / 2 + (sx + ow / 2 - u.x0 - kArtW / 2) * e / 256, cy = u.y0 + kArtH / 2 + (sy + oh / 2 - u.y0 - kArtH / 2) * e / 256;
        art(u.tile, cx - w / 2, cy - h / 2, w, h, grey(0x80), itemFx(u.set));
        if (const int a = t - u.pop; u.nope && a >= 0 && a < kNopeHold + kNopeOut) {
            // the original's attention_text (card.lua:1503-1512): white text that pops in, centred on the card (on a pack, at its
            // top); behind it a turned square in the Tarot colour that grows, then pops out and fades.
            const int cy = m_screen == Screen::Pack ? sy - 3 + 8 : sy + oh / 2, out = a < kNopeHold ? 0 : (a - kNopeHold) * 256 / kNopeOut;
            const int r = a * 7 / 50, ang = 330 + a / 2, cs = icos(ang), sn = isin(ang);  // half of 2 x age/5 s x 2.4 units at 17.5 px
            if (out < 192) {
                if (out >= 96) {  // fading: half over what's there
                    psyqo::Prim::TPage half;
                    half.attr.set(psyqo::Prim::TPageAttr::HalfBackAndHalfFront);
                    viewer.gpu().sendPrimitive(half);
                }
                psyqo::Prim::Quad q(setColour(run::Set::Tarot));
                if (out >= 96) q.setSemiTrans();
                auto v = [&](int dx, int dy) { return psyqo::Vertex{{.x = int16_t(214 + (dx * cs - dy * sn) / 4096), .y = int16_t(cy + (dx * sn + dy * cs) / 4096)}}; };
                q.pointA = v(-r, -r), q.pointB = v(r, -r), q.pointC = v(-r, r), q.pointD = v(r, r);
                viewer.gpu().sendPrimitive(q);
            }
            if (out < 128) dynaText(214, cy - 8, k_nope_ex, kText, m_frames - a, 1, out < 64 ? 3 : 2, CRT, false, false, true);  // pop_out: shrinks, then goes
        }
    }
    // The pack's offer row, off the top while a use plays (back in at the end when choices are left).
    int useSlide() const {
        const int t = useT();
        if (t >= kNoBeat) return 0;
        if (!m_use.close && t >= m_use.end - 12) return (m_use.end - t) * 140 / 12;
        return t < 12 ? t * 140 / 12 : 140;
    }
    // A hand card it made: hidden until its beat, then burning in (Spectral blue, green for copies). Sets m_burn.
    bool madeHidden(int id) {
        const int t = useT();
        for (int k = 0; t < kNoBeat && k < m_use.madeN; k++) {
            if (m_use.made[k] != id) continue;
            if (t < m_use.made_) return true;
            if (t < m_use.made_ + 36) m_burn = 256 - (t - m_use.made_) * 256 / 36, m_burnEdge = m_use.id == run::SP_16 ? kGreen : rgb(gc::SECONDARY_SET_Spectral);
        }
        return false;
    }
    // Card:open (card.lua:1681) and Card:explode (card.lua:1973): the pack juices, then for 1.3 s shakes harder and harder
    // and grows by up to 15%, throwing white sparks, and bursts; its cards then burn in where it was and glide to their row.
    static constexpr int kPackShake = 24 + 78, kPackGlide = 24;
    int16_t m_packTile = -1, m_packX = 0;
    int packAge() const { return m_packTile < 0 ? 1000 : int(m_frames - m_appearAt); }
    void materialize() {
        const int t = int(m_frames - m_appearAt);
        m_burn = t < 36 ? 256 - t * 256 / 36 : -1, m_burnEdge = kGreen;
    }
    void burnColour(const run::Offer& o) { if (o.set != run::Set::Card) m_burnEdge = o.set == run::Set::Joker ? rarityColour(o.joker.id) : setColour(o.set); }
    void dissolve(int tile, int x, int y, psyqo::Color tint = grey(0x80), int w = kArtW, int h = kArtH, const run::Card& card = {}) {
        if (tile < 0 && card.enhancement == run::Enhancement::Glass)
            sound.play(oneOf(snd::kGlass1, int(m_real % 6)), between(q(0.9), q(1.1)), q(0.5)), sound.play(snd::kGeneric1, between(q(0.9), q(1.1)), q(0.5));
        else sound.play(snd::kWhoosh2, between(q(0.9), q(1.1)), q(0.5)), crumple(q(0.9), q(1.1), q(0.5));
        burn(tile, x, y, tint, w, h, card);
    }
    void burn(int tile, int x, int y, psyqo::Color tint = grey(0x80), int w = kArtW, int h = kArtH, const run::Card& card = {}, bool pinch = false) {  // dissolve's look alone
        for (Burning& b : m_burning) if (!b.at) { b = {int16_t(tile), int16_t(x), int16_t(y), int16_t(w), int16_t(h), m_frames, tint, card, pinch}; return; }
    }
    // A food Joker's last word: it goes with tarot1 and a pinch (card.lua:2761...3605), not start_dissolve's sounds.
    static bool eaten(const char* s) { return s && (s == k_eaten_ex || s == k_extinct_ex || s == k_melted_ex || s == k_drank_ex); }
    // A playing card going: Card:shatter for Glass (white, 0.35 s), else start_dissolve.
    void dissolveCard(const run::Card& c, int x, int y) {
        dissolve(-1, x, y, cardTint(c), kSmallW, kSmallH, c);
        if (c.enhancement == run::Enhancement::Glass) for (int k = 0; k < 10; k++) spark(x + kSmallW / 2, y + kSmallH / 2, kSmallW / 2, kSmallH / 2, kText, 30);
    }
    void drawBurning() {
        if (m_sold.at && m_frames - m_sold.at < 12) art(m_sold.tile, m_sold.x, m_sold.y, kArtW, kArtH, grey(0x80));
        else if (m_sold.at) m_sold.at = 0, sound.play(snd::kCoin2), dissolve(m_sold.tile, m_sold.x, m_sold.y);  // shortcut: without its pop
        for (Burning& b : m_burning) {
            if (!b.at) continue;
            if (b.pinch) {  // card.lua:2761: closes sideways in 0.3 s
                const int age = int(m_frames - b.at), left = 18 - age, d = juice(age, 24);  // and its pop as it starts
                const int w = b.w * left / 18 * (100 + d) / 100, h = b.h * (100 + d) / 100;  // shortcut: without juice_up's turn
                if (left <= 0) b.at = 0;
                else art(b.tile, b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, w, h, b.tint);
                continue;
            }
            const bool glass = b.tile < 0 && b.card.enhancement == run::Enhancement::Glass;
            const int t = int(m_frames - b.at), len = glass ? 21 : 42;
            if (t >= len) { b.at = 0; continue; }
            m_burn = t * 256 / len, m_burnEdge = glass ? kText : kOrange;
            if (b.tile < 0) runCard(b.card, b.x + b.w / 2, b.y + b.h / 2, b.w, b.h, 0, b.tint, {});
            else art(b.tile, b.x, b.y, b.w, b.h, b.tint);
            m_burn = -1;
        }
    }
    // A blind's chip (BlindChips.png), its 21 frames at G.ANIMATION_FPS = 10.
    static_assert(kChipBlinds == kBlindIds);
    int chipTile(int blind) const { return kChipArt + blind * kChipFrames + int(m_real / 6) % kChipFrames; }  // ambient: real time at any game speed
    void chip(int blind, int x, int y, int size = kChipSize) { art(chipTile(blind), x, y, size, size); }
    void stakePip(int x, int y, int size = 8) {  // the run's stake chip, as the HUD's stake_sprite
        const Entry& st = kStakes[m_run.stake - 1];
        sprite(kPages - 1, (st.posY * 5 + st.posX) * 29, 146, 29, 29, x, y, size, size);
    }
    // juice_card_until: these pulse every 0.8 s while they wait for their moment.
    bool waitingJuice(const run::Joker& j) const {
        const bool round = m_screen == Screen::Table;
        switch (j.id) {
            case run::J_051: return round && !m_run.handsPlayed;
            case run::J_095: return round && !m_run.discardsUsed;
            case run::J_137: return j.uses >= run::J_137_extra;
            case run::J_025: return (m_run.handsTotal - j.since) % (run::J_025_extra_every + 1) == run::J_025_extra_every;
            default: return false;
        }
    }
    int waitPulse(const run::Joker& j) const { return waitingJuice(j) ? juice(int(m_real % 48), 10) : 0; }
    static int jokerArt(int id) { return kJokerArt + run::kJokerSales[id].order - 1; }
    static int itemArt(run::Set set, int id) { return (set == run::Set::Tarot ? kTarotArt : set == run::Set::Planet ? kPlanetArt : kSpectralArt) + id; }
    // As cardTint: the editions are in edDraw, Negative in the CLUT.
    static psyqo::Color jokerTint(const run::Joker& j) {
        return j.debuffed ? rgb(0x706666) : rgb(0x808080);
    }
    // A picture in the shop's place for a tile: centred in it, outlined when the cursor is on it, its price below.
    void artTile(int tile, int x, int y, bool selected, const char* below, psyqo::Color tint = grey(0x80), Fx f = {});
    // G.FUNCS.wipe_on / wipe_off: a cover fades in over 0.4 s in 4 steps, the deck back pops in its middle, the screen
    // changes under it, and it fades away again. Input waits meanwhile.
    static constexpr int kWipe = 24, kWipeHold = 12;
    uint32_t m_wipeAt = 0;
    void (MainScene::*m_wipeThen)() = nullptr;
    void wipe(void (MainScene::*then)()) { if (!m_wipeAt) m_wipeAt = m_frames, m_wipeThen = then; }
    void toMenu() { enterMenu(kFromGame); }
    void drawWipe() {
        if (!m_wipeAt) return;
        const int t = int(m_frames - m_wipeAt);
        if (t >= kWipe && m_wipeThen) (this->*m_wipeThen)(), m_wipeThen = nullptr;
        if (t >= 2 * kWipe + kWipeHold) { m_wipeAt = 0; return; }
        const int level = t < kWipe ? t : t < kWipe + kWipeHold ? kWipe : 2 * kWipe + kWipeHold - t, steps = level * 4 / kWipe;
        psyqo::Prim::TPage half;
        half.attr.set(psyqo::Prim::TPageAttr::HalfBackAndHalfFront);
        viewer.gpu().sendPrimitive(half);
        for (int i = 0; i < steps; i++) {  // each half-blend covers half of what's left; the 4th is solid
            psyqo::Prim::Rectangle r(kUiBlack);
            if (i < 3) r.setSemiTrans();
            r.position = {{.x = 0, .y = 0}}, r.size = {{.x = 320, .y = 240}};
            viewer.gpu().sendPrimitive(r);
        }
        if (steps >= 3) {
            const int d = juice(t - kWipe / 2, 20);
            smallCardRot(back(), 160, 120, 52 + 52 * d / 100, 70 + 70 * d / 100, 0);
        }
    }
    // The splash (docs/sound.md 2.4): the background alone while the pad plays, until music1 starts. Skipped: main_menu()
    // without 'splash', whose timings are kFromGame's; the pad fades as SPLASH_VOL drops it, then music1 starts.
    bool m_splash = true;
    void skipSplash() { m_splash = false, enterMenu(kFromGame); }
    void enterMenu(const Intro& intro) {
        m_screen = Screen::Menu; m_cursor = 0; m_menuT = 0; m_intro = &intro;
        m_tutPart = tut::kNone;  // not finished: it doesn't come back
        if (!m_tut.complete && m_tut.has(tut::kBigBlind)) m_tut.complete = true, saveTut();  // docs/tutorial.md phase 1 rule 4
    }

    void drawSwirl();
    void drawSplash(int f);
    void light(int r1, int r0);
    uint16_t m_splashT = 0, m_flashT = 0;
    uint8_t m_vortexLo = 0;
    // B9: the run's background (background.fs): the swirl's frames in the colour of the moment, eased over 0.6 s
    // (card.lua's blind background easing): green for the two plain blinds, the Boss's own colour against a Boss.
    // shortcut: splash.fs frames, not background.fs's own; precompute those in png2psx.py when it matters
    // background.fs's three colours and contrast (in 1/256), plus the panel rim (DYN_UI.MAIN) eased with them:
    // ease_background_colour_blind (docs/backgrounds.md). Eased linearly over 36 frames from where they are.
    struct Backdrop { psyqo::Color c, l, d, rim; int contrast; };
    static bool same(const Backdrop& a, const Backdrop& b) {
        auto eq = [](psyqo::Color x, psyqo::Color y) { return x.r == y.r && x.g == y.g && x.b == y.b; };
        return eq(a.c, b.c) && eq(a.l, b.l) && eq(a.d, b.d) && eq(a.rim, b.rim) && a.contrast == b.contrast;
    }
    static constexpr psyqo::Color kNoRim = rgb(0x2c3537);  // the panel's own colour: no rim
    Backdrop m_bgFrom = {rgb(tint::scale(gc::BLIND_Small, .9)), rgb(tint::scale(gc::BLIND_Small, 1.3)), rgb(tint::scale(gc::BLIND_Small, .7)), kNoRim, 256}, m_bgTo = m_bgFrom;
    uint32_t m_bgAt = 0;
    Backdrop backdropFor() const;
    Backdrop bgNow() const {
        const int t = int(m_frames - m_bgAt), f = t >= 36 ? 256 : t * 256 / 36;
        return {mixColour(m_bgFrom.c, m_bgTo.c, f), mixColour(m_bgFrom.l, m_bgTo.l, f), mixColour(m_bgFrom.d, m_bgTo.d, f),
                mixColour(m_bgFrom.rim, m_bgTo.rim, f), m_bgFrom.contrast + (m_bgTo.contrast - m_bgFrom.contrast) * f / 256};
    }
    // The packs' particle layers (game.lua's update_*_pack): ambient motes over the background, apart from m_parts so
    // scoring sparks are never short. Positions and speeds in 1/256 px. kind: the pack's, -1 none.
    struct Mote { int32_t x, y; int16_t vx, vy; uint16_t age, life; uint8_t size; psyqo::Color c; };
    // Past the run in g_bank (kRunAt), as m_mo: RAM is full. createScene clears them. Then the card files' icons (kIconsAt).
  public:
    static constexpr int kMotesAt = (kRunAt + int(sizeof(run::Run)) + 7) & ~7, kMotesSize = 48 * int(sizeof(Mote)), kIconsAt = kMotesAt + kMotesSize;
  private:
    static_assert(kIconsAt + 2 * sizeof(psyqo::MemoryCardFileSystem::Icon) <= snd::kBankSize);
    Mote (&m_motes)[48] = *reinterpret_cast<Mote (*)[48]>(g_bank + kMotesAt);
    static psyqo::MemoryCardFileSystem::Icon& cardIcon(int k, uint16_t c) {  // k: 0 profile, 1 run; filled for each write
        auto& i = reinterpret_cast<psyqo::MemoryCardFileSystem::Icon*>(g_bank + kIconsAt)[k];
        i.frameCount = 1, i.clut[0] = 0, i.clut[1] = 0x7fff, i.clut[2] = c;
        return i;
    }
    int m_moteKind = -1;
    uint32_t m_motesAt = 0, m_motesOutAt = 0;  // the layer's fade in (1 s) and fade out (1 s, 0 = not leaving)
    uint32_t m_moteSeed = 0x9e3779b9u;
    uint32_t moteRand() { m_moteSeed ^= m_moteSeed << 13, m_moteSeed ^= m_moteSeed >> 17, m_moteSeed ^= m_moteSeed << 5; return m_moteSeed; }
    void spawnMote(bool meteor, bool anyAge);
    void startMotes(int kind);
    void drawMotes();
    void drawFelt();
    void swirl(int clut, int div);
    void drawPanel();
    void drawSetup();
    void drawSeed();
    void padIcon(int digit, int x, int y, int scale = 1);
    // Button b's pip centred at (cx, cy), kPipPx square. shortcut: no drawn fallback (3.2): gamepad_ui.png ships with every 1.0.1 build.
    void pip(Pad::Button b, int cx, int cy) { if (const int col = kPipCol[int(b)]; col >= 0) icon(col, cx - kPipPx / 2, cy - kPipPx / 2, kPipPx); }
    // The strip's cell col (a pip, or kTrophy / kCheck from icons.png) at (x, y), size px square, tinted (0x80 as it is).
    static constexpr int kTrophy = 10, kCheck = 11;
    void icon(int col, int x, int y, int size, psyqo::Color tint = grey(0x80)) {
        psyqo::Prim::TexturedQuad q(tint);
        q.tpage.setPageX(kPipX / 64).setPageY(kPipY / 256).set(psyqo::Prim::TPageAttr::Tex4Bits);
        q.clutIndex = psyqo::PrimPieces::ClutIndex((kPipClutX + 16 * col) / 16, kPipClutY);
        const int u = (kPipX % 64) * 4 + col * kPipPx, v = kPipY % 256;
        q.pointA = {{.x = int16_t(x), .y = int16_t(y)}}, q.pointB = {{.x = int16_t(x + size), .y = int16_t(y)}};
        q.pointC = {{.x = int16_t(x), .y = int16_t(y + size)}}, q.pointD = {{.x = int16_t(x + size), .y = int16_t(y + size)}};
        q.uvA = {.u = uint8_t(u), .v = uint8_t(v)}, q.uvB = {.u = uint8_t(u + kPipPx), .v = uint8_t(v)};
        q.uvC.u = uint8_t(u), q.uvC.v = uint8_t(v + kPipPx), q.uvD.u = uint8_t(u + kPipPx), q.uvD.v = uint8_t(v + kPipPx);
        viewer.gpu().sendPrimitive(q);
    }
    void onSeedEvent(const Pad::Event& e);
    void onSetupEvent(const Pad::Event& e);
    bool m_challengeTab = false;  // run setup's tab: b_challenges, else b_new_run
    bool m_continueTab = false;   // b_continue: the saved run, shown; only with a save (can_continue)
    void setupTab(bool challenges) { m_challengeTab = challenges, m_continueTab = false, m_focus = challenges && !m_book.challenges() ? kFocusBack : kFocusPlay; }  // kFocusPlay: its main button
    void openSetup(bool challenges = false) { m_screen = Screen::Setup, setupTab(challenges), m_continueTab = !challenges && m_savedSize; }  // run_setup: Continue chosen with a save
    void startRun();
    // The cursor: the same soft, pulsing additive glow the hand cards get, drawn behind what it marks.
    void outline(int x, int y, int w, int h) {
        if (m_under) return;
        int pulse = icos(int(m_real) * 20);
        psyqo::Prim::TPage add;
        add.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront).setDithering(CRT);
        viewer.gpu().sendPrimitive(add);
        for (int e = 3; e >= 1; e--) {  // three widening layers: brighter towards the middle
            psyqo::Prim::Rectangle glow(grey((14 + 6 * pulse / 4096) * (4 - e) / 2));
            glow.setSemiTrans();
            glow.position = {{.x = int16_t(x - e), .y = int16_t(y - e)}};
            glow.size = {{.w = int16_t(w + 2 * e), .h = int16_t(h + 2 * e)}};
            viewer.gpu().sendPrimitive(glow);
        }
    }
    // Scale 1 is tinyfont.py's; from 2 up it's the original's m6x11plus, at scale / 2. It is bold already: `bold` changes nothing.
    static int advance(char ch, int scale) {
        const int i = (ch < 32 || ch > 126 ? '?' : ch) - 32;
        return scale > 1 ? kBigAdvance[i] * scale / 2 : kFontAdvance[i];
    }
    // A note under a tray Joker, moved right so it doesn't run under the side panel (the original's screen is wider).
    int trayCx(int cx, const char* s) { const int w = textW(s, 1); return cx - w / 2 < 110 ? 110 + w / 2 : cx; }
    int textW(const char* s, int scale = 2, bool = false) {
        int w = 0;
        for (; *s; s++) if (*s == 030 && s[1]) s++; else if (*s >= 32) w += advance(*s, scale);  // control bytes take no room
        return w - (scale > 1 ? scale / 2 : 1);
    }
    void label(int cx, int y, const char* s, psyqo::Color c = kText, int scale = 2, bool bold = false);  // centred, with a shadow
    // scale_number (button_callbacks.lua:1905): the first of 3, 2 bold, 2, 1, from step `from`, whose text fits w px.
    struct Fit { int sc; bool bold; };
    Fit fit(const char* s, int w, int from = 0) {
        static constexpr Fit kSteps[4] = {{3, false}, {2, true}, {2, false}, {1, false}};
        int i = from;
        while (i < 3 && textW(s, kSteps[i].sc, kSteps[i].bold) > w) i++;
        return kSteps[i];
    }
    void fitLabel(int cx, int cy, const char* s, psyqo::Color c, int w, int from = 0) {  // centred on cy
        const Fit f = fit(s, w, from);
        label(cx, cy - 5 * f.sc / 2, s, c, f.sc, f.bold);
    }
    // DynaText (engine/text.lua), centred: letter i pops in at at + 2i, the size pulses up one step for 0.3 s, and the
    // letters wave by bump px.
    void dynaText(int cx, int y, const char* s, psyqo::Color c, uint32_t at, int bump = 2, int scale = 2, bool shadow = CRT, bool bold = false, bool real = false, bool silent = false) {
        const int t = int((real ? m_real : m_frames) - at), sc = t >= 4 && t < 14 ? scale + 1 : scale;
        int x = cx - textW(s, sc, bold) / 2;
        const int n = int(__builtin_strlen(s));
        if (scale >= 2 && !silent)  // the small ones are silent in the Lua; from 10 letters up, every second one
            for (int i = 0; i < n; i += n < 10 ? 1 : 2) if (real ? m_real == at + i * 2 : passed(at + i * 2)) sound.play(snd::kPaper1, q(0.45) + between(0, q(0.05)) + q(0.3) * i / n);
        for (int i = 0; s[i]; i++) {
            const char g[2] = {s[i], 0};
            if (t >= i * 2) text(x, y - (sc - scale) * 3 + bump * isin(int(m_real) * 8 + i * 40) / 4096, g, c, sc, shadow, bold);
            x += advance(g[0], sc);  // as text() advances
        }
    }
    int8_t m_quip = 0;  // Jimbo's line on the game over or win screen
    static const char* fmt(const char* f, ...) {
        static char buf[72];  // the peek deck's face-down legend is the longest, 57 characters
        va_list ap;
        va_start(ap, f);
        vsnprintf(buf, sizeof(buf), f, ap);
        va_end(ap);
        return buf;
    }
    void description(const Entry& e, int x, int y, int w, bool locked = false, int scale = 2);
    void cycle(int x, int y, int w, int h, bool enabled, bool focused);
    void drawMenu();
    void drawBlindSelect();
    void deckCycle(int d, int y, bool focused, bool stakes);
    void blindColumn(int i, int x, int y, int w, bool info);
    void drawPrompt();
    void drawTable();
    void drawSidebar(const char* line1 = nullptr, const char* line2 = nullptr);  // no lines: the current blind
    void drawPile(int x, int y, int countY);
    void drawScore();
    void drawDeck();

    // Debug side (debug.h): runs the host's queued presses, then answers with the state.
    void debugTick();
    void debugState();
    bool settled() const;
    psyqo::Color blindColour(int slot) const { return slot == run::kBoss ? rgb(m_run.def(slot).colour) : slot == run::kBig ? kOrange : kBlue; }
    static const char* num(double v) { static char buf[24]; return run::formatNumber(buf, v); }
    // The picture of a card of the run: suit * 13 + rank. Not its id, as two cards can look the same.
    int face(int id) const { return m_run.cards[id].suit * 13 + m_run.cards[id].rank - 2; }
    const char* cardName(int id) const {
        static char name[3];
        name[0] = "23456789TJQKA"[face(id) % 13], name[1] = "HCDS"[face(id) / 13];
        return name;
    }
    int m_dbgPress = 0, m_dbgTimer = 0;
    Screen m_loggedScreen = Screen::Deck;
    int m_rngTest = 0;

    Screen m_screen = Screen::Menu;
    int m_cursor = 0;
    // The table's tray cursor: -1 on the hand, else a Joker (0..count-1) or, after them, a consumable.
    int m_tray = -1;
    // X held on the table: Left/Right then move what's under the cursor. moved: it did (no tap on release);
    // picked: the press picked or unpicked a card, undone once it moves.
    bool m_grab = false, m_grabMoved = false, m_grabPicked = false;
    uint32_t m_frames = 0;
    uint64_t m_entropy = 0;  // when every button went down or up since boot; picks the random seeds
    luarng::Seeds m_seeds;  // G.GAME.pseudorandom for the current run
    int m_menuT = 0;
    // run setup: G.PROFILES[..].MEMORY.deck / .stake, G.run_setup_seed
    int m_focus = kFocusPlay, m_deck = 0, m_stake = 0;
    bool m_seeded = false;
    seedcode::Code m_typed;    // the code entered in run setup; kept when the toggle is switched off
    seedcode::Code m_runCode;  // the current run's seed as buttons
    const Intro* m_intro = &kFromSplash;
    run::Run& m_run = *reinterpret_cast<run::Run*>(g_bank + kRunAt);  // in g_bank: kRunAt
    // The last hand's scoring being shown: frames since Play, 0 = none. Input waits for it.
    int m_scoreT = 0;
    int m_hookHold = 0;  // game ticks m_scoreT stays at 1 while BL_14's discard plays (blind.lua:485 delay(0.7))
    double m_scoreBefore = 0;  // round score and money to show until the total lands
    int m_moneyBefore = 0;
    int m_noteT = 0;  // frames since something happened between hands, 0 = nothing to tell
    int m_endT = 0;  // frames until the decided round ends, 0 = still playing
    // The won round's end_of_round beats: each Joker note over its Joker in turn, then on to m_after. m_outro: the
    // Jokers from before the round ended, so one that leaves stays until its note is shown.
    int m_outroT = 0;
    run::Jokers& m_outro = *reinterpret_cast<run::Jokers*>(g_bank + kOutroAt);
    Screen m_after = Screen::CashOut;
    const run::Jokers& shownJokers() const { return m_scoreT ? m_run.last.jokers : m_outroT ? m_outro : m_run.jokers; }  // the tray's
    // The Joker in the tray the note on now is about, or -1. It's said at that Joker, as the original, not in a box.
    // shortcut: with two of the same Joker, the first says it
    // Moveable:juice_up runs on G.TIMERS.REAL: 0.4 s at any game speed. When each tray Joker (by slot) and played card
    // (by place) last began one, in m_real; tick() sets them as a beat or note starts.
    uint32_t m_kickJ[run::kMaxJokers] = {}, m_kickC[kHand] = {};
    int kickAge(uint32_t at) const { return at ? int(m_real - at) : 99; }
    int noteJoker() const {
        const int i = (m_noteT - 1) / kNoteTime;
        if (!m_noteT || m_outroT || i >= m_run.noteCount) return -1;
        const run::Jokers& js = shownJokers();
        // its slot (F4: twins, and the copying Jokers shaking for what they copy), while that Joker is still there
        if (const int k = m_run.notes[i].joker; k >= 0 && k < js.count &&
            (run::jokerName(js.list[k].id) == m_run.notes[i].who || js.list[k].id == run::J_123 || js.list[k].id == run::J_138)) return k;
        for (int k = 0; k < js.count; k++) if (run::jokerName(js.list[k].id) == m_run.notes[i].who) return k;
        return -1;
    }
    void noteBox(int x, int y) {  // the note on now, if no Joker says it; tick() advances it
        const int i = (m_noteT - 1) / kNoteTime;
        if (m_noteT && i < m_run.noteCount && noteJoker() < 0 && m_sold.who && m_run.notes[i].who == m_sold.who)
            statusText(trayCx(m_sold.x + kArtW / 2, noteWords(m_run.notes[i])), m_sold.y + kArtH + 1, noteWords(m_run.notes[i]), m_run.notes[i].what ? kRed : kGold, (m_noteT - 1) % kNoteTime, kNoteTime);
        else if (m_noteT && i < m_run.noteCount && noteJoker() < 0) popText(x, y, noteText(i), kGold, (m_noteT - 1) % kNoteTime, kNoteTime);
    }
    // The end of a round (state_events.lua:180-247): each held card that pays says so, then the hand goes to the discard
    // pile, and only then the cash out. m_sweepK: the hand card whose turn it is, kHand once they leave, -1 not yet. m_endT times it.
    int8_t m_sweepK = -1, m_sweepRep = 0;  // m_sweepRep: its step, odd ones k_again_ex (SE:180-247)
    int16_t m_goldOwed = 0;  // Gold Cards' money defeat() added but the sweep hasn't paid yet: run::EN_07_h_dollars per step
    int outroNote(int k) const {  // the k-th note about a Joker, or -1
        for (int i = 0; i < m_run.noteCount; i++) if (m_run.notes[i].joker >= 0 && k-- == 0) return i;
        return -1;
    }
    void finishRound();
    // What the blind asked for: beating a boss moves the ante on before its cash out.
    double shownTarget() {
        const bool past = m_run.blind == run::kBoss && m_run.states[run::kBoss] == run::BlindState::Defeated;
        m_run.ante -= past;
        const double t = m_run.target();
        m_run.ante += past;
        return t;
    }
    uint8_t m_hand[kHand];
    bool m_picked[kHand];
    int m_handCount = 0;
    uint8_t m_played[kHand];  // the last hand played, shown in the play area
    run::Enhancement m_playedLook[kHand];  // their enhancements before the hand: what they show until a beat changes it
    int m_playedCount = 0;
    // Cards on their way to the discard pile, off the right of the screen: discarded, or played once scored.
    uint8_t m_gone[2 * kHand];
    int m_goneCount = 0;
    void toDiscard(int c, int wait) { if (m_goneCount < 2 * kHand) m_mo[c].wait = uint8_t(wait), m_gone[m_goneCount++] = uint8_t(c); }
    // Pick animation: a damped spring per hand slot, in 1/16 px.
    int16_t m_lift[kHand] = {}, m_liftVel[kHand] = {};
    // Where each card of the run is drawn, gliding towards wherever the layout puts it.
    // x, y, v in 1/16 px; wait in frames; onPile: not drawn until it leaves; back, flip: shown().
    struct Motion { int16_t x, y, vx, vy; uint8_t wait; bool onPile : 1, back : 1; uint8_t flip : 5; };
    static_assert(sizeof(Motion) <= 12);
    Motion (&m_mo)[run::kMaxCards] = *reinterpret_cast<Motion (*)[run::kMaxCards]>(g_bank + kFarAt);
    int m_drawWait = 0;
    bool m_sortSuit = false;  // CardArea config.sort: false = 'desc' (rank), true = 'suit desc'
    // Card:get_nominal order, high first. Our index is suit*13 + rank (H, C, D, S; 2..A);
    // the game ranks suits S > H > C > D on ties and in the suit sort.
    static int sortKey(int c, bool bySuit) {
        static constexpr int8_t kSuitOrder[4] = {2, 1, 0, 3};
        int rank = c % 13, suit = kSuitOrder[c / 13];
        return bySuit ? suit * 13 + rank : rank * 4 + suit;
    }
    void sortHand();  // stagger for the next cards drawn from the pile
    // Moveable:move_xy at 60 fps (engine/moveable.lua:408-410, game.lua:2618): eased towards the target, its speed capped
    // (1 unit ~ 17.5 px). Returns the card's position in px.
    void moveSound(bool down) {  // draw_card: higher with each card of a deal, lower with each one discarded
        if (m_real - m_dealtAt > 15) m_dealt = 0;
        const int up = q(0.2) * (m_dealt < 8 ? m_dealt : 8) / 8;
        m_dealt++, m_dealtAt = m_real;
        sound.play(snd::kCard1, down ? q(0.85) - up : q(0.85) + up, q(0.6));
    }
    psyqo::Vertex glide(int c, int tx, int ty) {
        Motion& m = m_mo[c];
        if (m.wait) { if (!--m.wait) moveSound(tx == 340); return {{.x = int16_t(m.x / 16), .y = int16_t(m.y / 16)}}; }
        auto step = [](int16_t& p, int16_t& v, int t) {
            int nv = (v * 445 + (t * 16 - p) * 338) / 1024;
            if (nv > 320) nv = 320;  // shortcut: per-axis cap, not the Lua's length cap; fine at these speeds
            if (nv < -320) nv = -320;
            v = int16_t(nv), p = int16_t(p + nv);
        };
        step(m.x, m.vx, tx);
        step(m.y, m.vy, ty);
        return {{.x = int16_t(m.x / 16), .y = int16_t(m.y / 16)}};
    }
    bool m_jokersBack = false;  // the boss that flips and shuffles the Jokers turns them all at once: one flip for the row, as shown()'s
    uint8_t m_jokersFlip = 0;
    const run::Card m_backCard = [] { run::Card c{}; c.faceDown = true; return c; }();
    int8_t m_juice[kHand] = {};  // frames left of the pick "pop" (Moveable:juice_up), 0 = none
    // The hand the picked cards make, for the preview. Returns how many are picked; hidden: one is face down.
    int preview(run::Detected& hand, bool& hidden) const {
        uint8_t ids[kHand];
        int n = 0;
        hidden = false;
        for (int i = 0; i < m_handCount; i++)
            if (m_picked[i]) hidden |= m_run.cards[m_hand[i]].faceDown, ids[n++] = m_hand[i];
        if (n) hand = m_run.detect(ids, n);
        return n;
    }
    // How far the scoring shown has got: beats so far, -1 while the cards fly in; all + 1 once the total is in.
    int scoreStep() const {
        const int t = beatClock(), n = m_run.last.beatCount;
        return t < 0 ? -1 : t / kCardBeat + 1 > n ? n + 1 : t / kCardBeat + 1;
    }
    // Frames of beats so far: the total's window left out (frozen at its start), -1 while the cards fly in.
    int beatClock() const {
        int t = m_scoreT - (m_playedCount * 6 + 16);
        const int at = m_run.last.totalAt * kCardBeat;
        return t < 0 ? -1 : t < at ? t : t < at + kTotalLen ? at : t - kTotalLen;
    }
    // Frames into the total's window, or -1 outside it.
    int totalAge() const {
        const int t = m_scoreT - (m_playedCount * 6 + 16) - m_run.last.totalAt * kCardBeat;
        return m_scoreT && t >= 0 && t < kTotalLen ? t : -1;
    }
    // The beat on show right now, if any.
    const run::Beat* beatNow() const {
        int step = m_scoreT && totalAge() < 0 ? scoreStep() : 0;
        return step > 0 && step <= m_run.last.beatCount ? &m_run.last.beats[step - 1] : nullptr;
    }
    // The i-th played card's enhancement as the beats shown so far left it: the face-to-Gold Joker's turns it Gold, the enhancement-eating Joker's plain
    // (run.h before(): the only beats with kicks), as set_ability in their events (CL:3443, 3465).
    run::Enhancement playedLook(int i) const {
        run::Enhancement e = m_playedLook[i];
        const int step = scoreStep();
        for (int b = 0; b < step && b < m_run.last.beatCount; b++)
            if (m_run.last.beats[b].kicks >> i & 1) e = m_run.last.beats[b].say == k_gold ? run::Enhancement::Gold : run::Enhancement::None;
        return e;
    }
    // Has the i-th played card already been destroyed on screen?
    bool destroyedYet(int i) const {
        return (m_run.last.destroyed >> i & 1) && (!m_scoreT || scoreStep() > m_run.last.destroyedAt[i]);
    }
    // Centred small text, broken at spaces to fit w.
    int wrapped(int cx, int y, int w, const char* s, psyqo::Color c, bool draw = true, bool shadow = true, psyqo::Color v = {});  // returns the lines
    const char* bossText() const;
    // The shop, an open pack and your cards. Every tile on them is an Offer.
    static const char* offerName(const run::Offer& o);
    const char* offerText(const run::Offer& o) const;
    void tile(int x, int y, const char* name, psyqo::Color c, bool selected, const char* below = nullptr);
    void drawOffer(const run::Offer& o, int x, int y, bool selected, const char* below = nullptr);
    void drawInfo(const char* name, const char* what, const psyqo::Color* rim = nullptr, const char* pill = nullptr, psyqo::Color pillC = {}, psyqo::Color v = {});
    // The card's description in a balloon by it (the original's hover popup): under the focused card (focusAt), above
    // it if there's no room; the name, the text dark on white, then a pill (rarity or set) or why the press did nothing.
    // docs/text-colours.md 4.5: a text's V:1 colour, from the run.
    psyqo::Color varColour(const run::Offer& o) const {
        const uint32_t kSuit[4] = {suitHex(0), suitHex(1), suitHex(2), suitHex(3)};  // by Suit: hearts, clubs, diamonds, spades (G.C.SUITS)
        if (o.set == run::Set::Joker && o.joker.id == run::J_099) return rgb(kSuit[m_run.ancientSuit]);
        if (o.set == run::Set::Joker && o.joker.id == run::J_127) return rgb(kSuit[m_run.idolSuit]);
        if (o.set == run::Set::Joker && o.joker.id == run::J_103) return rgb(kSuit[m_run.castleSuit]);
        if (o.set == run::Set::Tarot && o.id >= run::TA_18 && o.id <= run::TA_20) return rgb(kSuit[o.id == run::TA_18 ? run::kDiamonds : o.id == run::TA_19 ? run::kClubs : run::kHearts]);
        if (o.set == run::Set::Tarot && o.id == run::TA_22) return rgb(kSuit[run::kSpades]);
        if (o.set == run::Set::Planet) {
            const int level = m_run.handTypes.state[run::kPlanetHands[o.id]].level;
            return level <= 1 ? kPanel : rgb(kHandLevel[(level > 7 ? 7 : level) - 1]);
        }
        return {};
    }
    void balloon(const char* name, const char* what, const char* pill, psyqo::Color pillC, psyqo::Color v = {}) {
        if (using_() || m_under) return;  // none while a card is being used and its show plays, wherever it is, nor under an overlay
        // card_h_popup (L:1072): a JOKER_GREY-light rim round a near-black; the name 2 bold, the text dark on white,
        // then the type pill at scale 2. As wide as its content, 48..136.
        int w = textW(name, 2) + 14;
        if (const int tw = textW(what, 1) + 14; *what && tw > w) w = tw;
        if (pill && textW(pill, 1) + 24 > w) w = textW(pill, 1) + 24;
        w = w < 48 ? 48 : w > 136 ? 136 : w;
        const int lines = *what ? wrapped(0, 0, w - 14, what, kBlack, false) : 0, foot = pill ? 14 : 0;
        const int h = 17 + (lines ? lines * 7 + 5 : 0) + foot + 3;
        int x = m_fx + m_fw / 2 - w / 2, y = m_fy + m_fh + 3;
        if (m_screen == Screen::Shop && m_row <= 1 && m_tray < 0) {  // align_h_popup: 'cl' by a shop card; 'cr' when the left has no room
            x = m_fx - w - 1, y = m_fy + m_fh / 2 - h / 2;
            if (x < 2) x = m_fx + m_fw + 1;  // clamping it would cover its own card
            const int tags = m_row ? kVoucherY : m_fy;  // not up over the row's price tags (row 1: the voucher's top, the lowest)
            if (y < tags) y = tags;
            if (!m_row && y > kPackY - 11 - h) y = kPackY - 11 - h;  // nor down over row 1's: a tall one rises instead
        } else if (y + h > 238) y = m_fy - h - 3;
        x = x < 2 ? 2 : x > 318 - w ? 318 - w : x;
        y = y < 2 ? 2 : y > 238 - h ? 238 - h : y;
        roundRect(x, y + 1, w, h, darken(kTipRim)), roundRect(x, y, w, h, kTipRim);
        roundRect(x + 2, y + 2, w - 4, h - 4, kTipBody);
        const bool big = textW(name, 2) <= w - 8;
        label(x + w / 2, y + (big ? 4 : 6), name, kText, big ? 2 : 1);
        if (lines) roundRect(x + 4, y + 16, w - 8, lines * 7 + 4, kText), wrapped(x + w / 2, y + 18, w - 14, what, kPanel, true, false, v);
        if (!foot) return;
        const int fy = y + h - foot - 2;
        const int pw = textW(pill, 1) + 10 > 32 ? textW(pill, 1) + 10 : 32;
        roundRect(x + (w - pw) / 2, fy + 4, pw, 9, darken(pillC)), roundRect(x + (w - pw) / 2, fy + 3, pw, 9, pillC);
        label(x + w / 2, fy + 5, pill, kText, 1);
    }
    static const char* pillFor(const run::Offer& o, psyqo::Color& c) {
        if (o.set == run::Set::Joker) {
            static constexpr const char* kRarity[4] = {k_common, k_uncommon, k_rare, k_legendary};
            c = rarityColour(o.joker.id);
            return kRarity[(run::kJokerSales[o.joker.id].rarity - 1) & 3];
        }
        if (o.set == run::Set::Card) return nullptr;  // playing cards have no pill
        c = setColour(o.set);
        return o.set == run::Set::Tarot ? k_tarot : o.set == run::Set::Planet ? k_planet : k_spectral;
    }
    // The shelf's Jokers in their L_BLACK panel (x 164..314), as tile x (the card is kTileW - kArtW over half of it).
    static int shelfX(int i, int n) {
        const int step = n > 1 && (138 - kArtW) / (n - 1) < 46 ? (138 - kArtW) / (n - 1) : 46;
        return 241 - (step * (n - 1) + kArtW) / 2 + i * step - (kTileW - kArtW) / 2;
    }
    // Row 1's card x: the Vouchers in their panel from x 116, then the boosters (44 px wide) centred in theirs.
    // The shop's two rows: the shelf's cards at kShelfY, the boosters at kPackY and the Vouchers 6 px lower.
    static constexpr int kShelfY = 80, kPackY = 154, kVoucherY = kPackY + 6, kPackW = 44, kPackH = 58;
    // The Voucher area keeps its size while you're in the shop, empty or not (UI_definitions.lua:637, fixed CardAreas).
    int m_vouchSlots = 1;  // the most Vouchers this shop has shown, at least 1: reset when a shop opens
    int voucherW() const { return 12 + 40 * m_vouchSlots; }
    int rowX(int i) const {
        if (i < m_run.voucherCount) return 122 + 40 * i;
        const int bx = 120 + voucherW(), np = packsLeft();
        return bx + (314 - bx - (np * 48 - 4)) / 2 + (i - m_run.voucherCount) * 48;
    }
    // create_shop_card_ui's price tag: just above the card's top edge.
    void priceTag(int cx, int top, int price) {
        const char* p = fmt("$%d", price);
        const int w = textW(p, 1) + 8 > 14 ? textW(p, 1) + 8 : 14;
        roundRect(cx - w / 2, top - 10, w, 10, rgb(tint::darken(gc::BLACK, .2))), roundRect(cx - w / 2 + 1, top - 9, w - 2, 7, rgb(tint::lighten(gc::BLACK, .1)));
        label(cx, top - 8, p, kMoney, 1);
    }
    int offerArt(const run::Offer& o) const { return o.set == run::Set::Card ? -1 : o.set == run::Set::Joker ? jokerArt(o.joker.id) : itemArt(o.set, o.id); }
    run::Offer yours(int row, int i) const;
    void drawShop();
    void drawPack();
    void drawTray(int sel);
    // What X held on the table does to the thing under the cursor (on: it's that one): it sinks a little, grows
    // and sways, and its edition's phase rocks with it. grow in %, dx dy in px, turn as Fx::kick.
    struct Hold { int grow, dx, dy, turn; };
    Hold hold(bool on) const {
        if (!on || !m_grab || (m_screen != Screen::Table && m_screen != Screen::Pack && m_screen != Screen::Shop) || m_scoreT || m_endT) return {0, 0, 0, 0};
        const int s = isin(int(m_real) * 40), c = icos(int(m_real) * 25);
        return {8 + 3 * s / 4096, 2 * c / 4096, 3 + s / 4096, 20 * s / 4096};
    }
    static Fx turned(Fx f, int rot, bool hover = false, int uid = 0) {
        f.rot = int16_t(rot), f.hover |= hover;
        if (uid) f.uid = uint16_t(uid);
        return f;
    }
    // the hand's slow sway (cardarea.lua) and the lean a card takes while it moves (engine/moveable.lua).
    int sway(int x) const { return (652 * isin(int(m_real) * 1087 / 100 + x * 186 / 10) / 100 + 2048) >> 12; }
    int lean(int c) const { const int r = m_mo[c].vx * 147 / 128; return r > 300 ? 300 : r < -300 ? -300 : r; }
    // Card:flip: 8 widths a second, so 1/8 s to nothing and 1/8 s back with the other side. The run's card c as it shows,
    // its width in 1/8. Only the picture lags: the rules' faceDown turns at once.
    run::Card shown(int c, int& eighths) {
        Motion& m = m_mo[c];
        run::Card k = m_run.cards[c];
        if (using_()) m.back = k.faceDown, m.flip = 0;  // a use's show has its own flips (useCard)
        else if (!m.flip && !m.wait && m.back != k.faceDown) m.flip = 16;
        if (m.flip && --m.flip == 8) m.back = k.faceDown;
        eighths = !m.flip ? 8 : m.flip > 8 ? m.flip - 8 : 8 - m.flip;
        k.faceDown = m.back;
        return k;
    }
    // Cards a use destroys leave their gap until they've burnt away.
    bool gapHeld() const { return m_use.goneN && useT() < m_use.gone_ + 42; }
    void onShopEvent(const Pad::Event& e);
    void onPackEvent(const Pad::Event& e);
    void openedPack(Screen from);
    void leavePack(bool skipped);
    void toBlindSelect();
    void toShop();
    void leaveShop();
    void playBlind();
    void sweepNext();
    void sweepStart() { m_after = m_screen, m_screen = Screen::Table, m_noteT = 0, m_sweepK = -1, sweepNext(); }
    const char* heldPay(int i) const;
    int heldSteps(int i) const;
    int againFrom(int i, int step) const;  // who says k_again_ex on held card i's step: a tray slot, kMaxJokers for the card's Red Seal, -1 none
    int picks(uint8_t* ids) const { int n = 0; for (int i = 0; i < m_handCount; i++) if (m_picked[i]) ids[n++] = m_hand[i]; return n; }
    // docs/options-menu.md: the Options overlay (create_UIBox_options) and the screens it leads to, drawn over whatever screen
    // is underneath, so a run comes back exactly as it was.
    enum class Overlay : uint8_t { None, Options, Settings, Stats, CardStats, Customize, Credits, Challenges, Achievements, DeckView };
    enum Opt : uint8_t { kOptSettings, kOptNewRun, kOptMainMenu, kOptStats, kOptCollection, kOptCustomize, kOptCredits, kOptAchievements, kOptBack };
    Overlay m_overlay = Overlay::None;
    bool m_audioTab = false, m_volumeMoved = false;  // Settings
    int8_t m_ofocus = 0, m_otab = 0;  // the focused button; the Card Stats tab
    bool m_fromRun = false;           // opened with Start in a run, not from the main menu
    struct { Screen screen; int16_t row, at; bool on; } m_collectionReturn{};  // the Collection opened from the pause
    const Opt* optionsItems(int& n) const {
        static constexpr Opt kRun[] = {kOptSettings, kOptNewRun, kOptMainMenu, kOptStats, kOptCollection, kOptAchievements, kOptCustomize, kOptBack};
        static constexpr Opt kMenu[] = {kOptSettings, kOptStats, kOptCustomize, kOptCredits, kOptBack};
        n = m_fromRun ? 8 : 5;
        return m_fromRun ? kRun : kMenu;
    }
    int8_t optIndex(Opt o) const { int n; const Opt* a = optionsItems(n); for (int i = 0; i < n; i++) if (a[i] == o) return int8_t(i); return 0; }
    void openOptions(bool fromRun, Opt focus = kOptSettings) { m_overlay = Overlay::Options, m_fromRun = fromRun, m_ofocus = optIndex(focus); }
    // docs/challenges-menu.md 4: the challenge list. m_ofocus is a row 0..9 or one of these; m_otab the description's tab.
    enum ChFocus : int8_t { kChPage = 10, kChTabs, kChPlay, kChBack };
    static constexpr int kChRows = 10;
    int8_t m_chPage = 0, m_chSel = -1;  // the page; the selected challenge, -1 none
    void openChallenges(int page) { m_overlay = Overlay::Challenges, m_chPage = int8_t(page), m_chSel = -1, m_ofocus = 0; }
    void onChallengesEvent(const Pad::Event& e);
    void drawChallenges();
    // The achievements list (docs/achievements.md): the original has none (Steam shows them). m_ofocus 0 the page cycle, 1 Back.
    static constexpr int kAchRows = 8, kAchPages = (prof::kAchievements + kAchRows - 1) / kAchRows;
    int8_t m_achPage = 0;
    void openAchievements(bool fromRun) { m_overlay = Overlay::Achievements, m_fromRun = fromRun, m_achPage = 0, m_ofocus = 0; }
    void onAchievementsEvent(const Pad::Event& e);
    void drawAchievements();
    void drawChallenge(const ChallengeDef& c);
    void onOverlayEvent(const Pad::Event& e);
    void drawOverlay();
    void frame(int x, int y, int w, int h, psyqo::Color room = kGrey);
    void button(int x, int y, int w, int h, const char* l, psyqo::Color c, bool focused, int scale = 1);  // scale 2: bold
    // engine/ui.lua's hover, which gamepad focus shows: the fill at 2/3, a 1 px light rim; the drop under it.
    // UIElement:draw_self's focus: a light rim that starts wide and narrows, and a faint white fill
    // that extra width, both fading over 0.3 s from when focus arrives; under it the snapped cursor's hover (UI.HOVER, 1/3 black).
    int16_t m_boxX = -1, m_boxY = -1;
    uint32_t m_boxAt = 0, m_boxSeen = 0;
    bool m_under = false;  // the screen under an overlay is being drawn: only the top layer has focus
    // The hand's cursor, at the table and in a pack, after runCard: box()'s white flash over it from when the cursor came (pose's
    // Card:hover, which also gives the little pop). It also stands 2 px up: the callers' lift.
    void handFlash(const run::Card& c, Fx f, int cx, int cy, int w, int h, int rot) {
        const int flash = m_under ? 0 : focusFlash(int(m_real - m_hoverAt));
        if (!flash) return;
        pose(f, c.suit * 13 + c.rank + f.uid * 64, w, h, rot);  // as runCard drew it
        const auto q = layerQuad(kCenterLayer, cx, cy, w, h, rot, {});
        psyqo::Prim::TPage add;
        add.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        viewer.gpu().sendPrimitive(add);
        psyqo::Prim::Quad white(grey(flash * 2 / 3));
        white.setSemiTrans();
        white.pointA = q.pointA, white.pointB = q.pointB, white.pointC = q.pointC, white.pointD = q.pointD;
        viewer.gpu().sendPrimitive(white);
    }
    // An idle hand card floats: the slow bob (cardarea.lua's period), 1.4 px, moving the whole card by whole pixels.
    int floatY(int x) const { return (1400 * isin(int(m_real) * 362 / 100 + x * 186 / 10) / 1000 + 2048) >> 12; }
    static int focusFlash(int t) { return t >= 0 && t < 18 ? (18 - t) * (18 - t) * 230 / 324 : 0; }  // the WHITE fill, t frames after focus came: 0.3 s, eased out
    void box(int x, int y, int w, int h, psyqo::Color c, bool focused, bool drop = true) {
        focused &= !m_under;
        if (drop) roundRect(x, y + 2, w, h, darken(c));
        int flash = 0;
        if (focused) {
            if (m_boxX != x || m_boxY != y || m_real - m_boxSeen > 1) m_boxX = int16_t(x), m_boxY = int16_t(y), m_boxAt = m_real;  // newly focused
            m_boxSeen = m_real;
            const int t = int(m_real - m_boxAt), e = 2 + (t < 18 ? (18 - t) * (18 - t) * 3 / 324 : 0);
            flash = focusFlash(t);
            roundRect(x - e, y - e, w + 2 * e, h + 2 * e, mixColour(kText, c, 51)), c = {{.r = uint8_t(c.r * 2 / 3), .g = uint8_t(c.g * 2 / 3), .b = uint8_t(c.b * 2 / 3)}};
        }
        roundRect(x, y, w, h, c);
        if (flash) {  // the WHITE fill, added
            psyqo::Prim::TPage add;
            add.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
            viewer.gpu().sendPrimitive(add);
            psyqo::Prim::Rectangle r(grey(flash));
            r.setSemiTrans();
            r.position = {{.x = int16_t(x + 1), .y = int16_t(y + 1)}};
            r.size = {{.x = int16_t(w - 2), .y = int16_t(h - 2)}};
            viewer.gpu().sendPrimitive(r);
        }
    }
    void veil(int x, int y, int w, int h, psyqo::Color c) {  // c at 50% over what's there
        psyqo::Prim::TPage half;
        half.attr.set(psyqo::Prim::TPageAttr::HalfBackAndHalfFront);
        viewer.gpu().sendPrimitive(half);
        psyqo::Prim::Rectangle r(c);
        r.setSemiTrans();
        r.position = {{.x = int16_t(x), .y = int16_t(y)}};
        r.size = {{.x = int16_t(w), .y = int16_t(h)}};
        viewer.gpu().sendPrimitive(r);
    }
    void triangle(int cx, int y) {  // get_chosen_triangle_from_rect: red, 7 x 3, bobbing up to 1 px
        const int bob = isin(int(m_real) * 49) < -700;
        for (int r = 0; r < 3; r++) rect(cx - 3 + r, y + r - bob, 7 - 2 * r, 1, kRed);
    }
    void tabs(const char* const* names, int n, int chosen, int y, int off = -1, int cx = 160, bool pips = true, bool focused = false);
    // DYN_UI (blind.lua:32, Blind:change_colour): 0 MAIN (rims, name bar), 1 DARK (blind panel), 2 BOSS_MAIN (cells),
    // 3 BOSS_DARK (sidebar, wells). The current blind's at the table; red MAIN in the shop; else BLACK and its shades.
    psyqo::Color dyn(int k) const {
        if (k == 0 && (m_screen == Screen::Shop || m_screen == Screen::Pack)) return rgb(tint::mix(gc::RED, gc::BLACK, .9));
        const bool live = m_screen == Screen::Table || m_screen == Screen::GameOver || m_screen == Screen::RunInfo, boss = m_run.blind == run::kBoss;
        if (k >= 2 && !(live && boss)) return rgb(k == 2 ? tint::darken(gc::BLACK, .05) : tint::lighten(gc::BLACK, .07));
        if (!live) return kUiBlack;
        const psyqo::Color c = boss ? rgb(m_run.def().colour) : mixColour(kUiBlack, m_run.blind == run::kBig ? kOrange : kBlue, 154);  // darkened toward black
        return k == 0 || k == 2 ? c : mixColour(kUiBlack, c, k == 1 ? 102 : 51);
    }
    void backButton(int x, int y, int w, bool focused);
    void drawOptions();
    void drawCustomize();
    int customSuit() const { constexpr uint8_t kTabs[4] = {run::kSpades, run::kHearts, run::kClubs, run::kDiamonds}; return kTabs[m_otab & 3]; }
    void drawCredits();
    uint8_t m_cpage = 0;  // Credits: the Collabs page (m_otab is the tab)
    int16_t m_cscroll = 0;  // Credits: the list's scroll, px
    static constexpr int kCreditBottom = 206;  // the list's bottom, over Back
    static int creditTop(const CreditPage& pg) { return pg.title ? 54 : 34; }  // the list's top; a page with a title has its cycle above
    void drawSettings();
    void tick();
    int ticks();
    uint32_t m_real = 0, m_speedAt = 0;  // frames drawn: what stays real time (shaders, pulses, chips, jiggle) while m_frames runs faster as a hand scores; m_speedAt: the game speed value's pop-in
    int m_acc = 0, m_speedAcc = 0;
    uint8_t m_accPhase = 0;
    void rim(int x, int y, int w, int h) { rect(x, y, w, 1, kText), rect(x, y + h - 1, w, 1, kText), rect(x, y, 1, h, kText), rect(x + w - 1, y, 1, h, kText); }
    void toggle(int y, const char* l, bool on, bool focused, int at = -1, int sc = 2);
    bool m_clutDirty = true;  // b_high_contrast_cards changed: the card CLUTs go up again before the next draw (and once at boot)
    void drawStats();
    void drawCardStats();
    void drawDeckView();
    bool m_dvRemaining = false;  // G.UIDEF.deck_info(_show_remaining): opened mid-round, so the Remaining tab is there
    // docs/controls.md 4: Play (Square), Sort hand Rank / Suit, Discard (Triangle) at y 206..234; grey when they can't be pressed.
    void drawTableButtons() {
        const bool picked = pickedCount() > 0;
        auto big = [&](int b, int x, int w, const char* l1, const char* l2, psyqo::Color c, bool can, Pad::Button pad) {
            box(x, 206, w, 26, can ? c : kBgInactive, m_button == b);
            const int tx = x + (w - kPipPx) / 2;  // the text left, the pip right of it
            label(tx, l2 ? 210 : 215, l1, kText, 1, true);
            if (l2) label(tx, 219, l2, kText, 1, true);
            pip(pad, x + w - kPipPx / 2 - 2, 220);
        };
        char play[16];  // b_play_hand over two lines, broken at its space
        int sp = 0;
        for (; b_play_hand[sp] && b_play_hand[sp] != ' ' && sp < 15; sp++) play[sp] = b_play_hand[sp];
        play[sp] = 0;
        big(0, 114, 54, play, b_play_hand[sp] ? b_play_hand + sp + 1 : nullptr, kBlue, picked && m_run.hands > 0, Pad::Button::Square);
        roundRect(172, 206, 58, 28, rgb(tint::lighten(gc::JOKER_GREY, .8)));  // a light outline round a dark box
        roundRect(173, 207, 56, 26, rgb(0x2c4a3d));
        label(201, 209, b_sort_hand, kText, 1);
        for (int k = 0; k < 2; k++) {
            const int x = 175 + k * 27;
            const int fat = m_sortSuit == (k == 1);  // the current sort: a pill 1 px fatter all round, no glow
            box(x - fat, 217 - fat, 25 + 2 * fat, 11 + 2 * fat, kOrange, m_button == 1 + k);
            label(x + 13, 220, k ? k_suit : k_rank, kText, 1);
        }
        big(3, 234, 48, b_discard, nullptr, kRed, picked && m_run.discards > 0, Pad::Button::Triangle);
    }
    // docs/controls.md 1.1: the focused card's action tabs. Where it is drawn is kept here as it is drawn (focusAt),
    // and the screen adds the tabs over everything at its end (drawFocusTabs).
    int16_t m_fx = -1, m_fy = 0, m_fw = 0, m_fh = 0, m_tipTag = -1;  // m_tipTag: the blind whose tag popup is up
    run::Offer m_trayInfo{};  // the table tray's focused card, for its balloon
    void focusAt(int x, int y, int w, int h) { m_fx = int16_t(x), m_fy = int16_t(y), m_fw = int16_t(w), m_fh = int16_t(h); }
    // card_focus_button (L:299): 18 px tall, centred on the card's side, scale 2 bold; the pip on its outer top corner.
    void focusTab(const char* t, psyqo::Color c, bool can, Pad::Button b, bool left, int dy) {
        const int sc = textW(t, 2, true) > 44 ? 1 : 2, w = textW(t, sc, true) + 12;
        if (!left && m_fx + m_fw - 2 + w > 318) left = true, dy += 20;  // no room on the right: the left side, under a b_sell tab
        const int x = left ? m_fx - w + 2 : m_fx + m_fw - 2, y = m_fy + m_fh / 2 - 9 + dy;
        box(x, y, w, 18, can ? c : kBgInactive, false);
        label(x + w / 2, y + (sc == 2 ? 4 : 6), t, kText, sc, true);
        pip(b, left ? x + 4 : x + w - 4, y);
    }
    // create_shop_card_ui's t2 (b_buy, b_open, b_redeem: "bm", 5 px over the card's bottom) and t3 (b_buy + b_and_use: "cr", 5 px
    // inside its right edge; b_and_use as one more line, so it ends before the next card); min 18 x 15, the pip on the
    // top-right corner.
    void shopButton(const char* t, bool andUse, psyqo::Color c, bool can, Pad::Button b) {
        const Fit f = fit(t, 21, 2);
        const int tw = textW(t, f.sc, f.bold), aw = andUse ? textW(b_and_use, 1) : 0, w = (tw > aw ? tw : aw) + 6 < 18 ? 18 : (tw > aw ? tw : aw) + 6;
        const int lh = 5 * f.sc, h = andUse ? lh + 18 : lh + 6 < 15 ? 15 : lh + 6;
        const int x = andUse ? m_fx + m_fw - 5 : m_fx + m_fw / 2 - w / 2, y = andUse ? m_fy + m_fh / 2 - h / 2 : m_fy + m_fh - 5;
        box(x, y, w, h, can ? c : kBgInactive, false);
        label(x + w / 2, y + (andUse ? 3 : (h - lh) / 2), t, kText, f.sc, f.bold);
        if (andUse) label(x + w / 2, y + lh + 8, b_and_use, kText, 1);
        pip(b, x + w - 4, y);
    }
    void drawFocusTabs() {
        if (m_fx < 0 || m_under) return;
        constexpr psyqo::Color kBuy = kOrange, kGo = kLuaGreen, kUse = kRed;
        uint8_t ids[kHand];
        const int picked = picks(ids);
        auto sell = [&](bool item, int i) {
            const bool eternal = !item && (m_run.jokers.list[i].eternal || (tutorialRun() && m_run.ante == 1));  // sellYours refuses both
            focusTab(fmt("%s $%d", b_sell, item ? m_run.sellValue(m_run.items[i]) : m_run.sellValue(m_run.jokers.list[i])), kGo, !eternal, Pad::Button::L1, true, 0);
        };
        auto consumable = [](run::Set s) { return s == run::Set::Tarot || s == run::Set::Planet || s == run::Set::Spectral; };
        const int tray = m_screen == Screen::Pack ? (m_row == 2 ? m_at : -1) : m_tray;  // a pack's row 2 is the tray
        if ((m_screen == Screen::Table || m_screen == Screen::Shop || m_screen == Screen::BlindSelect || m_screen == Screen::Pack) && tray >= 0) {
            const bool item = tray >= m_run.jokers.count;
            const int i = item ? tray - m_run.jokers.count : tray;
            sell(item, i);  // first: a USE pushed under it (focusTab) has its pip on its top edge, over this tab's bottom
            if (item) focusTab(b_use, kUse, m_run.canUse(m_run.items[i].set, m_run.items[i].id, m_handCount, ids, picked, true), Pad::Button::R1, false, 0);
        } else if (m_screen == Screen::Shop && m_row == 0 && m_at < m_run.shelfCount) {
            const bool use = consumable(m_run.shelf[m_at].set);
            shopButton(b_buy, false, kBuy, m_run.canBuy(m_at), Pad::Button::R1);
            if (use) shopButton(b_buy, true, kUse, m_run.canBuy(m_at, true), Pad::Button::L1);
        } else if (m_screen == Screen::Shop && m_row == 1) {
            const bool voucher = m_at < m_run.voucherCount;
            shopButton(voucher ? b_redeem : b_open, false, kGo, m_run.canPay(voucher ? m_run.price(run::VO_01_cost) : m_run.packCost(packAt(m_at - m_run.voucherCount))), Pad::Button::R1);
        } else if (m_screen == Screen::Pack && m_row == 0 && m_at < m_run.offerCount) {
            const bool use = consumable(m_run.offers[m_at].set);
            focusTab(use ? b_use : b_select, use ? kUse : kGo, m_run.canTake(m_at, m_handCount, ids, picked), Pad::Button::R1, false, 0);
        }
        m_fx = -1;
    }
    // docs/peek-deck.md: what deck_preview counts, once when L2 goes down.
    struct DeckCounts {
        uint8_t cell[4][15], rank[15], suit[4], effective[4], faceDown;
        int8_t stones;  // -1: no Stone card in the whole deck, so no label
    } m_deckCounts{};
    int16_t m_peekDrop = 0;  // the hand's drop while peeking, 1/16 px: eases to 30 px (1.9 units)
    DeckCounts deckCounts() const {
        DeckCounts d{};
        d.stones = -1;
        bool inPile[run::kMaxCards] = {};
        for (int i = 0; i < m_run.deckLeft; i++) inPile[m_run.pile[i]] = true;
        for (int id = 0; id < m_run.idsUsed; id++) {
            const run::Card& c = m_run.cards[id];
            if (c.gone) continue;
            if (c.isStone() && d.stones < 0) d.stones = 0;
            const bool down = c.faceDown;  // never seen, wherever it is now (the discard pile keeps it face down): it counts
            if (!inPile[id] && !down) continue;
            d.faceDown += down;
            if (c.isStone()) { d.stones++; continue; }
            d.cell[c.suit][c.rank]++, d.rank[c.rank]++, d.suit[c.suit]++;
            for (int k = 0; k < 4; k++) d.effective[k] += c.isSuit(run::Suit(k), run::SuitCheck::Normal, m_run.owned);
        }
        return d;
    }
    static constexpr uint8_t kGlyph[4][7] = {  // by Suit: hearts, clubs, diamonds, spades; drawn for the port
        {0x36, 0x7f, 0x7f, 0x7f, 0x3e, 0x1c, 0x08}, {0x1c, 0x1c, 0x6b, 0x7f, 0x6b, 0x08, 0x1c},
        {0x08, 0x1c, 0x3e, 0x7f, 0x3e, 0x1c, 0x08}, {0x08, 0x1c, 0x3e, 0x7f, 0x7f, 0x2a, 0x1c}};
    void glyph(int x, int y, int s, psyqo::Color c) {
        for (int gy = 0; gy < 7; gy++)
            for (int gx = 0; gx < 7; gx++) if (kGlyph[s][gy] & (0x40 >> gx)) rect(x + gx, y + gy, 1, 1, c);
    }
    void drawDeckMatrix() {
        const DeckCounts& d = m_deckCounts;
        constexpr run::Suit kRows[4] = {run::kSpades, run::kHearts, run::kClubs, run::kDiamonds};
        const psyqo::Color kRowC[4] = {suitRow(kRows[0], false), suitRow(kRows[1], false), suitRow(kRows[2], false), suitRow(kRows[3], false)};
        const psyqo::Color kZero[4] = {suitRow(kRows[0], true), suitRow(kRows[1], true), suitRow(kRows[2], true), suitRow(kRows[3], true)};
        constexpr psyqo::Color kBox = kPanel, kEff = rgb(tint::mix(gc::BLUE, 0xffffff, .7));
        bool differs = false;
        for (int k = 0; k < 4; k++) differs |= d.effective[k] != d.suit[k];
        const psyqo::Color num = d.faceDown ? rgb(tint::mix(gc::FILTER, 0xffffff, .7)) : kText;
        char down[8];
        snprintf(down, sizeof(down), "%d", d.faceDown);
        const char* legend[2] = {differs ? ph_deck_preview_effective : nullptr,
                                 d.faceDown ? fmt(d.faceDown == 1 ? v_deck_preview_wheel_singular : v_deck_preview_wheel_plural, down) : nullptr};
        auto copy = [](char* to, const char* from, int n) { int i = 0; for (; i < n - 1 && from[i]; i++) to[i] = from[i]; to[i] = 0; };  // no libc here
        static char faceLine[72];  // fmt's buffer is reused by the numbers below
        if (legend[1]) copy(faceLine, legend[1], sizeof(faceLine)), legend[1] = faceLine;
        int lines = 0;
        for (const char* l : legend) if (l) lines += wrapped(214, 0, 180, l, kText, false);
        const int h = 73 + 7 * lines + (lines ? 2 : 0), top = 142 - h;  // 4 px under the last row, 2 more between rows and legend
        roundRect(112, top, 204, h, kJokerGrey);
        roundRect(114, top + 2, 200, h - 4, kUiBlack);
        for (int col = 0; col < 13; col++) {  // A K Q ... 2
            const int r = 14 - col, x = 166 + 11 * col;
            roundRect(x, top + 4, 10, 9, r >= 11 && r <= 13 ? rgb(tint::lighten(gc::JOKER_GREY, .8)) : kJokerGrey);
            static constexpr const char* kRank[15] = {"", "", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A"};
            text(x + 5 - textW(kRank[r], 1) / 2, top + 5, kRank[r], kUiBlack, 1, false);  // dark on light: no shadow
            roundRect(x, top + 14, 10, 9, kBox);
            label(x + 5, top + 15, fmt("%d", d.rank[r]), num, 1);
        }
        if (d.stones >= 0) {
            label(140, top + 5, fmt("%s:", ph_deck_preview_stones), kText, 1);
            label(140, top + 15, fmt("%d", d.stones), d.stones ? kText : rgb(0x4f595b), 1);  // white even with cards face down
        }
        for (int row = 0; row < 4; row++) {
            const int s = kRows[row], y = top + 24 + 11 * row;
            roundRect(117, y, 9, 10, kJokerGrey);
            glyph(118, y + 1, s, kRowC[row]);
            roundRect(127, y, 35, 10, kBox);
            const char* a = fmt("%d", d.suit[s]);
            char total[4];
            copy(total, a, 4);
            const char* b = d.effective[s] != d.suit[s] ? fmt("(%d)", d.effective[s]) : "";
            const int wa = textW(total, 1), wb = *b ? textW(b, 1) : 0, x0 = 127 + (35 - wa - wb) / 2;
            text(x0, y + 1, total, num, 1);
            if (*b) text(x0 + wa, y + 1, b, kEff, 1);
            roundRect(166, y, 143, 10, kRowC[row]);
            for (int col = 0; col < 13; col++) {
                const int n = d.cell[s][14 - col];
                const char* t = fmt("%d", n);
                if (n) label(166 + 11 * col + 5, y + 1, t, num, 1);
                else text(166 + 11 * col + 5 - textW(t, 1) / 2, y + 1, t, kZero[row], 1, false);  // a faint 0: a shadow would outweigh it
            }
        }
        int y = top + 70;
        for (int k = 0; k < 2; k++) {
            if (!legend[k]) continue;
            rect(118, y + 1, 6, 6, k ? rgb(tint::mix(gc::FILTER, 0xffffff, .7)) : kEff);
            y += 7 * wrapped(214, y, 180, legend[k], kText);
        }
    }
    bool m_peek = false;  // L2 held at the table: the cards left in the deck show above the hand
    int8_t m_button = -1;  // the table's buttons row: -1 the hand has focus, else Play, Rank, Suit, Discard
    // X on the table or a pack: the grab starts; on hand card at (or none: -1) it also picks, undone if the grab moves.
    void grab(int at) {
        m_grab = true, m_grabMoved = false, m_grabPicked = false;
        if (at >= 0 && at < m_handCount) {
            const bool was = m_picked[at];
            togglePick(at);
            m_grabPicked = m_picked[at] != was;
        }
    }
    // Hold X + left/right on hand card at (tray: on the top tray's at, Jokers then consumables): it changes places with its
    // neighbour in its own row, and at follows it. Pinned Jokers stay.
    void moveHeld(int& at, int dir, bool tray = false) {
        auto swap = [](auto& a, auto& b) { auto t = a; a = b; b = t; };
        if (tray) {
            const int jokers = m_run.jokers.count;
            const bool item = at >= jokers;
            const int i = item ? at - jokers : at, to = i + dir;
            if (to < 0 || to >= (item ? m_run.itemCount : jokers) || (!item && (m_run.jokers.list[i].pinned || m_run.jokers.list[to].pinned))) return;
            if (item) swap(m_run.items[i], m_run.items[to]);
            else swap(m_run.jokers.list[i], m_run.jokers.list[to]), m_run.jokersChanged();
            at += dir, m_grabMoved = true;
            return;
        }
        const int i = at, to = i + dir;
        if (to < 0 || to >= m_handCount) return;
        if (!m_grabMoved && m_grabPicked) togglePick(i);  // it was a move, not a pick
        swap(m_hand[i], m_hand[to]), swap(m_picked[i], m_picked[to]), swap(m_juice[i], m_juice[to]);
        swap(m_lift[i], m_lift[to]), swap(m_liftVel[i], m_liftVel[to]);
        at = to, m_grabMoved = true;
    }
    void togglePick(int i) {
        if (i >= m_handCount || m_run.cards[m_hand[i]].forced) return;  // the boss that forces a card holds it
        if (!m_picked[i] && pickedCount() >= m_run.maxSelect) return;   // unpicking is always allowed
        m_picked[i] = !m_picked[i], m_juice[i] = 24;
        if (m_picked[i]) sound.play(snd::kCardSlide1); else sound.play(snd::kCardSlide2, 4096, q(0.3));
        run::Detected d;
        bool hidden;
        const int type = preview(d, hidden) && !hidden ? int(d.type) : -1;
        if (type != m_heardType && type >= 0) sound.play(snd::kButton, 4096, q(0.4));  // the hand's name
        m_heardType = type;
    }
    void handChanged(const uint8_t* before, int count);
    void trayEvent(const Pad::Event& e, int dir);
    // The sidebar's b_run_info_* (0) and Start / Menu (1), focusable in the shop and the blind select: Up/Down between them,
    // Right back to where Left came from (m_row/m_at, m_cursor stay as they were), X does what Select and Start do.
    int8_t m_side = -1;
    Screen m_infoFrom = Screen::Table;  // where Run Info goes back to
    void openRunInfo() { m_infoFrom = m_screen, m_screen = Screen::RunInfo, m_otab = 0; }
    bool sideEvent(const Pad::Event& e) {
        if (m_side < 0) return false;
        if (e.button == Pad::Button::Square || e.button == Pad::Button::Triangle) { m_side = -1; return false; }  // reroll / leave from anywhere
        if (e.button == Pad::Button::Up) m_side = 0;
        if (e.button == Pad::Button::Down) m_side = 1;
        if (e.button == Pad::Button::Right) m_side = -1;
        if (e.button == Pad::Button::Cross) { if (m_side) openOptions(true); else openRunInfo(); }
        return true;
    }
    void sellYours(int row, int i, int x, int y);
    bool useYours(int i, int x, int y);
    int trayX(int row, int i) const;
    void onTableEvent(const Pad::Event& e);
    int shopRow(int row) const { return row == 0 ? m_run.shelfCount : row == 1 ? m_run.voucherCount + packsLeft() : 2; }
    int packsLeft() const { return (m_run.packs[0] < run::kPacks) + (m_run.packs[1] < run::kPacks); }
    int packAt(int i) const { return i == 0 && m_run.packs[0] < run::kPacks ? 0 : 1; }
    int m_row = 0, m_at = 0;             // the cursor on those screens
    // Saving: at the blind select and in the shop, as the game does; never in the middle of a hand or a pack.
    static constexpr const char* kSaveName = "BASLUS-00000BJRUN", *kProfileName = "BASLUS-00000BJPROF";
    // The profile (profile.h): read after the run save at boot, written whole when it changed and the card is free.
    prof::Book m_book;
    static constexpr int kProfBufSize = 15 * 128;  // m_dir's
    uint8_t* profBuf() { return &m_dir[0][0]; }  // m_dir is only busy in readDir, which never overlaps the profile's reads and writes
    static_assert(sizeof(prof::Profile) + 128 <= kProfBufSize);
    uint32_t m_profRead = 0, m_profRetryAt = 0;  // a frame to read the profile again at, 0: no need
    bool m_profLoaded = false;  // the card's profile is read, or it has none: only then is it written
    void readProfile();
    // For the log (docs/performance.md): what a frame spent, in hblanks, and what the card was doing.
    struct { uint16_t start, game, draw; uint8_t ticks; uint32_t vram; const char* card; } m_perf = {};
    struct Slow { uint32_t at; const char* card; uint16_t vsyncs, game, draw, rest, vram; uint8_t screen, ticks, cd; };
    static constexpr int kSlowKept = 16;
    Slow m_slow[kSlowKept];
    int m_slowCount = 0, m_slowMissed = 0;
    uint16_t m_lastDraw = 0;  // debug: m_perf.draw, kept past the frame
    bool m_debugged = false;  // tools/dbg.py has sent a command: its test-only buttons work (R3 at the table)
    uint32_t m_beatAt = 0;
    const char* m_cardWhat = "read";
    bool cardAtWork() const { return m_writes || m_diffBusy || !viewer.m_files.isIdle(); }
    void writeProfile() {
        // Only where the game waits on the player: stats change on every play, discard and buy, and each write is the whole file.
        // The win and loss screens too: win_game and the loss save_progress at once, so switching off there keeps them (gap-audit D2).
        if (m_screen != Screen::Menu && m_screen != Screen::BlindSelect && m_screen != Screen::Collection && m_screen != Screen::CashOut &&
            m_screen != Screen::Won && m_screen != Screen::GameOver) return;
        if (!m_profLoaded || !m_book.dirty || m_unsaved || m_diffBusy || !viewer.m_files.isIdle() || !settled() || m_scoreT) return;
        m_book.dirty = false;
        const int n = m_book.bytes(profBuf());
        auto& icon = cardIcon(0, 0x03e0);
        for (int i = 0; i < 128; i++) icon.pixels[0][i] = 0x22;
        m_writes++, m_cardWhat = "profile write";
        viewer.m_files.writeFile(psyqo::MemoryCard::Port::Port0, kProfileName, "PSX port profile", icon, profBuf(), n, [this](psyqo::MemoryCard::Error e) {
            m_writes--;
            LOG("profile saved: %s", psyqo::MemoryCard::errorMessage(e));
            if (e != psyqo::MemoryCard::Error::OK) m_book.dirty = true;
        });
    }
    static uint32_t buildId() { return kLayout; }  // a save loads in any build that lays a run out the same (tools/layout.py)
    void saveRun(Screen screen, int opening = -1);
    void writeSave();
    void loseSave();
    void resumeRun();
    // the last save: in kTexels too, after m_writing and the card's sector buffers (see m_writing; the BSS is out of room)
    uint8_t* const m_saved = const_cast<uint8_t*>(kTexels) + save::kMax + 16 * 128;
    // The copy on its way to the card, in the card pages' texels: they are only read by the upload in createScene, before
    // loadSave, and RAM is full. shortcut: a second upload of kTexels would show the save's bytes; give it its own RAM then.
    uint8_t* const m_writing = const_cast<uint8_t*>(kTexels);
    static_assert(sizeof(kTexels) >= save::kMax);
    int m_savedSize = 0;                 // 0: no run to continue
    uint32_t m_readSize = 0;             // the boot read lands in m_writing too: nothing is written before it ends
    bool m_unsaved = false;              // the card is behind m_saved
    // Saving only what changed: m_writing is the file as it is on the card; m_chain its blocks, 0 when not known.
    // shortcut: a card swapped mid-run, or a power cut mid-write, loses the run (its sum fails); fine for a dev build.
    static constexpr int kHeaderFrames = 2;  // the file's title frame and one icon frame come before our bytes
    static int blocks(int size) { return (kHeaderFrames * 128 + size + 8191) / 8192; }
    uint8_t m_chain[15] = {}, m_chainLen = 0;
    // The card's sector buffers live in kTexels after m_writing, for the same reason (the profile pushed the stack into the heap).
    uint8_t* const m_sector = const_cast<uint8_t*>(kTexels) + save::kMax;
    uint8_t (*const m_dir)[128] = reinterpret_cast<uint8_t (*)[128]>(const_cast<uint8_t*>(kTexels) + save::kMax + 128);
    static_assert(sizeof(kTexels) >= 2 * save::kMax + 16 * 128 && save::kMax % 4 == 0);
    int m_cardSize = 0, m_diffAt = 0, m_diffSize = 0, m_diffCount = 0;
    bool m_diffBusy = false;
    void diffStep();
    void readDir(int frame);
    const char* m_cardError = nullptr;
  public:
    void loadSave();
  private:
    Screen m_packFrom = Screen::Shop;
    void beatLabel(int cx, int y, const run::Beat& b, int scale);
    int beatAge() const { return beatClock() % kCardBeat; }
    // card_eval_status_text: white text with a shadow over a turning square of its colour; the letters pop in, it holds
    // 0.65 s, then goes. (cx, y): the middle of its top.
    void statusText(int cx, int y, const char* s, psyqo::Color c, int age, int len, int scale = 1) {
        if (age < 0 || age >= len) return;
        const int out = len - age < 6 ? (len - age) * 100 / 6 : 100, r = (7 * scale + 2) * out / 100 / 2;
        const int a = 1024 * 3 / 4 + age * 24, cs = icos(a), sn = isin(a), mx = cx, my = y + 7 * scale / 2;  // turns slowly
        psyqo::Prim::Quad q(c);
        auto v = [&](int dx, int dy) { return psyqo::Vertex{{.x = int16_t(mx + (dx * cs - dy * sn) / 4096), .y = int16_t(my + (dx * sn + dy * cs) / 4096)}}; };
        q.pointA = v(-r, -r), q.pointB = v(r, -r), q.pointC = v(-r, r), q.pointD = v(r, r);
        viewer.gpu().sendPrimitive(q);
        char shown[32];
        int n = 0;
        for (; s[n] && n < 31 && n <= age; n++) shown[n] = s[n];  // pop_in: a letter a frame
        shown[n] = 0;
        if (out > 50) text(cx - textW(s, scale) / 2, y, shown, kText, scale, true);
    }
    // attention_text with a cover: a box over the whole of (x, y, w, h) in its colour, the text in it; holds 0.8 s, then
    // fades into the box under it (well) over 0.33 s.
    void coverText(int x, int y, int w, int h, const char* s, psyqo::Color c, psyqo::Color well, int age) {
        constexpr int kHold = 48, kFade = 20;
        if (age < 0 || age >= kHold + kFade) return;
        const int f = age < kHold ? 0 : (age - kHold) * 256 / kFade;
        auto mix = [&](psyqo::Color a) { return psyqo::Color{{.r = uint8_t(a.r + (well.r - a.r) * f / 256), .g = uint8_t(a.g + (well.g - a.g) * f / 256), .b = uint8_t(a.b + (well.b - a.b) * f / 256)}}; };
        juiceRect(x, y, w, h, mix(c), age, 10);
        label(x + w / 2, y + (h - 14) / 2, s, mix(kText));
    }
    // A status text (attention_text): a box in its colour pops in, holds, then shrinks away over the last 6 of len frames.
    void popText(int cx, int y, const char* s, psyqo::Color c, int age, int len, int scale = 1) {
        int pct = (age < 6 ? age * 100 / 6 : 100) + juice(age, 25);
        if (len - age < 6) pct = pct * (len - age) / 6;
        if (pct <= 0) return;
        const int fw = textW(s, scale) + 8, fh = 7 * scale + 4, w = fw * pct / 100, h = fh * pct / 100;
        roundRect(cx - w / 2, y - 2 + (fh - h) / 2, w, h, c);
        if (pct > 60) label(cx, y, s, kText, scale);
    }
    // A box that juices for 24 frames from age 0 (amount in percent of its size).
    void juiceRect(int x, int y, int w, int h, psyqo::Color c, int age, int amount = 8) {
        const int d = juice(age, amount), dw = w * d / 100, dh = h * d / 100;
        roundRect(x - dw / 2, y - dh / 2, w + dw, h + dh, c);
    }
    // B8: a number as shown, counting from its last value to a new one over n frames (ease_value); m_frames - at is its age.
    struct Shown { double to = 0, from = 0; uint32_t at = 0; };
    double shown(Shown& s, double v, int n = 18) {
        auto now = [&] { const int t = int(m_frames - s.at); return t >= n ? s.to : s.from + (s.to - s.from) * t / n; };
        if (v != s.to) s.from = now(), s.to = v, s.at = m_frames;
        return now();
    }
    int age(const Shown& s) const { return int(m_frames - s.at); }
    Shown m_scoreShown, m_moneyShown, m_statShown[4], m_chipsShown, m_multShown;
    // B7: the room's jiggle (G.ROOM.jiggle), in 1/16 px; it shakes the whole picture and dies off.
    int m_jiggle = 0;
    // G.ROOM.T.x moves 0.01 x jiggle units and turns 0.002 x jiggle rad: about 1/3 px a unit of jiggle at 16 px a unit
    void jiggle(int amount) { m_jiggle += amount * 6; }
    void finishScoring();
    const char* noteText(int i) const {
        const run::Note& n = m_run.notes[i];
        return fmt("%s: %s", n.who, noteWords(n, true));
    }
    static const char* noteWords(const run::Note& n, bool plus = false) {  // what it says: its words, its value in them, or money
        static char buf[24];
        if (n.what && !n.num) return n.what;
        char v[16];
        if (n.num && find(n.what, "%s")) snprintf(buf, sizeof(buf), n.what, run::formatNumber(v, n.money / 100.0));  // a value x 100
        else if (n.num) snprintf(buf, sizeof(buf), n.what, n.money);
        else snprintf(buf, sizeof(buf), n.money < 0 ? "-$%d" : plus ? "+$%d" : "$%d", n.money < 0 ? -n.money : n.money);
        return buf;
    }
    int pickedCount() const { int n = 0; for (int i = 0; i < m_handCount; i++) n += m_picked[i]; return n; }
    void draw(bool afterPlay = false);
    void playHand(bool discard = false);
    void onPromptEvent(const Pad::Event& e);
    void endRound();
    // The tutorial (tutorial.h): its state, and the part on screen with the step it is at.
    tut::State m_tut = {.complete = !TUTORIAL};  // TUTORIAL: the Makefile's development switch
    tut::Part m_tutPart = tut::kNone;
    int m_tutStep = 0, m_tutEnd = 0, m_tutItems = 0;
    bool tutorialRun() const { return !m_tut.complete && !__builtin_memcmp(m_seeds.seed, RK_0888, 9); }
    void tutFrame();
    bool tutBlocks(const Pad::Event& e);
    void tutNext();
    void tutCursor();
    void saveTut();
    void drawTutorial();
    struct Box { int x, y, w, h; };
    int tutLit(Box* b) const;
    void dim(const Box* b, int n);
    void drawRunInfo();
    void music();
    // docs/sound.md 5. play_sound's pitch and volume, in 1/4096ths.
    static constexpr int q(double v) { return int(v * 4096 + 0.5); }
    int between(int a, int b) { return a + int(soundRand() % uint32_t(b - a + 1)); }
    uint32_t soundRand() { m_soundSeed ^= m_soundSeed << 13, m_soundSeed ^= m_soundSeed >> 17, m_soundSeed ^= m_soundSeed << 5; return m_soundSeed; }  // never m_seeds
    static snd::Sfx oneOf(snd::Sfx first, int n) { return snd::Sfx(first + n); }
    void crumple(int a, int b, int vol) { sound.play(oneOf(snd::kCrumple1, int(m_real % 5)), between(a, b), vol); }  // the same one all frame, so a group sounds once
    void nope(int wait = 0) { sound.play(snd::kTarot2, 4096, q(0.4), wait), sound.play(snd::kTarot2, q(0.76), q(0.4), wait + 4); }
    void editionSound(run::Edition e) {
        if (e != run::Edition::None) { const snd::Play& p = snd::kEditionSounds[int(e) - 1]; sound.play(p.s, p.per, p.vol); }
    }
    // Whether the game's clock passed `at` since the last frame drawn: a frame can be up to 8 ticks, or none.
    bool passed(uint32_t at) const { return int32_t(at - m_heardTo) >= 0 && int32_t(m_frames - at) > 0; }
    uint32_t pressState() const;
    // Controller:button_hold_update: a held D-pad button presses again after 0.3 s, then every 0.1 s, until it's let go.
    // shortcut: sliders repeat too, where the original slides them smoothly instead (no_holdcap)
    int8_t m_held = -1;
    uint8_t m_heldFor = 0, m_repress = 18;
    void press(const Pad::Event& e) {
        using B = Pad::Button;
        if (e.pad == Pad::Pad::Pad1a && (e.button == B::Left || e.button == B::Right || e.button == B::Up || e.button == B::Down)) {
            if (e.type == Pad::Event::ButtonPressed) m_held = int8_t(e.button), m_heldFor = 0, m_repress = 18;
            else if (int(e.button) == m_held) m_held = -1;
        }
        pressed(e);
    }
    void pressed(const Pad::Event& e) {
        const uint32_t was = pressState();
        onEvent(e);
        if (pressState() != was) sound.play(snd::kButton, 4096, q(0.3));  // it did something. ui.lua:990's jiggle + 0.5 is 0.2 px here: none
    }
    void hear();
    void hearHand();
    void voices(int n) {  // Jimbo talks: never the same one twice running
        for (int i = 0, v = int(soundRand() % 11); i < n; i++, v = (v + 1 + int(soundRand() % 10)) % 11) sound.play(oneOf(snd::kVoice1, v), between(4096, q(1.2)), q(0.5), i * 8);
    }
    void hearUse();
    void hearLoops();
    uint32_t m_soundSeed = 0x2545f491, m_heardTo = 0, m_heardPlace = 0;
    int m_heardMoney = 0, m_heardStep = 0, m_heardScore = 0, m_heardMenu = 0, m_heardNote = 0, m_heardType = -1, m_dealt = 0, m_heardOrgan = 0;
    uint32_t m_dealtAt = 0;
    int m_loopVol[4] = {};
    Screen m_heardScreen = Screen::Menu;
    int m_heardTut = 0;
    bool m_heardToast = false;
};

MainScene mainScene;

void Viewer::prepare() {
    psyqo::GPU::Configuration config;
    config.set(psyqo::GPU::Resolution::W320)
        .set(psyqo::GPU::VideoMode::AUTO)
        .set(psyqo::GPU::ColorMode::C15BITS)
        .set(psyqo::GPU::Interlace::PROGRESSIVE);
    gpu().initialize(config);
    m_card.prepare();
    sound.prepare();
}

void Viewer::createScene() {
    // tools/dbg.py's JSON: a slice of kTexels of its own, past the save's buffers (m_writing, m_sector, m_dir, m_saved),
    // as the save's are: kTexels is only read by the uploads below.
    constexpr int kJsonAt = 2 * save::kMax + 16 * 128;
    static_assert(kJsonAt >= 2 * save::kMax + 16 * 128 && kJsonAt % 4 == 0 && sizeof(kTexels) >= kJsonAt + debug::kJsonMax);
    static_assert(MainScene::kEdBufAt >= kJsonAt + debug::kJsonMax && MainScene::kEdBufAt % 4 == 0 && MainScene::kPartsAt % 4 == 0 && MainScene::kKeysAt >= MainScene::kPartsAt + MainScene::kPartsSize &&
                  sizeof(kTexels) >= MainScene::kKeysAt + MainScene::kKeysSize + 7);
    debug::g_json = reinterpret_cast<char*>(const_cast<uint8_t*>(kTexels)) + kJsonAt;
    debug::g_mailbox.jsonAt = uint32_t(uintptr_t(debug::g_json));
    // The effects into sound RAM first: their bytes then unpack the pages, one at a time.
    // skins.bin comes in from the disc meanwhile, past the pages' room.
    sound.start(g_bank, gpu().getFrameCount(), g_bank + MainScene::kSkinRam);
    static_assert(snd::kBankSize >= kPageW * kPageH);
    // 8bpp page p sits at VRAM x = 320 + 128*(p%5), y = 256*(p/5); x >= 960 is the font's.
    for (int p = 0; p < kPages; p++) {
        lz4_decompress_block(kTexels + kTexelsAt[p], kTexels + kTexelsAt[p + 1], g_bank);
        gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(g_bank),
                           psyqo::Rect{.pos = {{.x = int16_t(320 + 128 * (p % 5)), .y = int16_t(256 * (p / 5))}}, .size = {{.w = kPageW / 2, .h = kPageH}}});
        gpu().uploadToVRAM(kCluts[p], psyqo::Rect{.pos = {{.x = 0, .y = int16_t(kClutY + p)}}, .size = {{.w = 256, .h = 1}}});
    }
    mainScene.seedKeys();
    MainScene::uploadMasks();
    __builtin_memset(g_bank + MainScene::kFarAt, 0, MainScene::kOutroAt - MainScene::kFarAt + sizeof(run::Jokers));
    new (g_bank + MainScene::kRunAt) run::Run();  // MainScene::m_run: nothing touches it before this
    __builtin_memset(g_bank + MainScene::kMotesAt, 0, MainScene::kMotesSize);  // m_motes: no motes
    __builtin_memset(MainScene::partsAt(), 0, MainScene::kPartsSize);  // no particles; its pages are up
    // After the pages: page 4's upload spans the rows the font sits in.
    gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(kFont),
                       psyqo::Rect{.pos = {{.x = kFontX, .y = kFontY}}, .size = {{.w = kFontW / 4, .h = kFontH}}});
    // A bit of the atlas each: tinyfont's, then the three the big font is in. 0 transparent, else white.
    static uint16_t fontClut[64];
    for (int i = 0; i < 64; i++) fontClut[i] = i >> i / 16 & 1 ? 0xffff : 0;
    gpu().uploadToVRAM(fontClut + 16, psyqo::Rect{.pos = {{.x = kBigClutX, .y = kBigClutY}}, .size = {{.w = 48, .h = 1}}});
    gpu().uploadToVRAM(fontClut, psyqo::Rect{.pos = {{.x = 0, .y = kFontClutY}}, .size = {{.w = 16, .h = 1}}});
    static uint16_t swirlClut[16];
    for (int i = 0; i < 16; i++) swirlClut[i] = swirlLift(kSwirlClut[i]);
    gpu().uploadToVRAM(swirlClut, psyqo::Rect{.pos = {{.x = 0, .y = kSwirlClutY}}, .size = {{.w = 16, .h = 1}}});
    gpu().uploadToVRAM(kSmallClut, psyqo::Rect{.pos = {{.x = kSmallClutX, .y = kSmallClutY}}, .size = {{.w = 256, .h = 1}}});
    gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(kPipTexels), psyqo::Rect{.pos = {{.x = kPipX, .y = kPipY}}, .size = {{.w = kPips * kPipPx / 4, .h = kPipPx}}});
    gpu().uploadToVRAM(kPipCluts[0], psyqo::Rect{.pos = {{.x = kPipClutX, .y = kPipClutY}}, .size = {{.w = 16 * kPips, .h = 1}}});
    gpu().uploadToVRAM(kFlameCluts[0], psyqo::Rect{.pos = {{.x = 0, .y = kFlameClutY}}, .size = {{.w = 16, .h = 2}}});
    // The edition overlays (MainScene::edDraw): foil's 16 frames in page 15's free rows 448..511, the shine's 8 in rows
    // 216..247, the lattice at (1008, 0); their CLUTs on row 255: foil, lattice, then the shine's three.
    auto up = [&](const uint8_t* t, int x, int y) {
        gpu().uploadToVRAM(reinterpret_cast<const uint16_t*>(t), psyqo::Rect{.pos = {{.x = int16_t(x), .y = int16_t(y)}}, .size = {{.w = kEdW / 4, .h = kEdW}}});
    };
    for (int f = 0; f < kFoilFrames; f++) up(kFoil[f], 960 + f % 8 * 8, 448 + f / 8 * 32);
    for (int f = 0; f < kShineFrames; f++) up(kShine[f], 960 + f * 8, 216);
    up(kLattice, 1008, 0);
    gpu().uploadToVRAM(kFoilClut, psyqo::Rect{.pos = {{.x = 0, .y = 255}}, .size = {{.w = 16, .h = 1}}});
    gpu().uploadToVRAM(kLatticeClut, psyqo::Rect{.pos = {{.x = 16, .y = 255}}, .size = {{.w = 16, .h = 1}}});
    gpu().uploadToVRAM(kShineCluts[0], psyqo::Rect{.pos = {{.x = 32, .y = 255}}, .size = {{.w = 48, .h = 1}}});
    // A save holds the bus that the card and the pad share until it is over, and the pad isn't read meanwhile. So lend it to
    // the pad once a frame, between two sectors: these run in this order, around the pad's own.
    static bool lent = false;
    psyqo::Kernel::Internal::addOnFrame([]() {
        if (!(lent = psyqo::SIO0Bus::owned())) return;
        using namespace psyqo::Hardware;
        // The card's interrupt is on only while a sector is on its way, a few ms. The limit is for a card pulled out meanwhile.
        for (int i = 0; i < 100000 && CPU::IMask.isSet(CPU::IRQ::Controller); i++) asm("");
        CPU::IMask.clear(CPU::IRQ::Controller);
        psyqo::SIO0Bus::release();
    });
    m_input.initialize();
    psyqo::Kernel::Internal::addOnFrame([]() { if (lent) psyqo::SIO0Bus::acquire(); });
    mainScene.loadSave();
    pushScene(&mainScene);
}

void MainScene::start(StartReason why) {
    // Show in the TTY log whether the seeded shuffle matches the Lua bit for bit on this machine. On m_seeds, as no run
    // has started yet (a Seeds on the stack overran it into the heap).
    if (why == StartReason::Create) m_rngTest = luarng::selfTest(m_seeds);
    for (int16_t& t : m_artTile) t = -1;
    LOG("luarng self-test: %s (%d)", m_rngTest ? "FAIL" : "ok", m_rngTest);
    COUNTERS[2].mode = 0;  // free-running at the CPU clock, for m_entropy (PSYQo uses counter 1)
    viewer.m_input.setOnEvent([this](Pad::Event e) { press(e); });
}

void MainScene::deal() {
    m_run.shuffle(RK_2078, m_seeds);
    LOG("deal: ante %d %s, round %d, seed %s", m_run.ante, m_run.def().name, m_run.round, m_seeds.seed);
    m_drawWait = 20;  // let the table appear before the deal starts
    jiggle(3);  // Blind:set_blind
    m_handCount = m_playedCount = m_scoreT = m_goneCount = 0, m_tray = -1, m_button = -1;
    draw();
    if (!m_handCount && m_run.challenge != run::kNoChallenge) m_endT = kRoundEnd;  // the money-limits-hand-size challenge with $50: the game over on drawing no cards
}

void MainScene::draw(bool afterPlay) {
    // Top the hand back up from the pile, then sort it.
    for (int n = m_run.drawCount(m_handCount); n > 0 && m_handCount < kHand; n--) {
        int c = m_run.pile[--m_run.deckLeft];
        // New cards start on the pile and leave it one after another (draw_card's stagger).
        m_mo[c] = {int16_t(287 * 16), int16_t(189 * 16), 0, 0, uint8_t(m_drawWait), true, true};
        m_drawWait += 5;
        LOG("draw %s", cardName(c));
        m_hand[m_handCount] = c;
        m_picked[m_handCount++] = false;
        run::Card& card = m_run.cards[c];
        card.faceDown = m_run.drawnFaceDown(card, afterPlay, m_seeds);
        card.forced = false;
    }
    const bool heart = m_run.facing(BL_07) && m_run.heartReady && m_run.jokers.count;
    m_run.drawn(m_hand, m_handCount, m_seeds);
    if (heart) wiggle();  // the boss that picks a random Joker to debuff moved
    uint8_t made[kHand];  // the Joker that adds a sealed card: once a round, a card with a seal joins the first hand drawn
    const int certs = m_run.firstDrawn(made, m_seeds);
    for (int i = 0; i < certs && m_handCount < kHand; i++)
        m_mo[made[i]] = {int16_t(287 * 16), int16_t(189 * 16), 0, 0, uint8_t(m_drawWait), true, true}, m_picked[m_handCount] = false, m_hand[m_handCount++] = made[i];
    for (int k = 0; k < m_run.jokers.count && certs; k++)  // CL:2463: each such Joker shakes as its card comes
        if (const run::Jokers::Resolved r = m_run.jokers.resolve(k); r.index >= 0 && m_run.jokers.list[r.index].id == run::J_112) m_kickJ[k] = m_real;
    for (int i = 0; i < m_handCount; i++) if (m_run.cards[m_hand[i]].forced) m_picked[i] = true;
    sortHand();
    if (m_cursor >= m_handCount) m_cursor = m_handCount > 0 ? m_handCount - 1 : 0;
}

void MainScene::sortHand() {
    // CardArea:sort; the per-slot pick state moves with its card.
    auto swap = [](auto& a, auto& b) { auto t = a; a = b; b = t; };
    for (int i = 1; i < m_handCount; i++)
        for (int j = i; j > 0 && sortKey(face(m_hand[j - 1]), m_sortSuit) < sortKey(face(m_hand[j]), m_sortSuit); j--) {
            swap(m_hand[j], m_hand[j - 1]), swap(m_picked[j], m_picked[j - 1]), swap(m_juice[j], m_juice[j - 1]);
            swap(m_lift[j], m_lift[j - 1]), swap(m_liftVel[j], m_liftVel[j - 1]);
        }
}

void MainScene::playHand(bool discard) {
    // Needs 1..maxSelect picked cards and a hand (or discard) left.
    int n = pickedCount();
    if (n < 1 || n > m_run.maxSelect || (discard ? m_run.discards : m_run.hands) <= 0) return;
    if (!discard) m_playedCount = 0;
    sound.play(snd::kChips2), moveSound(discard), m_heardType = -1;
    int kept = 0, out = 0;
    uint8_t thrown[kHand];
    for (int i = 0; i < m_handCount; i++) {
        if (!m_picked[i]) { m_hand[kept++] = m_hand[i]; continue; }
        LOG("%s %s", discard ? "discard" : "play", cardName(m_hand[i]));
        if (discard) {
            m_mo[m_hand[i]].y = int16_t(m_mo[m_hand[i]].y - m_lift[i]);
            toDiscard(m_hand[i], out * 6), thrown[out++] = m_hand[i];
            continue;
        }
        // Keep the lift in its position, and send the cards out 6 frames apart.
        m_mo[m_hand[i]].y = int16_t(m_mo[m_hand[i]].y - m_lift[i]);
        m_mo[m_hand[i]].wait = uint8_t(m_playedCount * 6);
        m_played[m_playedCount++] = m_hand[i];
    }
    for (int i = 0; i < kHand; i++) m_picked[i] = false, m_lift[i] = m_liftVel[i] = m_juice[i] = 0;
    m_handCount = kept;
    int xs[run::kMaxJokers];  // where each Joker was: one eaten here (the Joker that shrinks with discards) says it there, then pinches away (F4)
    // shortcut: it leaves the tray at once and its art comes back only for the pinch; keep it drawn if that shows
    const run::Jokers had = m_run.jokers;
    for (int k = 0; k < had.count; k++) xs[k] = trayX(0, k);
    auto discarded = [&] {  // after a discard, or BL_14's
        for (int i = 0; i < m_run.noteCount; i++)
            if (const int k = m_run.notes[i].joker; k >= 0 && k < had.count && eaten(m_run.notes[i].what) && m_run.jokers.count < had.count)
                m_sold = {int16_t(jokerArt(had.list[k].id)), int16_t(xs[k]), 5, 0, m_run.notes[i].who};
        for (int i = 0; i < m_goneCount; i++)  // a card the Joker that destroys a lone first discard destroyed doesn't reach the pile
            if (m_run.cards[m_gone[i]].gone) m_gone[i--] = m_gone[--m_goneCount];
    };
    if (discard) {
        m_book.discarded(m_run, thrown, out);
        const auto before = m_run.handTypes;
        m_run.useDiscard(m_seeds, thrown, out), m_noteT = 1;
        for (int i = 0; i < m_run.noteCount; i++)  // J_144: after its own note, the hand box levels, the Joker shaking with it
            if (m_run.notes[i].who == run::jokerName(run::J_144) && m_run.notes[i].what == k_upgrade_ex) showLevelUp(before.state, kNoteTime, m_run.notes[i].joker);
        discarded();
    }
    else {
        m_scoreBefore = m_run.score, m_moneyBefore = m_run.money;
        if (m_run.facing(BL_14)) {  // press_play: card1 for each of the (up to) 2 cards it takes
            m_bossJuiceAt = m_frames, nope();
            for (int k = 0; k < 2 && k < m_handCount; k++) sound.play(snd::kCard1, 4096, 4096, k);  // a frame apart: play() merges the same sound asked twice at once
        }
        uint8_t before[kHand];
        const int was = m_handCount;
        for (int i = 0; i < was; i++) before[i] = m_hand[i];
        m_handCount = m_run.hook(m_hand, m_handCount, m_seeds), m_noteT = 1;
        // BL_14 (blind.lua:466-487): the cards it took rise as picked, then go to the pile one after the other, once the
        // played ones have left; the scoring waits 0.7 s for them (tick()).
        m_hookHold = 0;
        for (int i = 0, k = 0; i < was; i++) {
            bool stays = false;
            for (int j = 0; j < m_handCount; j++) stays |= m_hand[j] == before[i];
            if (stays) continue;
            m_mo[before[i]].y = int16_t(m_mo[before[i]].y - 12 * 16);  // the picked height
            toDiscard(before[i], m_playedCount * 6 + 6 + 6 * k++), m_hookHold = 42;
        }
        discarded();
        for (int k = 0; k < m_playedCount; k++) m_playedLook[k] = m_run.cards[m_played[k]].enhancement;
        m_run.playCards(m_played, m_playedCount, m_seeds, m_hand, m_handCount);
        m_book.played(m_run, m_played, m_playedCount, m_playedLook);
        for (int i = 0; i < m_run.last.addedCount && m_handCount < kHand; i++) {  // the copies made by the Joker that copies a lone first card leave from the card
            const int c = m_run.last.added[i];
            m_mo[c] = m_mo[m_played[0]];
            m_hand[m_handCount++] = c;
            LOG("copied %s", cardName(c));
        }
        const run::HandResult& r = m_run.last;
        LOG("hand %s: %s chips", r.hand.name(), num(r.chips));
        LOG("  x %s mult", num(r.mult));
        LOG("  = %s", num(r.total));
        LOG("score %s, %d hands left", num(m_run.score), m_run.hands);
        m_scoreT = 1;  // the hand refills, or the round ends, once the scoring has been shown
        return;
    }
    m_drawWait = 0;
    draw();
    if (!m_handCount) m_endT = kRoundEnd;  // no cards left to play
}

// docs/text-colours.md 4.2: texts.py's control bytes read as they come: a colour (1..21), \027 back to c, \030 n a pill in
// colour n, \031 the caller's v. Lines break at \n, and inside one only where it is wider than w; the state carries over.
int MainScene::wrapped(int cx, int y, int w, const char* s, psyqo::Color c, bool draw, bool shadow, psyqo::Color v) {
    // docs/text-colours.md 2: loc_colour in texts.py's LOC_COLOURS order; 0 is the caller's c, 8 (dark_edition) moves.
    const bool hasV = v.r | v.g | v.b;
    int colour = 0, box = 0;  // box: the open pill's colour index, 0 none
    auto rgbOf = [&](int i) -> psyqo::Color {
        if (i == 0) return c;
        if (i == 99) return hasV ? v : c;
        if (i == 2) return shadow ? kInactive : rgb(0xb8b8b8);  // inactive: our lighter grey except on a dark panel
        if (i == 8) {  // the dark edition colour: red and blue swing against each other, green the lower of them
            const int sn = isin(int(m_real) * 706 / 100);  // 1.3 rad/s at 60 fps; isin takes 1/1024 pi (1 rad = 326)
            const int r = 153 + 51 * sn / 4096, b = 153 + 51 - 51 * sn / 4096;
            return psyqo::Color{{.r = uint8_t(r), .g = uint8_t(r < b ? r : b), .b = uint8_t(b)}};
        }
        if (i >= 14 && i <= 17) return rgb(suitHex(i == 14 ? run::kSpades : i == 15 ? run::kClubs : i == 16 ? run::kHearts : run::kDiamonds));  // loc_colour reads G.C.SUITS
        return rgb(gc::LOC[i < 22 ? i : 0]);
    };
    auto visW = [&](const char* p, int n) {  // width without the control bytes
        int px = 0;
        for (int i = 0; i < n; i++) {
            const uint8_t ch = uint8_t(p[i]);
            if (ch == 030) i++;
            else if (ch >= 32) px += kFontAdvance[(ch > 126 ? '?' : ch) - 32];
        }
        return px ? px - 1 : 0;
    };
    int lines = 0;
    while (*s) {
        int len = 0, fits = 0;
        for (; s[len] && s[len] != '\n'; len++) {
            if (uint8_t(s[len]) == 030 && s[len + 1]) { len++; continue; }
            if (visW(s, len + 1) > w) break;
            if (s[len + 1] == ' ' || !s[len + 1] || s[len + 1] == '\n') fits = len + 1;
        }
        if (!s[len] || s[len] == '\n') fits = len;
        if (!fits) fits = len ? len : 1;  // one long word
        if (draw) {
            int x = cx - visW(s, fits) / 2;
            for (int i = 0; i < fits;) {
                const uint8_t ch = uint8_t(s[i]);
                if (ch < 32) {
                    if (ch == 027) colour = box = 0;
                    else if (ch == 030) box = uint8_t(s[++i]);
                    else if (ch == 031) colour = 99;
                    else if (ch == 026) colour = 10;  // texts.py's TAROT: 10 itself is the newline
                    else if (ch <= 21) colour = ch;
                    i++;
                    continue;
                }
                char run[96];
                int n = 0;
                while (i < fits && uint8_t(s[i]) >= 32 && n < 95) run[n++] = s[i++];
                run[n] = 0;
                const int rw = visW(run, n);
                if (box) roundRect(x - 1, y - 1, rw + 3, 8, rgbOf(box));
                text(x, y, run, rgbOf(colour ? colour : box ? 4 : 0), 1, shadow && !box ? CRT : false);
                x += rw + 1;
            }
        } else {
            for (int i = 0; i < fits; i++) {  // the state still carries to the next line
                const uint8_t ch = uint8_t(s[i]);
                if (ch == 027) colour = box = 0;
                else if (ch == 030) box = uint8_t(s[++i]);
                else if (ch == 031) colour = 99;
                else if (ch == 026) colour = 10;
                else if (ch >= 1 && ch <= 21) colour = ch;
            }
        }
        lines++, y += 7;
        for (s += fits; *s == ' ' || *s == '\n';) s++;
    }
    return lines;
}

const char* MainScene::bossText() const {
    static char buf[64];
    if (m_run.boss == BL_20) snprintf(buf, sizeof(buf), kBlindHandText, kHandNames[m_run.oxHand]);
    else if (m_run.boss == BL_18 && m_run.mouthHand != run::kHandTypes)
        snprintf(buf, sizeof(buf), "%s (%s)", m_run.def(run::kBoss).effect, kHandNames[m_run.mouthHand]);
    else return m_run.def(run::kBoss).effect;
    return buf;
}

void MainScene::beatLabel(int cx, int y, const run::Beat& b, int scale) {
    // shortcut: the original holds each text 0.65 s past its beat, over the next ones; ours lasts its beat
    const int a = beatAge();
    switch (b.kind) {
        case run::Beat::Chips: statusText(cx, y, fmt(v_a_chips, num(b.amount)), kBlue, a, kCardBeat, scale); break;
        case run::Beat::Mult: statusText(cx, y, fmt(v_a_mult, num(b.amount)), kRed, a, kCardBeat); break;
        case run::Beat::XMult: statusText(cx, y, fmt(v_a_xmult, num(b.amount)), kRed, a, kCardBeat); break;
        case run::Beat::Debuffed: statusText(cx, y, k_debuffed, kRed, a, kCardBeat); break;
        case run::Beat::Money: statusText(cx, y, fmt("$%s", num(b.amount)), kGold, a, kCardBeat); break;
        case run::Beat::LevelUp: statusText(cx, y, k_level_up_ex, kBlue, a, kCardBeat); break;
        case run::Beat::Say: {
            const bool vampire = b.joker && b.index < m_run.jokers.count && m_run.jokers.resolve(b.index).index >= 0 && m_run.jokers.list[m_run.jokers.resolve(b.index).index].id == run::J_068;
            statusText(cx, y, b.amount ? fmt(b.say, num(b.amount)) : b.say, vampire ? kRed : kGold, a, kCardBeat);  // CL:3486: the enhancement-eating Joker's is in the mult colour
            break;
        }
        case run::Beat::Balanced: statusText(cx, y, k_balanced, rgb(0xb58ad6), a, kCardBeat); break;
    }
}

void MainScene::playBlind() {
    m_flyAt = m_frames, m_flyX = int16_t(112 + m_run.blind * 69 + 21), m_flyY = 68 + 39;  // drawBlindSelect's current top + the chip's
    const int jokers = m_run.jokers.count;
    m_run.play(m_seeds), m_noteT = 1;
    if (m_run.jokers.count < jokers) sound.play(snd::kSlice1, between(q(0.96), q(1.04)));  // the Joker that destroys its right-hand neighbour
    if (m_run.bossDisabled) sound.play(snd::kTimpani, 4096, 4096, 24), sound.play(snd::kGeneric1, 4096, 4096, 24);  // the boss-disabling Joker: the first draw clears its note
    if (m_run.facing(BL_05)) sound.play(snd::kCardSlide1, q(0.85)), sound.play(snd::kCardSlide1, q(1.15), 4096, 9), sound.play(snd::kCardSlide1, 4096, 4096, 18);
    m_cursor = m_endT = 0, m_sweepK = -1, m_bossSayDue = m_run.blind == run::kBoss && !m_run.bossDisabled, m_bossSayAt = 0;
    deal();
    m_screen = Screen::Table;
}

void MainScene::finishScoring() {
    for (int i = 0, k = 0; i < m_playedCount; i++)  // the ones the hand destroyed are gone already
        if (!(m_run.last.destroyed >> i & 1)) toDiscard(m_played[i], 6 * k++);  // draw_card: 0.1 s apart
    m_playedCount = 0;
    m_scoreT = m_drawWait = 0;
    if (m_run.beaten() || m_run.hands == 0) m_endT = kRoundEnd;
    else if (draw(true); !m_handCount) m_endT = kRoundEnd;
}

void MainScene::endRound() {
    if (m_run.beaten()) m_book.roundWon(m_run);
    if (!m_run.beaten() && !m_run.saved()) m_screen = Screen::GameOver, m_book.lost(m_run);  // the Joker that saves a lost round saves it (it leaves)
    else {
        dissolve(chipTile(m_run.id(m_run.blind)), 7, 23, grey(0x80), 18, 18), m_outro = m_run.jokers;
        const int pings = m_run.reward() + 2 < 7 ? m_run.reward() + 2 : 7, ante = m_run.ante;  // Blind:defeat
        for (int i = 1; i <= pings; i++) {
            const int wait = (15 - pings) * i * 78 / 100;
            sound.play(snd::kCancel, q(0.8) - q(0.05) * i, q(1.7), wait);
            if (i == (pings + 1 < 6 ? pings + 1 : 6)) sound.play(snd::kWhoosh2, q(0.7), q(0.42), wait);
        }
        m_screen = m_run.defeat(m_seeds, m_hand, m_handCount) ? Screen::Won : Screen::CashOut;
        m_goldOwed = 0;
        for (int i = 0; i < m_run.noteCount; i++) if (m_run.notes[i].who == kEnhancementNames[int(run::Enhancement::Gold)]) m_goldOwed = int16_t(m_run.notes[i].money);
        // defeat() marks the eaten ones in the run's own Jokers, after this copy
        for (int i = 0; i < m_run.noteCount; i++) if (const run::Note& n = m_run.notes[i]; n.joker >= 0 && n.joker < m_outro.count && eaten(n.what)) m_outro.list[n.joker].leaving = true;
        if (m_run.ante != ante) sound.play(snd::kHighlight2, q(0.685), q(0.2)), sound.play(snd::kGeneric1);
        if (outroNote(0) >= 0) { m_after = m_screen, m_screen = Screen::Table, m_outroT = 1, m_noteT = 0; return; }
        sweepStart();
        return;
    }
    finishRound();
}
// What hand card i pays at a step of the end of the round, "" for nothing: a Gold Card $3, a Blue Seal its Planet.
const char* MainScene::heldPay(int i) const {
    const run::Card& c = m_run.cards[m_hand[i]];
    bool gold = false;
    for (int k = 0; k < m_run.noteCount; k++) gold |= m_run.notes[k].who == kEnhancementNames[int(run::Enhancement::Gold)];
    if (!heldSteps(i)) return "";
    return gold && c.enhancement == run::Enhancement::Gold ? kGoldHeldPay : k_plus_planet;
}
// How many times held card i pays: once, its Red Seal's (Gold only) and each held-card retrigger Joker's; a Blue Seal as many Planets as it got.
int MainScene::heldSteps(int i) const {
    const run::Card& c = m_run.cards[m_hand[i]];
    if (c.debuffed) return 0;
    int mimes = 0, planets = 0;
    bool gold = false;
    for (int k = 0; k < m_run.noteCount; k++) gold |= m_run.notes[k].who == kEnhancementNames[int(run::Enhancement::Gold)];
    for (int k = 0; k < m_run.jokers.count; k++) if (const run::Jokers::Resolved r = m_run.jokers.resolve(k); r.index >= 0) mimes += m_run.jokers.list[r.index].id == run::J_019;
    for (int k = 0; k < m_run.noteCount; k++) planets += m_run.notes[k].who == kSealNames[int(run::Seal::Blue)];
    if (c.enhancement == run::Enhancement::Gold && gold) return 1 + (c.seal == run::Seal::Red) + mimes;
    if (c.seal != run::Seal::Blue) return 0;
    for (int k = 0; k < i && planets > 0; k++)  // run.h endRound: card by card, up to 1 + mimes each
        if (const run::Card& o = m_run.cards[m_hand[k]]; !o.debuffed && o.seal == run::Seal::Blue) planets -= planets < 1 + mimes ? planets : 1 + mimes;
    return planets < 1 + mimes ? planets : 1 + mimes;
}
int MainScene::againFrom(int i, int step) const {
    if (step % 2 == 0) return -1;
    int rep = step / 2 + 1;  // the repeat it announces: 1 the first
    if (m_run.cards[m_hand[i]].enhancement == run::Enhancement::Gold && m_run.cards[m_hand[i]].seal == run::Seal::Red && --rep == 0) return run::kMaxJokers;
    for (int k = 0; k < m_run.jokers.count; k++)
        if (const run::Jokers::Resolved r = m_run.jokers.resolve(k); r.index >= 0 && m_run.jokers.list[r.index].id == run::J_019 && --rep == 0) return k;
    return -1;
}
void MainScene::sweepNext() {
    if (m_sweepK == kHand) { m_sweepK = -1, m_goldOwed = 0, m_goneCount = 0, m_screen = m_after, finishRound(); return; }
    if (m_sweepK >= 0 && ++m_sweepRep < 2 * heldSteps(m_sweepK) - 1) {
        if (const int k = againFrom(m_sweepK, m_sweepRep); k >= 0 && k < run::kMaxJokers) m_kickJ[k] = m_real;
        else if (m_sweepRep % 2 == 0 && *heldPay(m_sweepK) == '$' && m_goldOwed >= run::EN_07_h_dollars) m_goldOwed -= run::EN_07_h_dollars;
        m_endT = kNoteTime;
        return;
    }
    m_sweepRep = 0;
    while (++m_sweepK < m_handCount) if (heldSteps(m_sweepK)) { if (*heldPay(m_sweepK) == '$' && m_goldOwed >= run::EN_07_h_dollars) m_goldOwed -= run::EN_07_h_dollars; m_endT = kNoteTime; return; }
    for (int i = 0; i < m_handCount; i++) m_mo[m_hand[i]].y = int16_t(m_mo[m_hand[i]].y - m_lift[i]), toDiscard(m_hand[i], 1 + 6 * i);
    m_endT = 30 + 6 * m_handCount, m_handCount = 0, m_sweepK = kHand;
    for (int i = 0; i < kHand; i++) m_picked[i] = false, m_lift[i] = m_liftVel[i] = m_juice[i] = 0;
}
void MainScene::finishRound() {
    m_cashAt = m_frames;
    if (m_screen == Screen::CashOut) jiggle(3);
    if (m_screen == Screen::GameOver || m_screen == Screen::Won) m_cursor = 0;  // their first button
    if (m_screen == Screen::GameOver) sound.play(snd::kNegative, q(0.5), q(0.7)), sound.play(snd::kWhoosh2, q(0.9), q(0.7));
    if (m_screen == Screen::Won) sound.play(snd::kWin);
    if (m_screen != Screen::CashOut) voices(5);
    if (m_screen == Screen::GameOver) loseSave(), m_tutPart = tut::kNone, jiggle(3);
    if (m_screen == Screen::Won) m_book.won(m_run), m_book.wonChallenge(m_run);
    if (m_screen != Screen::GameOver) saveRun(Screen::CashOut);  // the blind is won: a reset now comes back to its cash out (a win: to the cash out after it)
    m_quip = int8_t(m_frames % 70);  // the original's math.random isn't seeded by the run
    LOG("%s: ante now %d", m_screen == Screen::GameOver ? "run lost" : "blind beaten", m_run.ante);
}

void MainScene::toShop() {
    m_run.cashOut(m_seeds), m_run.openShop(m_seeds), m_run.score = 0, m_appearAt = m_shopAt = m_frames, m_vouchSlots = 1;
    m_handCount = m_playedCount = m_row = m_at = m_noteT = 0, m_tray = -1, m_screen = Screen::Shop, jiggle(3);
    saveRun(Screen::Shop);
}

// The one-button screens between rounds. Start (menu) is handled before this.
void MainScene::onPromptEvent(const Pad::Event& e) {
    if ((m_screen == Screen::Won || m_screen == Screen::GameOver) && (e.button == Pad::Button::Up || e.button == Pad::Button::Down)) {
        m_cursor = e.button == Pad::Button::Down;  // the two buttons, stacked
        return;
    }
    if (e.button != Pad::Button::Cross) return;
    if ((m_screen == Screen::Won || m_screen == Screen::GameOver) && m_cursor == 1) { wipe(&MainScene::toMenu); return; }  // go_to_menu
    if (m_screen == Screen::Won) m_screen = Screen::CashOut;  // on into endless mode
    else if (m_screen == Screen::CashOut) {
        CashRow rows[10];
        if (int(m_frames - m_cashAt) < 20 + cashRows(rows) * kCashRow) return;  // the button comes last
        m_book.cashedOut(m_run, m_run.interest());
        sound.play(snd::kCoin7), sound.play(snd::kChips2);
        leave(&MainScene::toShop);
    }
    else if (m_screen == Screen::GameOver) openSetup();
}

void MainScene::onEvent(const Pad::Event& e) {
    m_entropy = (m_entropy ^ (uint64_t(m_frames) << 16 | uint16_t(COUNTERS[2].value))) * 0x9e3779b97f4a7c15ull;
    if (using_()) { m_grab = false; return; }  // G.CONTROLLER.locks.use: nothing until the use has played
    if (e.type == Pad::Event::ButtonReleased && e.button == Pad::Button::L2) m_peek = false;
    if (e.type == Pad::Event::ButtonReleased && e.pad == Pad::Pad::Pad1a && e.button == Pad::Button::Cross && m_grab) {
        if (m_grabMoved && m_tray >= 0 && (m_screen == Screen::Shop || m_screen == Screen::BlindSelect) && !m_leaveAt) saveRun(m_screen);  // the save keeps the new order
        m_grab = false;
        return;
    }
    if (e.type != Pad::Event::ButtonPressed || e.pad != Pad::Pad::Pad1a || m_wipeAt || m_leaveAt) return;
    // The grab is X held + left/right: any other press (a row change, sell, use, buy, leaving, an overlay) lets go
    if (e.button != Pad::Button::Left && e.button != Pad::Button::Right && e.button != Pad::Button::Cross && e.button != Pad::Button::L2) m_grab = false;
    LOG("press %s", kPadNames[e.button]);
    if (m_overlay != Overlay::None) { onOverlayEvent(e); return; }  // the game is paused under it
    if (m_screen == Screen::Menu) {
        if (m_splash) {  // Start or Esc on the splash (controller.lua:717, :789): the menu at once, music1 at full
            if (e.button == Pad::Button::Start) skipSplash();
            return;
        }
        if (m_menuT < m_intro->uiAt) return;  // the buttons aren't up yet
        if (prof::Book& b = m_book; b.p.pendingCount) {  // the unlock panels first, one a press
            if (e.button == Pad::Button::Cross) {
                for (int i = 1; i < b.p.pendingCount; i++) b.p.pending[i - 1] = b.p.pending[i];
                b.p.pendingCount--, b.dirty = true, m_unlockAt = 0;
            }
            return;
        }
        if (e.button == Pad::Button::Left) m_cursor = (m_cursor + 3) % 4;  // 3: the trophy, right of the panel
        if (e.button == Pad::Button::Right) m_cursor = (m_cursor + 1) % 4;
        if (e.button == Pad::Button::Cross || e.button == Pad::Button::Start) {
            if (m_cursor == 0 && !m_tut.complete) { m_deck = m_stake = 0, m_seeded = false, wipe(&MainScene::startRun); return; }  // the tutorial's run: no setup
            if (m_cursor == 0) openSetup();  // G.FUNCS.setup_run
            if (m_cursor == 2) m_screen = Screen::Collection, m_row = m_at = 0, m_tab = -1;
            if (m_cursor == 1) openOptions(false);
            if (m_cursor == 3) openAchievements(false);
        }
        return;
    }
    if (m_screen == Screen::Setup) { onSetupEvent(e); return; }
    if (m_screen == Screen::Seed) { onSeedEvent(e); return; }
    const bool inRun = m_screen != Screen::Deck && m_screen != Screen::Collection && m_screen != Screen::Won && m_screen != Screen::GameOver;
    if (e.button == Pad::Button::Start && inRun) { openOptions(true); return; }  // G.FUNCS.options
    if (e.button == Pad::Button::Start && m_collectionReturn.on) return;  // the run's Collection: Circle goes back to the pause
    if (e.button == (m_screen == Screen::Deck ? Pad::Button::Circle : Pad::Button::Start)) { m_screen == Screen::Deck ? toMenu() : wipe(&MainScene::toMenu); return; }
    if (tutBlocks(e)) return;
    if (m_screen == Screen::RunInfo) {  // L1 / R1 switch the tabs; Select, Circle or X (on Back, the only button) close it
        if (e.button == Pad::Button::L1 || e.button == Pad::Button::R1) m_otab = int8_t((m_otab + (e.button == Pad::Button::R1 ? 1 : 2)) % 3);
        if (e.button == Pad::Button::Select || e.button == Pad::Button::Circle || e.button == Pad::Button::Cross) m_screen = m_infoFrom;
        return;
    }
    if (m_screen == Screen::Collection) { onCollectionEvent(e); return; }
    if (e.button == Pad::Button::R2 && (m_screen == Screen::Table || m_screen == Screen::CashOut || m_screen == Screen::Shop || m_screen == Screen::Pack || m_screen == Screen::BlindSelect)) {
        // G.FUNCS.deck_info, the deck's R2 pip (cardarea.lua:392): Remaining only in SELECTING_HAND, HAND_PLAYED, DRAW_TO_HAND
        m_dvRemaining = m_screen == Screen::Table && !m_endT && !m_outroT, m_otab = 0, m_peek = false, m_overlay = Overlay::DeckView;
        return;
    }
    const bool busy = m_screen == Screen::Table && (m_endT || m_scoreT || m_outroT);
    if (e.button == Pad::Button::L2 && m_screen == Screen::Table) { m_peek = true, m_deckCounts = deckCounts(); return; }  // held: peek deck, counted once
    if (e.button == Pad::Button::Select && (m_screen == Screen::Shop || m_screen == Screen::BlindSelect)) { openRunInfo(); return; }
    if (m_screen == Screen::Shop) { onShopEvent(e); return; }
    if (m_screen == Screen::Pack) { onPackEvent(e); return; }
    if (m_screen == Screen::BlindSelect) {
        if (const int boss = m_run.boss; e.button == Pad::Button::Triangle) if (m_run.rerollBoss(m_seeds); m_run.boss != boss) sound.play(snd::kOther1);
        if (sideEvent(e)) return;
        // Up from Select reaches your Jokers and consumables (the shop's tray code: L1 sell, R1 use, hold X); Down comes back
        if (m_tray >= 0) { if (e.button == Pad::Button::Down) m_tray = -1; else trayEvent(e, e.button == Pad::Button::Left ? -1 : e.button == Pad::Button::Right ? 1 : 0); return; }
        if (e.button == Pad::Button::Up && m_cursor == 0) { if (m_run.jokers.count + m_run.itemCount) m_tray = 0; return; }
        if (e.button == Pad::Button::Left) { m_side = int8_t(m_cursor); return; }  // Select is by b_run_info_*, Skip by the Start one
        // m_cursor: 0 = Select, 1 = Skip, which the Boss doesn't have.
        if (e.button == Pad::Button::Up) m_cursor = 0;
        if (e.button == Pad::Button::Down && m_run.blind != run::kBoss && (m_tut.complete || m_tut.has(tut::kShop))) m_cursor = 1;
        if (e.button == Pad::Button::Cross && m_cursor == 1) {
            const auto before = m_run.handTypes;
            m_run.skip(m_seeds), sound.play(snd::kGeneric1);
            showLevelUp(before.state, 30);  // TG_23: once the Tag is taken (drawTags)
            LOG("skipped a blind, %d tags", m_run.tagCount);
            toBlindSelect();
        } else if (e.button == Pad::Button::Cross) {
            leave(&MainScene::playBlind);
        }
        return;
    }
    if (m_screen == Screen::Table && (m_endT || m_scoreT || m_outroT)) return;  // the round is decided, or a hand is scoring
    if (m_screen == Screen::Table) { onTableEvent(e); return; }
    onPromptEvent(e);
}

void MainScene::onTableEvent(const Pad::Event& e) {
    using B = Pad::Button;
    const int jokers = m_run.jokers.count, total = jokers + m_run.itemCount;
    const int dir = e.button == B::Left ? -1 : e.button == B::Right ? 1 : 0;
    if (dir && m_grab) { m_tray < 0 ? moveHeld(m_cursor, dir) : moveHeld(m_tray, dir, true); return; }  // hold X: move it within its own row
    // docs/controls.md: Square plays, Triangle discards, Circle unpicks, Select is b_run_info_*, from anywhere at the table.
    if (e.button == B::Square) { if (!m_bossSayDue && (!m_bossSayAt || int(m_frames - m_bossSayAt) >= 60)) playHand(); return; }  // block_play
    if (e.button == B::Triangle) { playHand(true); return; }
    if (e.button == B::Circle) { for (int i = 0; i < m_handCount; i++) if (m_picked[i]) togglePick(i); return; }
    if (e.button == B::Select) { openRunInfo(); return; }
    // Testing only: wins the blind, once tools/dbg.py has sent a command (debugTick), which no player can do.
    if (e.button == B::R3 && m_debugged) { m_run.score = m_run.target(), m_endT = 1; return; }
    if (m_button >= 0) {  // the buttons row under the hand: Play, Rank, Suit, Discard
        if (e.button == B::Up) m_button = -1;
        if (dir) m_button = int8_t(m_button + dir < 0 ? 0 : m_button + dir > 3 ? 3 : m_button + dir);
        if (e.button == B::Cross) {
            if (m_button == 0 || m_button == 3) playHand(m_button == 3);
            else m_sortSuit = m_button == 2, sortHand(), sound.play(snd::kPaper1);
        }
        return;
    }
    if (e.button == B::Up && total) m_tray = m_tray < 0 ? 0 : m_tray;
    if (e.button == B::Down) { if (m_tray < 0) m_button = 0; m_tray = -1; return; }
    if (e.button == B::Cross) grab(m_tray < 0 ? m_cursor : -1);
    if (m_tray < 0) {
        if (dir && m_handCount) m_cursor = (m_cursor + dir + m_handCount) % m_handCount;  // wraps at the ends
        return;
    }
    trayEvent(e, dir);
}
// The top tray's cursor, at the table and in the shop: Left/Right move it, the focus tabs R1 use and L1 sell.
void MainScene::trayEvent(const Pad::Event& e, int dir) {
    using B = Pad::Button;
    if (e.button == B::Cross) { grab(-1); return; }  // hold X + left/right moves it
    if (dir && m_grab) { moveHeld(m_tray, dir, true); return; }
    const int had = m_run.jokers.count + m_run.itemCount;
    const int jokers = m_run.jokers.count, total = jokers + m_run.itemCount;
    m_tray += dir;
    if (m_tray < 0) m_tray = 0;
    if (m_tray >= total) m_tray = total - 1;
    const bool item = m_tray >= jokers;
    const int i = item ? m_tray - jokers : m_tray;
    if (e.button == B::R1 && item) useYours(i, trayX(1, i), 5);
    if (e.button == B::L1) sellYours(item, i, trayX(item, i), 5);
    const int left = m_run.jokers.count + m_run.itemCount;
    if (left != had && (m_screen == Screen::Shop || m_screen == Screen::BlindSelect)) saveRun(m_screen);  // a sale or use, kept for Continue
    if (m_tray >= left) m_tray = left - 1;  // -1 once nothing is left: back on the hand or the shop
}
// x of a Joker (row 0) or consumable (row 1) in the table's tray, as drawTray places them.
int MainScene::trayX(int row, int i) const {
    const int n = row ? m_run.itemCount : m_run.jokers.count;
    if (row) return 112 + 156 + i * (n > 1 ? 10 / (n - 1) : 0);
    // CardArea's spacing: 38 apart until they fill the tray, then squeezed to fit it, overlapping (many Jokers, Negatives)
    return 112 + 2 + (n > 1 && i * (148 - kArtW) / (n - 1) < 38 * i ? i * (148 - kArtW) / (n - 1) : 38 * i);
}
// Sells a Joker (row 0) or a consumable (row 1); its art dissolves at (x, y).
void MainScene::sellYours(int row, int i, int x, int y) {
    const int tile = row ? itemArt(m_run.items[i].set, m_run.items[i].id) : jokerArt(m_run.jokers.list[i].id);
    const char* who = row ? nullptr : run::jokerName(m_run.jokers.list[i].id);
    if (!row && tutorialRun() && m_run.ante == 1) return;  // its SELL is grey (sell() in the focus tabs)
    if (row ? m_run.sellItem(i) : m_run.sellJoker(i, &m_seeds)) m_noteT = 1, sold(tile, x, y, who), m_book.add(prof::kCardsSold), m_book.add(prof::kJokersSold, !row);
}
// Uses consumable i on the picked cards, taken from (x, y); false if it can't be.
bool MainScene::useYours(int i, int x, int y) {
    uint8_t ids[kHand], before[kHand];
    const int picked = picks(ids), had = m_handCount;
    for (int k = 0; k < had; k++) before[k] = m_hand[k];
    const run::Consumable& c = m_run.items[i];
    if (!m_run.canUse(c.set, c.id, m_handCount, ids, picked, true)) return false;
    useBefore(c.set, c.id, x, y, ids, picked, true);
    m_run.useItem(i, m_hand, m_handCount, ids, picked, m_seeds);
    useAfter();
    handChanged(before, had);
    if (m_screen == Screen::Table) {  // the hand after a use there
        if (!m_handCount) draw();  // shortcut: the game leaves you stuck with an empty hand here
        if (m_cursor >= m_handCount) m_cursor = m_handCount ? m_handCount - 1 : 0;
        if (!m_handCount) m_endT = kRoundEnd;
        const int left = m_run.jokers.count + m_run.itemCount;
        if (m_tray >= left) m_tray = left - 1;
    }
    return true;
}

// Pad mapping follows the game's: Cross = A (confirm), Circle = B (back), Square = the 'x' pip on PLAY.
void MainScene::onSetupEvent(const Pad::Event& e) {
    // A fresh profile has no deck wins, so only the first stake is offered.
    const int stakeOptions = m_book.stakes(m_deck);
    if (e.button == Pad::Button::L1 || e.button == Pad::Button::R1) {  // tabs in order; Continue is skipped without a save
        const int d = e.button == Pad::Button::R1 ? 1 : 2;
        int t = (m_challengeTab ? 2 : m_continueTab) + d;
        if (t % 3 == 1 && !m_savedSize) t += d;
        setupTab(t % 3 == 2), m_continueTab = t % 3 == 1;
        return;
    }
    if (m_challengeTab || m_continueTab) {  // Continue's b_play_cap continues the saved run
        if ((e.button == Pad::Button::Up || e.button == Pad::Button::Down) && (m_continueTab || m_book.challenges())) m_focus = m_focus == kFocusPlay ? kFocusBack : kFocusPlay;
        if (e.button == Pad::Button::Circle || (e.button == Pad::Button::Cross && m_focus == kFocusBack)) m_screen = Screen::Menu;
        else if (e.button == Pad::Button::Cross) m_continueTab ? wipe(&MainScene::resumeRun) : openChallenges(0);
        return;
    }
    switch (e.button) {
        case Pad::Button::Up: m_focus = (m_focus + kFocusCount - 1) % kFocusCount; break;
        case Pad::Button::Down: m_focus = (m_focus + 1) % kFocusCount; break;
        case Pad::Button::Left:
        case Pad::Button::Right: {
            int d = e.button == Pad::Button::Left ? -1 : 1;
            if (m_focus == kFocusDeck) m_deck = (m_deck + d + 15) % 15, m_stake = m_stake < m_book.stakes(m_deck) ? m_stake : m_book.stakes(m_deck) - 1;
            if (m_focus == kFocusStake) m_stake = (m_stake + d + stakeOptions) % stakeOptions;
            break;
        }
        case Pad::Button::Cross:
            if (m_focus == kFocusSeeded) {
                m_seeded = !m_seeded;
                if (m_seeded) m_screen = Screen::Seed;
            }
            if (m_focus == kFocusPlay) wipe(&MainScene::startRun);
            if (m_focus == kFocusBack) m_screen = Screen::Menu;
            break;
        case Pad::Button::Square: wipe(&MainScene::startRun); break;
        case Pad::Button::Circle: m_screen = Screen::Menu; break;  // exit_overlay_menu: the menu stays as it was
        default: break;
    }
}

// Every button but Start and Select is part of the code.
void MainScene::onSeedEvent(const Pad::Event& e) {
    if (e.button == Pad::Button::Start || (e.button == Pad::Button::Select && m_typed.count == 0)) {
        m_seeded = m_typed.count > 0;  // an empty code means a random seed
        m_screen = Screen::Setup;
        return;
    }
    if (e.button == Pad::Button::Select) { m_typed.count--; return; }
    for (int i = 0; i < seedcode::kButtons; i++)
        if (kPadIcons[i].button == e.button && m_typed.count < seedcode::kMaxPresses) m_typed.button[m_typed.count++] = uint8_t(i);
}

void MainScene::startRun() {
    const int ch = m_chSel;  // set only from the challenge list's PLAY
    m_chSel = -1;
    if (ch < 0 && m_book.locked(prof::kDeck, m_deck)) return;  // can_start_run
    m_run = {};
    if (ch >= 0) m_seeded = false, m_typed = {};  // start_challenge_run: never seeded
    char seed[9] = {};
    if (m_seeded) {
        seedcode::toSeed(m_typed, seed);
        m_runCode = m_typed;
    } else if (ch < 0 && !m_tut.complete && !m_tut.has(tut::kBigBlind)) {  // docs/tutorial.md phase 2: not a typed seed
        __builtin_memcpy(seed, RK_0888, 8);
        m_runCode = seedcode::fromSeed(seed);
    } else {
        // the starting seed: 8 random characters seeded from something the player did
        // (the game uses the cursor; we use the timing of every button so far).
        luarng::Random rng;
        rng.seed(double(m_entropy));
        for (int i = 0; i < 8; i++)
            seed[i] = char(rng.random() > 0.7 ? rng.random('1', '9') : rng.random() > 0.45 ? rng.random('A', 'N') : rng.random('P', 'Z'));
        m_runCode = seedcode::fromSeed(seed);
    }
    m_run.deck = run::Deck(m_deck);  // both in the game's order
    m_run.stake = m_stake + 1, m_run.seeded = m_seeded || !__builtin_memcmp(seed, RK_0888, 8);
    if (ch >= 0) m_run.challenge = run::Challenge(ch), m_run.deck = run::kNoDeck, m_run.stake = 1;  // the challenge deck: no effect
    m_book.lockRun(m_run), m_book.off = m_run.seeded || ch >= 0, m_book.seeded = m_run.seeded, m_book.newCollection = m_book.maxJokers = 0;
    if (ch < 0 && !m_tut.complete && !m_tut.has(tut::kShop)) m_run.forcedVoucher = run::VO_13, m_run.forcedShop = 2, m_run.packSurcharge = true;
    if (ch < 0 && !m_tut.complete && !m_tut.has(tut::kBigBlind)) m_run.forcedTags[0] = run::TG_14, m_run.forcedTags[1] = run::TG_15;
    m_seeds.set(seed);
    m_run.begin(m_seeds);
    LOG("run: %s, %s seed %s", kDecks[m_deck].name, m_seeded ? "typed" : "random", seed);
    m_moneyShown = {double(m_run.money), double(m_run.money), 0}, m_scoreShown = {};  // a new run doesn't count up to its money
    toBlindSelect();
}

void MainScene::rect(int x, int y, int w, int h, psyqo::Color c) {
    psyqo::Prim::Rectangle r(c);
    r.position = {{.x = int16_t(x), .y = int16_t(y)}};
    r.size = {{.x = int16_t(w), .y = int16_t(h)}};
    viewer.gpu().sendPrimitive(r);
}

void MainScene::text(int x, int y, const char* s, psyqo::Color c, int scale, bool shadow, bool) {
    if (shadow) text(x + (scale + 1) / 2, y + (scale + 1) / 2, s, kBlack, scale, false);
    psyqo::PrimPieces::TPageAttr tpage;
    tpage.setPageX(kFontX / 64).setPageY(0).set(psyqo::Prim::TPageAttr::Tex4Bits);
    // Texture colour is modulated by colour/128, so halve it to turn the white glyphs into c.
    psyqo::Color tint = {{.r = uint8_t(c.r >> 1), .g = uint8_t(c.g >> 1), .b = uint8_t(c.b >> 1)}};
    for (; *s; s++) {
        if (*s < 32) { if (*s == 030 && s[1]) s++; continue; }  // texts.py's colour codes: wrapped() reads them, nothing to draw
        int i = (*s > 126 ? '?' : *s) - 32;
        psyqo::Prim::TexturedQuad q(tint);
        q.tpage = tpage;
        const bool big = scale > 1;
        // tinyfont's cells: the last column and row are always blank; leaving them out keeps out the neighbours.
        const int u = big ? kBigAt[i] & 0xff : i % 16 * kGlyphW, shelf = kBigAt[i] >> 8;
        const int v = kFontY + (big ? shelf % 3 * 16 : i / 16 * kGlyphH);
        const int gw = big ? kBigAdvance[i] - 1 : kGlyphW - 1, gh = big ? kBigH : kGlyphH - 1;
        const int w = big ? gw * scale / 2 : gw, h = big ? gh * scale / 2 : gh;
        q.clutIndex = big ? psyqo::PrimPieces::ClutIndex((kBigClutX + shelf / 3 * 16) / 16, kBigClutY) : psyqo::PrimPieces::ClutIndex(0, kFontClutY);
        // Big: 11 px capitals where 10 px ones were, on the same baseline. Small: '$' sits a row higher (tinyfont.py).
        const int gy = y - (big ? scale / 2 : *s == '$');
        q.pointA = {{.x = int16_t(x), .y = int16_t(gy)}};
        q.pointB = {{.x = int16_t(x + w), .y = int16_t(gy)}};
        q.pointC = {{.x = int16_t(x), .y = int16_t(gy + h)}};
        q.pointD = {{.x = int16_t(x + w), .y = int16_t(gy + h)}};
        q.uvA = {.u = uint8_t(u), .v = uint8_t(v)};
        q.uvB = {.u = uint8_t(u + gw), .v = uint8_t(v)};
        q.uvC.u = uint8_t(u), q.uvC.v = uint8_t(v + gh);
        q.uvD.u = uint8_t(u + gw), q.uvD.v = uint8_t(v + gh);
        viewer.gpu().sendPrimitive(q);
        x += advance(*s, scale);
    }
}

// A panel, a little lighter at the top and darker at the bottom: with the GPU's dither on, a CRT shows soft depth.
void MainScene::roundRect(int x, int y, int w, int h, psyqo::Color c) {
    if (w < 4 || h < 4) return;  // too small for its corners: rect() would get a negative size, a bar across the screen
    rect(x + 2, y, w - 4, h, c);
    rect(x + 1, y + 1, w - 2, h - 2, c);
    if (!CRT) { rect(x, y + 2, w, h - 4, c); return; }
    auto shade = [c](int pct) {
        auto ch = [pct](int v) { v = v * pct / 100; return uint8_t(v > 255 ? 255 : v); };
        return psyqo::Color{{.r = ch(c.r), .g = ch(c.g), .b = ch(c.b)}};
    };
    psyqo::Prim::GouraudQuad q;
    q.setColorA(shade(108)).setColorB(shade(108)).setColorC(shade(90)).setColorD(shade(90));
    q.setPointA({{.x = int16_t(x), .y = int16_t(y + 2)}}).setPointB({{.x = int16_t(x + w), .y = int16_t(y + 2)}});
    q.setPointC({{.x = int16_t(x), .y = int16_t(y + h - 2)}}).setPointD({{.x = int16_t(x + w), .y = int16_t(y + h - 2)}});
    viewer.gpu().sendPrimitive(q);
}

void MainScene::quad(psyqo::PrimPieces::TPageAttr tpage, int clutY, int u, int v, int uw, int vh, int x, int y, int w,
                     int h, int fade, int fadeLen) {
    using namespace psyqo::Prim::TPageAttr;
    if (fade >= fadeLen) fade = -1;
    if (fade >= 0) {
        // The dissolve shader burns in from white: a quarter, then a half additive-ish blend, brightened.
        tpage.set(fade * 3 < fadeLen ? FullBackAndQuarterFront : HalfBackAndHalfFront);
    }
    psyqo::Prim::TexturedQuad q(fade >= 0 ? grey(0xff - 0x7f * fade / fadeLen) : grey(0x80));  // 0x80 = unmodulated
    if (fade >= 0) q.setSemiTrans();
    q.tpage = tpage;
    q.clutIndex = psyqo::PrimPieces::ClutIndex(0, clutY);
    q.pointA = {{.x = int16_t(x), .y = int16_t(y)}};
    q.pointB = {{.x = int16_t(x + w), .y = int16_t(y)}};
    q.pointC = {{.x = int16_t(x), .y = int16_t(y + h)}};
    q.pointD = {{.x = int16_t(x + w), .y = int16_t(y + h)}};
    q.uvA = {.u = uint8_t(u), .v = uint8_t(v)};
    q.uvB = {.u = uint8_t(u + uw), .v = uint8_t(v)};
    q.uvC.u = uint8_t(u), q.uvC.v = uint8_t(v + vh);
    q.uvD.u = uint8_t(u + uw), q.uvD.v = uint8_t(v + vh);
    viewer.gpu().sendPrimitive(q);
}

void MainScene::sprite(int page, int u, int v, int uw, int vh, int x, int y, int w, int h, int fade, int fadeLen) {
    psyqo::PrimPieces::TPageAttr tpage;
    tpage.setPageX(5 + 2 * (page % 5)).setPageY(page / 5).set(psyqo::Prim::TPageAttr::Tex8Bits);
    quad(tpage, kClutY + page, u, v, uw, vh, x, y, w, h, fade, fadeLen);
}

MainScene::Backdrop MainScene::backdropFor() const {
    // Game Over, the win screen and the overlays (your cards, run info, collection) keep what is there.
    if (m_screen != Screen::Table && m_screen != Screen::BlindSelect && m_screen != Screen::Shop && m_screen != Screen::Pack &&
        m_screen != Screen::CashOut)
        return m_bgTo;
    if (m_screen == Screen::Pack) switch (run::packDef(m_run.pack).kind) {  // 1.3's order: packs first
        case run::PackKind::Arcana: return {rgb(tint::darken(gc::BLACK, .2)), rgb(tint::scale(gc::PURPLE, 1.3)), rgb(tint::scale(gc::PURPLE, .4)), rgb(tint::mix(0xffffff, gc::BLACK, .9)), 384};
        case run::PackKind::Spectral: return {rgb(tint::darken(gc::BLACK, .2)), rgb(tint::scale(gc::SECONDARY_SET_Spectral, 1.3)), rgb(tint::scale(gc::SECONDARY_SET_Spectral, .4)), rgb(tint::mix(gc::SECONDARY_SET_Spectral, gc::BLACK, .9)), 512};
        case run::PackKind::Standard: return {kRed, rgb(tint::scale(gc::BLACK, .8 * 1.3)), rgb(tint::scale(gc::BLACK, .8 * .4)), kRed, 768};
        case run::PackKind::Buffoon: return {kUiBlack, rgb(tint::scale(gc::FILTER, 1.3)), rgb(tint::scale(gc::FILTER, .4)), rgb(gc::FILTER), 512};
        case run::PackKind::Celestial: return {rgb(tint::scale(gc::BLACK, .9)), rgb(tint::scale(gc::BLACK, 1.3)), rgb(tint::scale(gc::BLACK, .7, false)), rgb(tint::mix(gc::SECONDARY_SET_Planet, gc::BLACK, .9)), 768};
    }
    const psyqo::Color rim = m_screen == Screen::Shop ? rgb(tint::mix(gc::RED, gc::BLACK, .9)) : kNoRim;
    if (m_run.ante > run::kWinAnte) return {rgb(tint::scale(gc::BLIND_won, .9)), rgb(tint::scale(gc::BLIND_won, 1.3)), rgb(tint::scale(gc::BLIND_won, .7)), rim, 256};  // endless
    // The blind's name is a boss's only while its round is played (Blind:defeat empties it): green everywhere else.
    if (m_screen != Screen::Table || m_run.blind != run::kBoss) return {rgb(tint::scale(gc::BLIND_Small, .9)), rgb(tint::scale(gc::BLIND_Small, 1.3)), rgb(tint::scale(gc::BLIND_Small, .7)), rim, 256};
    const auto& b = m_run.def();
    if (b.finisher) return {kRed, kBlue, rgb(tint::darken(gc::BLACK, .4)), rim, 768};  // Showdown: the only tertiary colour
    // C is the boss colour; L and D its light and dark mixes over gc::BLACK, as common_events.lua:358 and 285 (spin skipped)
    const psyqo::Color boss = rgb(b.colour);
    auto ch = [](int v, int black, int times10) { const int n = (v * 3 + black * 7) * 9 / 100 + 25; return uint8_t(n * times10 / 10 > 255 ? 255 : n * times10 / 10); };
    const psyqo::Color l = {{.r = ch(boss.r, kUiBlack.r, 13), .g = ch(boss.g, kUiBlack.g, 13), .b = ch(boss.b, kUiBlack.b, 13)}};
    const psyqo::Color d = {{.r = ch(boss.r, kUiBlack.r, 4), .g = ch(boss.g, kUiBlack.g, 4), .b = ch(boss.b, kUiBlack.b, 4)}};
    return {boss, l, d, rim, 512};
}

// splash.fs, precomputed at 160x120: the frames forwards then back, so the loop has no seam. On real time, as TIMERS.REAL.
// Two neighbours are added together, weighted by the time between them. They are always one odd and one even frame, so each
// kind has its place in VRAM and a frame is sent once.
void MainScene::swirl(int clut, int div) {
    static_assert(kSwirl2Y + kSwirl2Cut + 1 <= 512);  // one row past the cut: the GPU may read it on the first part's last line
    shift(-m_roomX, -m_roomY);  // the background stays put as the room sways
    static int16_t inVram[2] = {-1, -1};
    const uint32_t t = viewer.gpu().getFrameCount() * (kSwirlFps * 128) / div;
    const int w = int(t % 128) | 1;  // odd, so never exact: the two layers always lose one level in all, which swirlLift gives back
    for (int odd = 1; odd >= 0; odd--) {  // the one in two parts goes first: adding it would show the seam
        const int i = (t / 128 % 2) != uint32_t(odd), k = (t / 128 + i) % (2 * kSwirlFrames - 2), f = k < kSwirlFrames ? k : 2 * kSwirlFrames - 2 - k;
        const uint16_t* const px = reinterpret_cast<const uint16_t*>(kSwirl[f]);
        if (inVram[odd] != f) {
            inVram[odd] = int16_t(f), m_perf.vram += kSwirlW * kSwirlH / 2;
            if (!odd) viewer.gpu().uploadToVRAM(px, psyqo::Rect{.pos = {{.x = kSwirlX, .y = 0}}, .size = {{.w = kSwirlW / 4, .h = kSwirlH}}});
            else for (int s = 0; s < 2; s++)
                viewer.gpu().uploadToVRAM(px + s * kSwirl2Cut * kSwirlW / 4, psyqo::Rect{.pos = {{.x = int16_t(kSwirl2X + 64 * s), .y = kSwirl2Y}}, .size = {{.w = kSwirlW / 4, .h = int16_t(s ? kSwirlH - kSwirl2Cut : kSwirl2Cut + 1)}}});
        }
        for (int s = 0; s <= odd; s++) {
            const int y = s * kSwirl2Cut * 2, v = odd ? kSwirl2Y % 256 : 0, h = !odd ? kSwirlH : s ? kSwirlH - kSwirl2Cut : kSwirl2Cut;
            psyqo::Prim::TexturedQuad q(grey(uint8_t(i ? w : 128 - w)));
            q.tpage.setPageX(odd ? kSwirl2X / 64 + s : kSwirlX / 64).setPageY(odd).set(psyqo::Prim::TPageAttr::Tex4Bits);
            if (!odd) q.setSemiTrans().tpage.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
            q.clutIndex = psyqo::PrimPieces::ClutIndex(clut, kSwirlClutY);
            // Exactly 2x for every part, so both layers sample the same texel row on every line: a texel short at the edges
            // gave the whole layer 119/240 against the split one's 1/2 and 39/80, and the fade shimmered up and down. The
            // edges' last line may read one texel past the frame (PCSX-Redux does), so they are mended below.
            q.pointA = {{.x = 0, .y = int16_t(y)}}, q.pointB = {{.x = 320, .y = int16_t(y)}}, q.pointC = {{.x = 0, .y = int16_t(y + h * 2)}}, q.pointD = {{.x = 320, .y = int16_t(y + h * 2)}};
            const int end = v + h;
            q.uvA = {.u = 0, .v = uint8_t(v)}, q.uvB = {.u = kSwirlW, .v = uint8_t(v)};
            q.uvC.u = 0, q.uvC.v = uint8_t(end), q.uvD.u = kSwirlW, q.uvD.v = uint8_t(end);
            viewer.gpu().sendPrimitive(q);
        }
    }
    // The last column and row again, from their neighbours: whatever the GPU read past the frame's edge is gone.
    const int16_t base = viewer.gpu().getParity() ? 256 : 0;
    VramCopy c;
    c.src = {{.x = 318, .y = base}}, c.dst = {{.x = 319, .y = base}}, c.size = {{.x = 1, .y = 240}};
    viewer.gpu().sendPrimitive(c);
    c.src = {{.x = 0, .y = int16_t(base + 238)}}, c.dst = {{.x = 0, .y = int16_t(base + 239)}}, c.size = {{.x = 320, .y = 1}};
    viewer.gpu().sendPrimitive(c);
    shift(0, 0);
}

void MainScene::drawFelt() {
    viewer.gpu().clear(kFelt);
    if (const Backdrop want = backdropFor(); !same(want, m_bgTo)) m_bgFrom = bgNow(), m_bgTo = want, m_bgAt = m_frames;
    const Backdrop now = bgNow();
    static Backdrop drawn = {};
    static uint16_t clut[16];
    if (!same(now, drawn)) {  // background.fs's colour for each of the swirl's 16 levels
        drawn = now;
        // shortcut: splash.fs's field read as background.fs's paint_res; generate background.fs's own field in png2psx.py if RAM frees up (docs/backgrounds.md 5.5)
        // all in 1/4096 (Q12); contrast arrives in 1/256
        const int cm = now.contrast * sh::kBgScale + sh::kBgBase, k = sh::kBgFade * 256 / now.contrast;  // background.fs's contrast terms
        auto clamp0 = [](int v) { return v < 0 ? 0 : v; };
        for (int i = 0; i < 16; i++) {
            const int raw = i * 5652 / 15, pr = raw * cm / 4096 > 8192 ? 8192 : raw * cm / 4096;  // 1.38: saturates at contrast 1
            const int c1 = clamp0(4096 - cm * (pr > 4096 ? pr - 4096 : 4096 - pr) / 4096), c2 = clamp0(4096 - cm * pr / 4096);
            const int c3 = 4096 - (c1 + c2 > 4096 ? 4096 : c1 + c2);
            auto mix = [&](int c, int l, int d) { const int v = (k * c + (4096 - k) * ((c * c1 + l * c2 + d * c3) / 4096) / 1) / 4096 / 8; return v > 31 ? 31 : v; };
            clut[i] = swirlLift(uint16_t(mix(now.c.r, now.l.r, now.d.r) | mix(now.c.g, now.l.g, now.d.g) << 5 | mix(now.c.b, now.l.b, now.d.b) << 10));
        }
    }
    viewer.gpu().uploadToVRAM(clut, psyqo::Rect{.pos = {{.x = 16, .y = kSwirlClutY}}, .size = {{.w = 16, .h = 1}}});
    swirl(1, 120);  // half the menu's speed: background.fs moves slower
    drawMotes();
}

// The particle layers of docs/backgrounds.md 2.4, by PackKind (Arcana, Celestial, Standard, Buffoon, Spectral): colours,
// life in frames, peak size in px, top speed in 1/256 px a frame. Celestial's meteors are apart. Buffoon has none.
struct MoteLayer { psyqo::Color c[4]; uint8_t colours; uint16_t life; uint8_t size; uint8_t speed; };
constexpr MoteLayer kMoteLayers[5] = {
    {{rgb(0xffffff), rgb(tint::lighten(gc::PURPLE, .4)), rgb(tint::lighten(gc::PURPLE, .2)), rgb(tint::lighten(gc::GOLD, .2))}, 4, 60, 3, 55},  // Arcana: 0.77 u/s
    {{rgb(0xffffff), rgb(gc::STARS_1), rgb(gc::STARS_2)}, 3, 900, 2, 5},                 // Celestial's stars
    {{kUiBlack, kRed}, 2, 180, 5, 10},                               // Standard
    {{}, 0, 0, 0, 0},                                                              // Buffoon
    {{rgb(0xffffff), rgb(tint::lighten(gc::GOLD, .2))}, 2, 180, 2, 10},                               // Spectral
};
void MainScene::spawnMote(bool meteor, bool anyAge) {
    const MoteLayer& L = kMoteLayers[m_moteKind];
    for (Mote& m : m_motes) {
        if (m.life) continue;
        const int a = int(moteRand() & 4095), sp = meteor ? 205 : int(moteRand() % (L.speed + 1));
        m.x = int32_t(moteRand() % 320) << 8, m.y = int32_t(moteRand() % 240) << 8;
        m.vx = int16_t(sp * icos(a) / 4096), m.vy = int16_t(sp * isin(a) / 4096);
        m.life = meteor ? 90 : L.life, m.size = meteor ? 1 : L.size, m.c = meteor ? kText : L.c[moteRand() % L.colours];
        m.age = anyAge ? uint16_t(moteRand() % m.life) : 0;  // initialize = true: as if it ran 15 s already
        return;
    }
}
void MainScene::startMotes(int kind) {
    for (Mote& m : m_motes) m.life = 0;
    m_moteKind = kMoteLayers[kind].colours ? kind : -1, m_motesAt = m_frames, m_motesOutAt = 0;
    if (m_moteKind >= 0) for (int i = 0; i < 48; i++) spawnMote(false, true);
}
void MainScene::drawMotes() {
    if (m_moteKind < 0) return;
    const MoteLayer& L = kMoteLayers[m_moteKind];
    const int in = int(m_frames - m_motesAt), out = m_motesOutAt ? int(m_frames - m_motesOutAt) : 0;
    if (out >= 60) { m_moteKind = -1; return; }
    if (!m_motesOutAt && m_frames % (L.life / 48 > 1 ? L.life / 48 : 1) == 0) spawnMote(false, false);  // about 48 alive
    if (!m_motesOutAt && m_moteKind == int(run::PackKind::Celestial) && in % 120 == 119) spawnMote(true, false);
    const int seen = (in < 60 ? in : 60) * (60 - out) * 256 / 3600;  // fade(1, 0) in, then out on whatever screen is next
    const psyqo::Color under = bgNow().c;
    // shortcut: no 7%/s drag and no turning (Particles' facing); add them if the motes look too even or too static
    for (Mote& m : m_motes) {
        if (!m.life) continue;
        if (++m.age >= m.life) { m.life = 0; continue; }
        m.x += m.vx, m.y += m.vy;
        const int tri = 2 * (m.age < m.life - m.age ? m.age : m.life - m.age), size = m.size * tri / m.life;  // full at mid-life
        const int px = m.x >> 8, py = m.y >> 8, sz = size < 1 ? 1 : size;
        rect(px - sz / 2, py - sz / 2, sz, sz, mixColour(under, m.c, seen));
    }
}

void MainScene::drawSwirl() {
    swirl(0, 60);
}

// game.lua:1466: card i of the splash's 200 sets off kVortex.at[i] frames in (from 3 s, ever closer together).
struct VortexAt { uint16_t at[200]; };
constexpr VortexAt kVortex = [] {
    VortexAt v{};
    double t = 3;
    for (int i = 1; i <= 200; i++) {
        v.at[i - 1] = uint16_t(t * 60 + 0.5);
        double d = 0.2 * (170 - i) / 500;
        if (d < 0.016) d = 0.016;
        t += 1.0 / i > d ? 1.0 / i : d;
    }
    return v;
}();
static_assert(kVortex.at[199] < kSplashFrames - 100);

// The whole screen in one colour, blended by the last TPage when semi.
static psyqo::Prim::Rectangle screenRect(psyqo::Color c, bool semi = false) {
    psyqo::Prim::Rectangle r(c);
    if (semi) r.setSemiTrans();
    r.position = {{.x = 0, .y = 0}}, r.size = {{.x = 320, .y = 240}};
    return r;
}


// A light of radius r0 (1/16 px) added over the screen: white to r1, fading to nothing at r0, then a faint halo out to 2 r0.
void MainScene::light(int r1, int r0) {
    using namespace psyqo::Prim;
    auto& gpu = viewer.gpu();
    if (r1 >= 200 * 16) { gpu.sendPrimitive(screenRect(kText)); return; }
    TPage add;
    add.attr.set(TPageAttr::FullBackAndFullFront).setDithering(true);
    gpu.sendPrimitive(add);
    constexpr int N = 24;
    auto pt = [](int a, int rad) { return psyqo::Vertex{{.x = int16_t(160 + icos(a) * rad / 65536), .y = int16_t(120 + isin(a) * rad / 65536)}}; };
    for (int i = 0; i < N; i++) {
        const int a = i * 2048 / N, b = (i + 1) * 2048 / N;
        auto ring = [&](int ra, int ca, int rb, int cb) {
            GouraudQuad q;
            q.setColorA(grey(ca)).setColorB(grey(ca)).setColorC(grey(cb)).setColorD(grey(cb)).setSemiTrans();
            q.setPointA(pt(a, ra)).setPointB(pt(b, ra)).setPointC(pt(a, rb)).setPointD(pt(b, rb));
            gpu.sendPrimitive(q);
        };
        if (r1 > 0) ring(0, 255, r1, 255);
        ring(r1 > 0 ? r1 : 0, r1 > 0 ? 255 : 255 * r0 / (r0 - r1), r0, 0x30);
        ring(r0, 0x30, r0 * 2, 0);
    }
}

// The splash (game.lua:1373), f frames in, a proof of concept: splash.fs's vortex, Jimbo rising and burning white,
// 200 cards sucked in (vortex.fs's twist), and flash.fs's light in the middle that fills the screen at the end.
// shortcut: no card shadows, Jimbo doesn't tilt, the vortex is the menu's swirl recoloured and darkened, not splash.fs's own smoke.
void MainScene::drawSplash(int f) {
    using namespace psyqo::Prim;
    auto& gpu = viewer.gpu();
    static uint16_t clut[16];
    if (!clut[0]) for (int i = 0; i < 16; i++) clut[i] = swirlLift(kSplashClut[i]);
    gpu.uploadToVRAM(clut, psyqo::Rect{.pos = {{.x = 16, .y = kSwirlClutY}}, .size = {{.w = 16, .h = 1}}});
    swirl(1, 60);
    // splash.fs's smoke threshold: a share of L_BLACK at first (sh::splashBlack), the swirl showing through from about 3 s, clear by 10 s
    if (const int dark = f < 180 ? 255 : f < 600 ? 255 - (f - 180) * 255 / 420 : 0) {
        TPage tp;
        tp.attr.set(TPageAttr::FullBackSubFullFront);
        gpu.sendPrimitive(tp);
        gpu.sendPrimitive(screenRect(grey(dark), true));
        tp.attr.set(TPageAttr::FullBackAndFullFront);
        gpu.sendPrimitive(tp);
        const psyqo::Color c{{.r = uint8_t(sh::splashBlack(16) * dark / 255), .g = uint8_t(sh::splashBlack(8) * dark / 255), .b = uint8_t(sh::splashBlack(0) * dark / 255)}};
        gpu.sendPrimitive(screenRect(c, true));
    }
    // Jimbo at 0.2 s, 1.2x a card, up from 10 units below and floating; burnt away white from 2 s over 8.4 s
    if (f >= 12) {
        const int k = f - 12 < 24 ? 24 - (f - 12) : 0, y = 120 - 26 + 160 * k * k / 576 + isin(f * 9) * 2 / 4096;
        m_burn = f < 120 ? -1 : (f - 120) * 256 / 504, m_burnEdge = kText;
        if (m_burn < 256) art(jokerArt(run::J_001), 160 - 20, y, 40, 53);
        m_burn = -1;
    }
    // The vortex's cards: each from (18 + size) units out to the middle in 0.9 x speed, shrinking, twisted round more
    // the nearer the middle and the later it is (vortex.fs). Card i's life only shortens, so the live ones are a run.
    while (m_vortexLo < 200 && f >= kVortex.at[m_vortexLo] + 108 - (m_vortexLo + 1) * 27 / 100) m_vortexLo++;
    for (int i = m_vortexLo; i < 200 && f >= kVortex.at[i]; i++) {
        const int life = 108 - (i + 1) * 27 / 100, p = f - kVortex.at[i], left = life - p;
        if (left <= 0) continue;
        const uint32_t h = uint32_t(i + 1) * 2654435761u;
        const int size = (600 - 2 * (i + 1)) * (256 + int(h >> 24)) / 300;  // card widths x 256: (2 - i/300)(1 + rand)
        const int r = (18 * 256 + size) * 16 / 256 * left / life;            // px, 16 to a unit
        const int w = 33 * size / 256 * left / life, hh = w * 4 / 3;
        if (r - hh > 220 || w < 2) continue;
        const int len = r * 4096 / 400, er = sh::kVortexR - sh::kVortexRT * f / 60;            // in 1/4096 of the diagonal, shrinking with t
        int sm = len < er ? 4096 - len * 4096 / er : 0;
        sm = sm * sm / 4096 * (3 * 4096 - 2 * sm) / 4096;                    // smoothstep
        const int twist = (sh::kVortexA + sh::kVortexAT * f / 60) * sm / 4096;                   // growing with t, in 1/1024 pi
        const int a = int(h >> 13 & 2047) + twist;
        run::Card c;
        c.rank = uint8_t(2 + (h >> 4) % 13), c.suit = run::Suit(h >> 9 & 3), c.faceDown = (h >> 16 & 255) < 51;
        runCard(c, 160 + isin(a) * r / 4096, 120 + icos(a) * r / 4096, w, hh, a, grey(0x80), {});
    }
    // the white flash (after flash.fs): a disc that grows from the middle, then a second wave; radii in 1/16 px
    if (f > sh::kFlashStart) {
        int r0 = isqrt(sh::kFlashGrow * (f - sh::kFlashStart)), r1 = r0 - sh::kFlashBand;
        if (f > sh::kFlash2) {
            const int r0b = (f - sh::kFlash2) * (f - sh::kFlash2) * sh::kFlashWaveN / sh::kFlashWaveD;
            if (r0b > r0) r0 = r0b, r1 = r0b - sh::kFlashWave;
        }
        light(r1, r0);
    }
}

void MainScene::label(int cx, int y, const char* s, psyqo::Color c, int scale, bool bold) {
    text(cx - textW(s, scale, bold) / 2, y, s, c, scale, true, bold);
}

void MainScene::description(const Entry& e, int x, int y, int w, bool locked, int scale) {
    // The white box with centred, colour-marked lines (localize{type = 'descriptions'}); a locked deck's condition instead.
    const int lines = locked ? e.lockLines : e.lines;
    const int lh = scale > 1 ? 12 : 8;
    roundRect(x, y, w, lines * lh + 4, kText);
    for (int l = 0; l < lines; l++) {
        const Line& line = locked ? e.lock[l] : e.text[l];
        int len = 0;
        for (int r = 0; r < line.count; r++) len += textW(line.runs[r].text, scale);
        int tx = x + (w - len) / 2;
        for (int r = 0; r < line.count; r++) {
            text(tx, y + 1 + l * lh, line.runs[r].text, rgb(line.runs[r].rgb), scale, false);  // on white: no shadow, as the original
            tx += textW(line.runs[r].text, scale);
        }
    }
}

void MainScene::cycle(int x, int y, int w, int h, bool enabled, bool focused) {
    // create_option_cycle: red < and > tabs either side; black and greyed out with fewer than 2 options.
    psyqo::Color c = enabled ? kRed : kUiBlack, t = enabled ? kText : kInactive;
    if (focused) outline(x, y, w, h);
    roundRect(x, y, 12, h, c);
    roundRect(x + w - 12, y, 12, h, c);
    text(x + 2, y + h / 2 - 6, "<", t);
    text(x + w - 10, y + h / 2 - 6, ">", t);
    roundRect(x + 15, y, w - 30, h, kUiBlack);
}

void MainScene::drawPanel() {
    drawSwirl();
    frame(6, 4, 308, 230);
}
void MainScene::frame(int x, int y, int w, int h, psyqo::Color room) {
    // create_UIBox_generic_options: the room greyed at 70%, a JOKER_GREY rim round an L_BLACK panel.
    veil(0, 0, 320, 240, room);
    roundRect(x, y + 2, w, h, darken(kJokerGrey));
    roundRect(x, y, w, h, kJokerGrey);
    roundRect(x + 2, y + 2, w - 4, h - 4, kPanel);
}

void MainScene::padIcon(int digit, int x, int y, int scale) {
    const PadIcon& icon = kPadIcons[digit];
    roundRect(x, y, kIcon * scale, kIcon * scale, rgb(0x1d2425));
    if (!icon.glyph[6]) {
        const char* name = kPadNames[icon.button];
        text(x + (kIcon * scale - textW(name, scale)) / 2, y + 3 * scale, name, icon.colour, scale);
        return;
    }
    for (int row = 0; row < 7; row++)
        for (int col = 0; col < 7; col++) {  // one rectangle per run of set pixels
            int from = col;
            while (col < 7 && (icon.glyph[row] & (0x40 >> col))) col++;
            if (col > from) rect(x + (2 + from) * scale, y + (2 + row) * scale, (col - from) * scale, scale, icon.colour);
        }
}

// --- docs/options-menu.md: the Options overlay, its placeholders, Stats and Card Stats ---
void MainScene::onChallengesEvent(const Pad::Event& e) {
    using B = Pad::Button;
    // Rows, then the page cycle and Back; on the right the tabs, PLAY and Back.
    static constexpr int8_t kUp[] = {kChBack, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, kChTabs, kChTabs, kChPage};
    static constexpr int8_t kDown[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, kChPage, kChBack, kChPlay, kChBack, 0};
    const int f = m_ofocus, d = e.button == B::Right ? 1 : -1;
    switch (e.button) {
        case B::Up: m_ofocus = kUp[f]; break;
        case B::Down: m_ofocus = kDown[f]; break;
        case B::L1: case B::R1: openChallenges(!m_chPage); break;  // two pages: either way is the other one
        case B::Left: case B::Right:
            if (f == kChPage) openChallenges(!m_chPage);
            else if (f < kChRows && d > 0 && m_chSel >= 0) m_ofocus = kChTabs;
            else if (f == kChTabs && m_otab + d >= 0) m_otab = int8_t(m_otab + d > 2 ? 2 : m_otab + d);
            else if ((f == kChTabs || f == kChPlay) && d < 0) m_ofocus = int8_t(m_chSel % kChRows);
            break;
        case B::Cross:
            if (f < kChRows && m_chPage * kChRows + f < m_book.challenges()) m_chSel = int8_t(m_chPage * kChRows + f), m_otab = 0;
            if (f == kChPlay) m_overlay = Overlay::None, wipe(&MainScene::startRun);
            if (f != kChBack) break;
            [[fallthrough]];
        case B::Circle: case B::Start: m_chSel = -1, m_overlay = Overlay::None, openSetup(true); break;
        default: break;
    }
}
void MainScene::drawChallenges() {
    frame(4, 4, 312, 232);
    const int open = m_book.challenges();
    for (int r = 0; r < kChRows; r++) {
        const int i = m_chPage * kChRows + r, y = 11 + 15 * r;
        const char* n = fmt("%d", i + 1);
        text(19 - textW(n, 1), y + 4, n, kText, 1);
        if (i == m_chSel) for (int k = 0; k < 4; k++) rect(21 + k, y + 3 + k, 1, 7 - 2 * k, kRed);
        button(27, y, 78, 12, i < open ? kChallengeNames[i] : k_locked, i < open ? kRed : kBgInactive, m_ofocus == r);
        const bool done = m_book.p.challengesDone >> i & 1;
        roundRect(108, y + 3, 7, 7, done ? kLuaGreen : kUiBlack);
        if (done) for (int k = 0; k < 5; k++) rect(109 + k, y + (k < 2 ? 6 + k : 9 - k), 1, 2, kText);  // a tick
    }
    pip(Pad::Button::L1, 14, 171), pip(Pad::Button::R1, 110, 171);
    button(27, 165, 70, 13, fmt("<  %s %d/2  >", k_page, m_chPage + 1), kRed, m_ofocus == kChPage);
    wrapped(62, 185, 100, fmt(v_challenges_completed, __builtin_popcount(m_book.p.challengesDone), kChallengeCount), kText);
    backButton(10, 213, 300, m_ofocus == kChBack);
    if (m_chSel < 0) {
        roundRect(120, 11, 190, 195, kUiBlack);
        label(215, 104, ph_select_challenge, kText, 1);
        return;
    }
    drawChallenge(kChallengeDefs[m_chSel]);
}
void MainScene::onAchievementsEvent(const Pad::Event& e) {
    using B = Pad::Button;
    const int d = e.button == B::Right || e.button == B::R1 ? 1 : e.button == B::Left || e.button == B::L1 ? -1 : 0;
    if (e.button == B::Up || e.button == B::Down) m_ofocus = int8_t(!m_ofocus);
    else if (d && (m_ofocus == 0 || e.button == B::L1 || e.button == B::R1)) m_achPage = int8_t((m_achPage + d + kAchPages) % kAchPages);
    else if (e.button == B::Start) m_overlay = Overlay::None;
    else if (e.button == B::Circle || (e.button == B::Cross && m_ofocus == 1)) {
        if (m_fromRun) openOptions(true, kOptAchievements); else m_overlay = Overlay::None;
    }
}
// As the Collection's and Challenges' overlays: a page of rows, each the trophy (dark until earned), the name and its
// description (en-us.lua gives every one, none hidden), and icons.png's check mark once earned.
void MainScene::drawAchievements() {
    frame(4, 4, 312, 232);
    label(160, 9, kAchievementsTitle, kText, 2, true);
    const int got = __builtin_popcount(m_book.p.achievements);
    label(160, 24, m_book.p.allUnlocked ? k_achievements_disabled : fmt("%d/%d", got, prof::kAchievements), kInactive, 1);
    for (int r = 0; r < kAchRows; r++) {
        const int a = m_achPage * kAchRows + r, y = 35 + 20 * r;
        if (a >= prof::kAchievements) break;
        const bool on = m_book.earned(a);
        roundRect(10, y, 300, 18, kUiBlack);
        icon(kTrophy, 12, y + 1, 16, grey(on ? 0x80 : 0x28));
        text(32, y + 1, kAchievementNames[a], on ? kText : kInactive, 1);
        text(32, y + 10, kAchievementTexts[a], on ? kJokerGrey : kInactive, 1);
        if (on) icon(kCheck, 292, y + 1, 16);
    }
    button(110, 197, 100, 13, fmt("<  %s %d/%d  >", k_page, m_achPage + 1, kAchPages), kRed, m_ofocus == 0);
    backButton(10, 214, 300, m_ofocus == 1);
}
// docs/challenges-menu.md 5: the starting cards, the three tabs and PLAY, x 120..310.
void MainScene::drawChallenge(const ChallengeDef& c) {
    // The i-th of n things of w px, centred in the room from x: 4 px apart, or overlapping to fit.
    auto spread = [](int i, int n, int x, int room, int w) {
        const int fits = n > 1 ? (room - w) / (n - 1) : 0, step = fits < w + 4 ? fits : w + 4;
        return x + (room - w - (n - 1) * step) / 2 + i * step;
    };
    static constexpr const char* kGroups[3] = {k_jokers_cap, k_cap_consumables, k_vouchers_cap};
    for (int g = 0; g < 3; g++) {
        const int x = g ? 156 + 52 * g : 120, w = g ? 50 : 86, most = g ? 2 : 5;
        roundRect(x, 11, w, 45, kUiBlack);
        label(x + w / 2, 13, kGroups[g], kText, 1);
        auto has = [&](int i) { return g == 0 ? c.jokers[i] != 255 : g == 1 ? c.items[i] != 0 : c.vouchers[i] >= 0; };
        int n = 0;
        while (n < most && has(n)) n++;
        for (int i = 0; i < n; i++) {
            const int cx = spread(i, n, x + 2, w - 4, 24);
            if (g == 1) itemArt(prof::Kind(c.items[i] >> 5), c.items[i] & 31, cx, 22, 24, 32);
            else if (g == 2) itemArt(prof::kVoucher, c.vouchers[i], cx, 22, 24, 32);
            else {
                const int f = c.jokerFlags[i];
                art(kJokerArt + c.jokers[i], cx, 22, 24, 32, grey(0x80), {uint8_t(f & 7), false, uint16_t(i), 0, false, uint8_t(f >> 3 & 1)});
                if (f & 16) roundRect(cx - 4, 45, 32, 10, kOrange), label(cx + 12, 46, kPinnedName, kText, 1);
            }
        }
    }
    static constexpr const char* kTabs[3] = {b_rules, b_restrictions, b_deck};
    tabs(kTabs, 3, m_otab, 66, -1, 215, false, m_ofocus == kChTabs);
    // A column: its title on a strip, and the box under it.
    auto column = [&](int x, int w, const char* title, psyqo::Color head, psyqo::Color body) {
        roundRect(x, 83, w, 11, head), label(x + w / 2, 84, title, kText, 1);
        roundRect(x, 95, w, 91, body);
    };
    if (m_otab == 0) {
        column(120, 104, k_custom_rules, kBlue, kText), column(226, 84, k_game_modifiers, kBlue, kText);
        int y = 99;
        for (auto [rule, v] : c.rules) {
            if (rule == 255) continue;
            char value[8];
            snprintf(value, sizeof(value), "%d", v);
            y += 7 * wrapped(172, y, 98, fmt(kChRuleTexts[rule], rule != run::kNoRewardSpecific ? value : kChBlindWords[v]), kPanel, true, false) + 5;
        }
        if (y == 99) wrapped(172, 137, 98, kChNone, kInactive, true, false);
        static constexpr uint8_t kNormal[6] = {run::kHandsPerRound, run::kDiscardsPerRound, run::kHandSize, run::START_joker_slots, run::START_consumable_slots, run::START_dollars};
        y = 99;
        for (int changed = 1; changed >= 0; changed--) {
            for (int m = 0; m < 6; m++) {
                int v = -1;
                for (auto [mod, value] : c.mods) if (mod == m) v = value;
                if ((v >= 0) == changed) wrapped(268, y, 82, fmt(kChModTexts[m], v < 0 ? kNormal[m] : v), changed ? kPanel : kInactive, true, false), y += 11;
            }
            if (changed && y > 99) rect(238, y, 60, 1, kGrey), y += 5;
        }
    } else if (m_otab == 1) {
        static constexpr struct { const char* title; uint8_t x, w; } kCols[3] = {{k_banned_cards, 120, 102}, {k_banned_tags, 224, 48}, {k_other, 18, 36}};
        for (int g = 0; g < 3; g++) {
            const int x = g == 2 ? 274 : kCols[g].x, w = kCols[g].w;
            column(x, w, kCols[g].title, kRed, kUiBlack);
            auto group = [](int set) { return set == run::kBanTag ? 1 : set == run::kBanBlind ? 2 : 0; };
            int n = 0, i = 0;
            for (int k = 0; k < c.bans; k++) n += group(kChallengeBans[c.banAt + k] >> 8) == g;
            if (!n) label(x + w / 2, 137, k_none, kInactive, 1);
            const int per = g == 0 ? 6 : g == 1 ? 2 : 1, tw = g == 0 ? 20 : g == 1 ? 18 : 26, th = g == 0 ? 27 : tw, rows = (n + per - 1) / per;
            const int pitch = th + 2, y0 = 95 + (91 - rows * pitch + 2) / 2;
            for (int k = 0; k < c.bans; k++) {
                const int ban = kChallengeBans[c.banAt + k], set = ban >> 8, id = ban & 255;
                if (group(set) != g) continue;
                const int row = i / per, in = row < rows - 1 ? per : n - row * per, y = y0 + row * pitch, tx = spread(i++ % per, in, x + 2, w - 4, tw);
art(set == int(run::Set::Joker) ? kJokerArt + id : set == run::kBanPack ? kBoosterArt + (id < 3 ? 8 * id : 4 * id + 12) : set == run::kBanTag ? kTagArt + id
                    : set == run::kBanBlind ? kChipArt + id * kChipFrames : set == int(run::Set::Voucher) ? kVoucherArt + id : itemArt(run::Set(set), id), tx, y, tw, th);
            }
        }
    } else {
        constexpr run::Suit kSuits[4] = {run::kSpades, run::kHearts, run::kClubs, run::kDiamonds};
        const int n = __builtin_popcount(c.ranks) + 3 * (c.deck & 1);
        roundRect(120, 83, 190, 103, kUiBlack);
        for (int s = 0; s < 4; s++)
            for (int r = 12, i = 0; r >= 0; r--)
                for (int copies = c.ranks >> r & 1 ? 1 + run::challengeFace(c, r) : 0; copies > 0; copies--)
                    runCard(run::challengeCard(c, kSuits[s] * 13 + r), spread(i++, n, 122, 186, 18) + 9, 96 + 25 * s, 18, 24, 0, grey(0x80), {});
    }
    button(120, 190, 190, 16, b_play_cap, kBlue, m_ofocus == kChPlay, 2);
}

void MainScene::onOverlayEvent(const Pad::Event& e) {
    using B = Pad::Button;
    if (m_overlay == Overlay::Challenges) return onChallengesEvent(e);
    if (m_overlay == Overlay::Achievements) return onAchievementsEvent(e);
    if (m_overlay == Overlay::DeckView) {  // one tab or two; Back is the only button
        if (e.button == B::L1 || e.button == B::R1) m_otab ^= m_dvRemaining;
        else if (e.button == B::Circle || e.button == B::R2 || e.button == B::Cross || e.button == B::Start) m_overlay = Overlay::None;
        return;
    }
    int n;
    const Opt* items = optionsItems(n);
    const int count = m_overlay == Overlay::Options ? n : m_overlay == Overlay::Settings ? 4 : m_overlay == Overlay::Customize ? 4 : m_overlay == Overlay::Stats ? 2 : 1;  // Back is last
    if (e.button == B::Start) { m_overlay = Overlay::None; return; }  // as Esc: the whole overlay at once
    if (m_overlay == Overlay::Credits) {  // L1 / R1 the tabs, Left / Right the collab (option cycle), Up / Down scroll
        constexpr int n = sizeof kCreditTabs / sizeof *kCreditTabs;
        const CreditTab& t = kCreditTabs[m_otab];
        if (e.button == B::L1 || e.button == B::R1) { m_otab = int8_t((m_otab + (e.button == B::R1 ? 1 : n - 1)) % n), m_cpage = 0, m_cscroll = 0; return; }
        if ((e.button == B::Left || e.button == B::Right) && t.count > 1) { m_cpage = uint8_t((m_cpage + (e.button == B::Right ? 1 : t.count - 1)) % t.count), m_cscroll = 0; return; }
        if (e.button == B::Up || e.button == B::Down) {
            const CreditPage& pg = t.pages[m_cpage];
            const int most = pg.h - (kCreditBottom - creditTop(pg)), to = m_cscroll + (e.button == B::Down ? 27 : -27);
            m_cscroll = int16_t(to > most ? (most > 0 ? most : 0) : to < 0 ? 0 : to);
            return;
        }
    }
    if (e.button == B::Up) m_ofocus = int8_t((m_ofocus + count - 1) % count);
    if (e.button == B::Down) m_ofocus = int8_t((m_ofocus + 1) % count);
    if (m_overlay == Overlay::Settings && (e.button == B::L1 || e.button == B::R1)) { m_audioTab = !m_audioTab, m_ofocus = 0; return; }
    if (m_overlay == Overlay::Settings && m_audioTab && m_ofocus < 3) {
        uint8_t& v = m_book.p.volume[m_ofocus];
        const int to = v + (e.button == B::Right ? 5 : e.button == B::Left ? -5 : 0);
        if (to != v && to >= 0 && to <= 100) v = uint8_t(to), m_volumeMoved = true;
        if (e.button != B::Circle) return;
    }
    if (m_overlay == Overlay::Settings && !m_audioTab && m_ofocus == 0 && (e.button == B::Left || e.button == B::Right)) {  // option_cycle: wraps both ways
        m_book.p.gameSpeed = uint8_t((m_book.p.gameSpeed + (e.button == B::Right ? 1 : 3)) % 4), m_book.dirty = true, m_speedAt = m_real;
        return;
    }
    if (m_overlay == Overlay::Customize) {  // rows: the suit tabs, the art, b_high_contrast_cards, b_back (create_UIBox_customize_deck)
        const bool right = e.button == B::Right || e.button == B::R1;
        // The tabs have no_shoulders: Left / Right on their row (focus type 'tab', which wraps)
        if (m_ofocus == 0 && (e.button == B::Left || e.button == B::Right)) { m_otab = int8_t((m_otab + (right ? 1 : 3)) % 4); return; }
        // The art's cycle has cycle_shoulders: L1 / R1 from any row, Left / Right on its own (controller.lua:1302). change_collab: at once
        if (e.button == B::L1 || e.button == B::R1 || (m_ofocus == 1 && (e.button == B::Left || e.button == B::Right))) {
            uint8_t& n = m_book.p.skin[customSuit()];
            n = uint8_t((n + (right ? 1 : kSkins - 1)) % kSkins), m_book.dirty = true, m_clutDirty = true;
            return;
        }
    }
    if (m_overlay == Overlay::CardStats && (e.button == B::L1 || e.button == B::R1)) m_otab = int8_t((m_otab + (e.button == B::R1 ? 1 : 5)) % 6);
    if (e.button == B::Circle || (e.button == B::Cross && m_ofocus == count - 1)) {  // back_func
        switch (m_overlay) {
            case Overlay::Options: m_overlay = Overlay::None; break;
            case Overlay::CardStats: m_overlay = Overlay::Stats, m_ofocus = 0; break;
            case Overlay::Settings: openOptions(m_fromRun, kOptSettings); break;
            case Overlay::Stats: openOptions(m_fromRun, kOptStats); break;
            case Overlay::Customize: openOptions(m_fromRun, kOptCustomize); break;
            default: openOptions(m_fromRun, kOptCredits); break;
        }
        return;
    }
    if (e.button != B::Cross) return;
    if (((m_overlay == Overlay::Settings && !m_audioTab && m_ofocus == 1) || (m_overlay == Overlay::Customize && m_ofocus == 2))) m_book.p.highContrast = !m_book.p.highContrast, m_book.dirty = true, m_clutDirty = true;  // toggle_button
    if (m_overlay == Overlay::Settings && !m_audioTab && m_ofocus == 2) m_book.p.allUnlocked = !m_book.p.allUnlocked, m_book.dirty = true;
    if (m_overlay == Overlay::Stats) m_overlay = Overlay::CardStats, m_ofocus = 0, m_otab = 0;
    if (m_overlay != Overlay::Options) return;
    switch (items[m_ofocus]) {
        case kOptSettings: m_overlay = Overlay::Settings, m_ofocus = 0, m_audioTab = false; break;
        case kOptStats: m_overlay = Overlay::Stats, m_ofocus = 0; break;
        case kOptCustomize: m_overlay = Overlay::Customize, m_ofocus = 0, m_otab = 0; break;
        case kOptAchievements: openAchievements(true); break;
        case kOptCredits: m_overlay = Overlay::Credits, m_ofocus = 0, m_otab = 0, m_cpage = 0, m_cscroll = 0; break;
        case kOptNewRun: m_overlay = Overlay::None, m_book.abandoned(m_run), openSetup(); break;  // setup_run
        case kOptMainMenu: m_overlay = Overlay::None, wipe(&MainScene::toMenu); break;
        case kOptCollection:  // its Back comes here again (back_func = 'options' in a run)
            m_collectionReturn = {m_screen, int16_t(m_row), int16_t(m_at), true};
            m_overlay = Overlay::None, m_screen = Screen::Collection, m_row = m_at = 0, m_tab = -1;
            break;
        default: break;
    }
}

// UIBox_button{shadow = true}: a rounded box over its darker drop, a white label; focus as hover (box()).
void MainScene::button(int x, int y, int w, int h, const char* l, psyqo::Color c, bool focused, int scale) {
    box(x, y, w, h, c, focused);
    if (scale == 1) label(x + w / 2, y + (h - 8) / 2, l, kText, 1);
    else label(x + w / 2, y + (h - 5 * scale) / 2, l, kText, scale, true);
}
// create_UIBox_generic_options' Back: orange, scale 2 bold. Its button pip is left out on purpose (the user's call).
void MainScene::backButton(int x, int y, int w, bool focused) { button(x, y, w, 16, b_back, kOrange, focused, 2); }
// create_tabs: red tabs at least 40 x 13, 2 px apart, centred on x 160; the chosen one has the triangle over it, and with
// two or more the L1 / R1 pips sit outside the row. off: a tab that can't be chosen (grey).
void MainScene::tabs(const char* const* names, int n, int chosen, int y, int off, int cx, bool pips, bool focused) {
    int sc = 2, sum;
    for (;; sc--) {
        sum = -2;
        for (int i = 0; i < n; i++) sum += (textW(names[i], sc, true) + 10 > 40 ? textW(names[i], sc, true) + 10 : 40) + 2;
        if (sum <= 280 || sc == 1) break;
    }
    int x = cx - sum / 2;
    if (n > 1 && pips) pip(Pad::Button::L1, x - 11, y + 6), pip(Pad::Button::R1, x + sum + 11, y + 6);
    for (int i = 0; i < n; i++) {
        const int w = textW(names[i], sc, true) + 10 > 40 ? textW(names[i], sc, true) + 10 : 40;
        box(x, y, w, 13, i == off ? kBgInactive : kRed, focused && i == chosen);
        label(x + w / 2, y + (sc == 2 ? 2 : 4), names[i], kText, sc, true);
        if (i == chosen) triangle(x + w / 2, y - 5);
        x += w + 2;
    }
}

void MainScene::drawOverlay() {
    switch (m_overlay) {
        case Overlay::None: return;
        case Overlay::Options: drawOptions(); break;
        case Overlay::DeckView: drawDeckView(); break;
        case Overlay::Settings: drawSettings(); break;
        case Overlay::Customize: drawCustomize(); break;
        case Overlay::Credits: drawCredits(); break;
        case Overlay::Stats: drawStats(); break;
        case Overlay::CardStats: drawCardStats(); break;
        case Overlay::Challenges: drawChallenges(); break;
        case Overlay::Achievements: drawAchievements(); break;
    }
}

void MainScene::drawOptions() {
    int n;
    const Opt* items = optionsItems(n);
    static constexpr const char* kNames[] = {b_settings, b_new_run, b_main_menu, b_stats, b_collection, b_customize_deck, b_credits, kAchievementsTitle};
    const bool seed = m_fromRun && m_run.seeded && m_runCode.count;  // the seed under Settings; not focusable, no Copy
    // create_UIBox_options: no title; UIBox_button{minw = 5} at scale 0.5 each, 22 px apart
    const int rows = n - 1 + seed, h = 8 + rows * 22 + 2 + 16 + 6, y0 = (240 - h) / 2;
    frame(72, y0, 176, h);
    int y = y0 + 8;
    for (int i = 0; i < n - 1; i++, y += 22) {  // the red buttons narrower than Back (about 0.73)
        button(96, y, 128, 18, kNames[items[i]], kRed, i == m_ofocus, 2);
        if (items[i] == kOptSettings && seed) {  // k_seed then the code in a small red box; b_copy stays out
            y += 22;
            char code[9];
            seedcode::toSeed(m_runCode, code);
            const int w = textW(code, 1) + 8 > 29 ? textW(code, 1) + 8 : 29, tw = textW(k_seed, 1) + 6 + w, x = 160 - tw / 2;
            text(x, y + 6, fmt("%s:", k_seed), kText, 1);
            roundRect(x + tw - w, y + 4, w, 10, kRed), label(x + tw - w / 2, y + 6, code, kText, 1);
        }
    }
    backButton(78, y + 2, 164, m_ofocus == n - 1);
}

// G.UIDEF.credits: its tabs, each a list from tools/credits.py in a black panel, scrolled with Up / Down; Collabs pages
// through its collabs with an option cycle (viewed_collab_option) over the list.
void MainScene::drawCredits() {
    static constexpr psyqo::Color kCreditColour[7] = {kText, kBlue, rgb(gc::GOLD), rgb(gc::FILTER), kRed, kLuaGreen, kOrange};
    constexpr int n = sizeof kCreditTabs / sizeof *kCreditTabs;
    frame(6, 4, 308, 230);
    const char* names[n];
    for (int i = 0; i < n; i++) names[i] = kCreditTabs[i].name;
    tabs(names, n, m_otab, 12);
    const CreditTab& t = kCreditTabs[m_otab];
    const CreditPage& pg = t.pages[m_cpage];
    const int top = creditTop(pg), view = kCreditBottom - top;
    if (pg.title) {  // create_option_cycle{colour RED, w 4}: < name >, then which of how many
        cycle(70, 32, 180, 16, true, false);
        label(160, 35, pg.title, kText, 1);
        label(160, 45, fmt("%d/%d", m_cpage + 1, t.count), kInactive, 1);
    }
    roundRect(12, top - 3, 296, view + 6, kUiBlack);
    for (int i = 0; i < t.headN + pg.n; i++) {  // the tab's head, then the page's own; only what is wholly inside the panel: no clipping
        const CreditPiece& p = i < t.headN ? t.head[i] : pg.p[i - t.headN];
        const int y = top + p.y - m_cscroll;
        if (y < top || y + (p.c < 0 ? 1 : 7 * p.sc) > kCreditBottom) continue;
        if (p.c < 0) rect(14, y, 292, 1, kJokerGrey);
        else text(14 + p.x, y, p.s, kCreditColour[p.c], p.sc);
    }
    if (pg.h > view) {  // a scroll bar: where the view is in the list
        rect(307, top, 1, view, kGrey);
        rect(306, top + view * m_cscroll / pg.h, 3, view * view / pg.h, kJokerGrey);
    }
    backButton(12, 212, 296, true);
}

// create_UIBox_customize_deck: a tab a suit with its K, Q and J, the art's option cycle, and b_high_contrast_cards (the same
// setting as in Settings). The faces are drawn at full size, not shrunk to the original's 1.2 cards.
void MainScene::drawCustomize() {
    static constexpr const char* kSuitTabs[4] = {kSuitNames[run::kSpades], kSuitNames[run::kHearts], kSuitNames[run::kClubs], kSuitNames[run::kDiamonds]};
    const int s = customSuit(), n = m_book.p.skin[s];
    frame(36, 6, 248, 228);
    tabs(kSuitTabs, 4, m_otab, 18, -1, 160, false, m_ofocus == 0);  // no_shoulders: no L1 / R1 pips on them
    roundRect(42, 36, 236, 103, kUiBlack);
    for (int i = 0; i < 3; i++) {
        const int x = 47 + i * 78;
        if (skinOf(s)) sprite(0, (2 - i) * kCardW, 0, kCardW, kCardH, x, 40, kCardW, kCardH);
        else card(s * 13 + 11 - i, x, 40);
    }
    cycle(66, 145, 188, 22, true, m_ofocus == 1);
    pip(Pad::Button::L1, 55, 156), pip(Pad::Button::R1, 265, 156);  // cycle_shoulders (UI_definitions.lua:2025)
    const int sc = textW(kSkinNames[s][n], 2, true) <= 154 ? 2 : 1;
    label(160, sc == 2 ? 147 : 150, kSkinNames[s][n], kText, sc, sc == 2);
    for (int i = 0; i < kSkins; i++) rect(160 - 13 + i * 4, 162, 2, 2, i == n ? kText : kInactive);  // pip_i
    toggle(178, b_high_contrast_cards, m_book.p.highContrast, m_ofocus == 2);
    backButton(42, 210, 236, m_ofocus == 3);
}

// create_UIBox_settings with only its Game tab : b_set_gamespeed, b_high_contrast_cards, and the port's b_unlock_all.
void MainScene::drawSettings() {
    frame(40, 30, 240, 180);
    static constexpr const char* kTab[2] = {b_set_game, b_set_audio};
    tabs(kTab, 2, m_audioTab, 40);
    if (m_audioTab) {
        static constexpr const char* kNames[3] = {b_set_master_vol, b_set_music_vol, b_set_game_vol};
        for (int i = 0; i < 3; i++) {  // create_slider: the label, the bar, the number
            const int y = 72 + 36 * i, v = m_book.p.volume[i];
            label(160, y, kNames[i], kText, 1);
            box(98, y + 11, 104, 14, kUiBlack, m_ofocus == i);
            if (v) roundRect(100, y + 13, v < 4 ? 4 : v, 10, kRed);
            text(210, y + 12, fmt("%d", v), kText, 2);
        }
        backButton(45, 186, 230, m_ofocus == 3);
        return;
    }
    // create_option_cycle{scale 0.8}: the label, then [<] [value + pips] [>], 2 px apart (padding 0.1)
    const int cy = 82, gx = 160 - 28;
    label(160, cy, b_set_gamespeed, kText, 2);
    const int by = cy + 13;
    for (int a = 0; a < 2; a++) {  // the arrows: shadow = true, a 1 px darker drop
        const int ax = a ? gx + 46 : gx;
        roundRect(ax, by + 1, 10, 20, darken(kRed));
        roundRect(ax, by, 10, 20, kRed);
        text(ax + 2, by + 4, a ? ">" : "<", kText, 2);
    }
    box(gx + 12, by, 32, 20, kRed, m_ofocus == 0);  // cycle_main: minw 2.5 x 0.8 = 32 px, emboss 0.1; focus on it alone
    static constexpr const char* kSpeeds[4] = {"0.5", "1", "2", "4"};
    dynaText(160, by + 2, kSpeeds[m_book.p.gameSpeed & 3], kText, m_speedAt, 1, 2, CRT, true, true);  // the run is paused under it: real time
    for (int i = 0; i < 4; i++) rect(160 - 7 + i * 4, by + 15, 2, 2, i == m_book.p.gameSpeed ? kText : kBlack);  // pip_i
    toggle(132, b_high_contrast_cards, m_book.p.highContrast, m_ofocus == 1);
    toggle(152, b_unlock_all, m_book.p.allUnlocked, m_ofocus == 2);  // port-only: Unlock All lives here
    if (m_book.p.allUnlocked) label(160, 172, k_achievements_disabled, kText, 1);  // the profile screen's line (UI_definitions.lua:5429)
    backButton(45, 186, 230, m_ofocus == 3);
}
// create_toggle{w 3, label_scale 0.4}: the label right-aligned in a column at least 48 px wide, then the box in a black square.
// at: the box's x (else the whole is centred on 160); sc: the label's scale.
void MainScene::toggle(int y, const char* l, bool on, bool focused, int at, int sc) {
    const int lw = textW(l, sc) > 48 ? textW(l, sc) : 48, w = lw + 3 + 14, x = at < 0 ? 160 - w / 2 : at - 3 - lw, bx = x + lw + 3;
    if (focused) roundRect(bx - 1, y - 2, 16, 16, mixColour(kText, kRed, 51));
    text(x + lw - textW(l, sc), y + (sc == 2 ? 1 : 3), l, kText, sc);
    roundRect(bx, y - 1, 14, 14, kBlack);  // the outer G.C.BLACK column
    roundRect(bx + 1, y, 12, 12, kText);   // outline_colour = WHITE, rounded
    roundRect(bx + 3, y + 2, 8, 8, on ? kRed : kBlack);
    // shortcut: drawn tick, not icons.png (1,0); extract it if icons.png gets into VRAM
    if (on) for (int i = 0; i < 6; i++) { const int px = bx + 4 + i, py = i < 2 ? y + 6 + i : y + 8 - (i - 1); rect(px, py, 2, 2, kText); }
}

void MainScene::drawStats() {
    const prof::Profile& p = m_book.p;
    frame(6, 4, 308, 230);
    // Two runs centred on cx: a in ca, then b in cb.
    auto pair = [&](int cx, int y, const char* a, psyqo::Color ca, const char* b, psyqo::Color cb) {
        char first[48];
        int i = 0;
        for (; a[i] && i < 47; i++) first[i] = a[i];
        first[i] = 0;  // fmt's buffer is shared: a may be in it
        const int wa = textW(first, 1) + 1, x = cx - (wa + textW(b, 1)) / 2;
        text(x, y, first, ca, 1), text(x + wa, y, b, cb, 1);
    };
    // Left: create_UIBox_high_scores_row, one box each
    int most = 0;
    for (int h = 1; h < run::kHandTypes; h++) if (p.handUsage[h] > p.handUsage[most]) most = h;  // ties: the first in hand order
    static constexpr const char* kRows[6] = {hs_hand, hs_furthest_round, hs_furthest_ante, hs_poker_hand, hs_most_money, hs_win_streak};
    for (int i = 0; i < 6; i++) {  // create_UIBox_high_scores_row: one horizontal box, the label left, the value in BLACK right
        const int x = 12, y = 30 + 21 * i;
        roundRect(x, y, 146, 18, kStatRow);
        label(x + 34, y + 7, kRows[i], kText, 1);
        roundRect(x + 68, y + 2, 76, 14, kUiBlack);
        const int vx = x + 106, vy = y + 4;
        auto val = [&](const char* v, psyqo::Color c) { const bool b2 = textW(v, 2, true) <= 72; label(vx, b2 ? vy : vy + 3, v, c, b2 ? 2 : 1, true); };
        switch (i) {
            case 0: val(num(p.bestHand), kRed); break;  // shortcut: no chip icon in front; add it once ui_assets is in VRAM
            case 1: val(fmt("%d", int(p.bestRound)), kImportant); break;
            case 2: val(fmt("%d", int(p.bestAnte)), kImportant); break;
            case 3: {
                char tail[16];
                snprintf(tail, sizeof(tail), " (%d)", int(p.handUsage[most]));
                pair(vx, vy + 3, p.handUsage[most] ? kHandNames[most] : k_none, kText, tail, kJokerGrey);
                break;
            }
            case 4: val(fmt("$%d", int(p.mostMoney)), kMoney); break;
            default: {
                char tail[16];
                snprintf(tail, sizeof(tail), " (%d)", int(p.currentStreak));
                pair(vx, vy + 3, fmt("%d", int(p.winStreak)), kText, tail, kJokerGrey);
            }
        }
    }
    // Right: create_progress_box, in a BLACK box
    int found = 0, stickers = 0, stakes = 0;
    for (int k = 0; k < prof::kKinds; k++) found += m_book.count(prof::Kind(k));
    for (int i = 0; i < 150; i++) stickers += p.jokerWin[i];
    for (int d = 0; d < 15; d++) { int top = 0; for (int s = 0; s < 8; s++) if (p.deckWins[d] >> s & 1) top = s + 1; stakes += top; }  // get_deck_win_stake
    struct Prog { const char* name; int tally, of; } prog[4] = {
        {hs_collection, found, prof::kItems}, {b_challenges, __builtin_popcount(m_book.p.challengesDone), kChallengeCount},
        {k_joker_stickers, stickers, 150 * 8}, {k_deck_stake_wins, stakes, 15 * 8}};
    const psyqo::Color fill = rgb(p.allUnlocked ? tint::mix(gc::RED, gc::BLACK, .5, false) : tint::mix(gc::BLUE, gc::BLACK, .5));
    auto bar = [&](int x, int y, int w, int h, int r, const char* tail) {  // r: the ratio in 1/10000
        roundRect(x, y, w, h, kUiBlack);
        if (const int fw = w * r / 10000; fw >= 4) roundRect(x, y, fw, h, fill); else if (fw) rect(x + 1, y + 1, fw, h - 2, fill);  // a sliver: square
        char pct[8];
        snprintf(pct, sizeof(pct), "%d%%", (r + 1) / 100);  // rounded down, as the original shows it
        const int pw = textW(pct, 2, true) + 1, cx = x + w / 2 - (pw + textW(tail, 1)) / 2;
        text(cx, y + (h - 10) / 2, pct, kText, 2, CRT, true), text(cx + pw, y + (h - 5) / 2 + 1, tail, kJokerGrey, 1);
    };
    int sum = 0;
    for (const Prog& g : prog) sum += g.tally * 10000 / g.of;
    roundRect(164, 30, 144, 108, kUiBlack);
    label(195, 36, k_progress, kText, 1);
    bar(224, 33, 80, 12, sum / 4, "");
    for (int i = 0; i < 4; i++) {
        const int y = 50 + 22 * i;
        char tail[20];
        snprintf(tail, sizeof(tail), " (%d/%d)", prog[i].tally, prog[i].of);
        roundRect(166, y, 140, 19, kStatRow);
        wrapped(194, y + (textW(prog[i].name, 1) > 52 ? 3 : 7), 54, prog[i].name, kText);
        bar(222, y + 2, 82, 15, prog[i].tally * 10000 / prog[i].of, tail);
    }
    button(166, 144, 140, 18, k_card_stats, kRed, m_ofocus == 0, 2);
    backButton(13, 210, 294, m_ofocus == 1);
}

// G.UIDEF.deck_info / view_deck: the deck's text, the Base Cards tallies, the rank column, a row of cards a suit. Remaining greys
// what isn't in the draw pile, except a card drawn face down (wheel_flipped, our faceDown: kept in the discard pile too).
// shortcut: a Tarot used on a face-down card and Cryptid/DNA copies of one don't follow wheel_flipped's lifetime exactly; that
// needs a saved flag of its own (no spare bit but Card::spare, which marks a free id). Upgrade if those cases matter.
void MainScene::drawDeckView() {
    const bool rem = m_dvRemaining && m_otab == 0;
    bool inPile[run::kMaxCards] = {};
    for (int i = 0; i < m_run.deckLeft; i++) inPile[m_run.pile[i]] = true;
    uint8_t row[4][run::kMaxCards], count[4] = {};
    int rank[15] = {}, modRank[15] = {}, suit[4] = {}, modSuit[4] = {}, ace = 0, modAce = 0, face = 0, modFace = 0, num = 0, modNum = 0, flipped = 0;
    for (int id = 0; id < m_run.idsUsed; id++) {
        const run::Card& c = m_run.cards[id];
        if (c.gone) continue;
        uint8_t* r = row[c.suit];
        int k = count[c.suit]++;  // table.sort by get_nominal('suit'): rank down, Stone cards last, then the newest first
        auto before = [&](const run::Card& a, const run::Card& b) {
            return a.isStone() != b.isStone() ? b.isStone() : a.rank != b.rank ? a.rank > b.rank : a.age > b.age; };
        for (; k > 0 && before(c, m_run.cards[r[k - 1]]); k--) r[k] = r[k - 1];
        r[k] = uint8_t(id);
        if (c.isStone() || (rem && !inPile[id] && !c.faceDown)) continue;
        flipped += rem && c.faceDown;
        const bool on = !c.debuffed;
        suit[c.suit]++;
        for (int s = 0; s < 4; s++) modSuit[s] += c.isSuit(run::Suit(s), run::SuitCheck::Normal, m_run.owned);
        face += c.rank >= 11 && c.rank <= 13, modFace += c.isFace(m_run.owned);
        if (c.rank <= 10) num++, modNum += on;
        if (c.rank == 14) ace++, modAce += on;
        rank[c.rank]++, modRank[c.rank] += on;
    }
    const bool modded = face != modFace || modSuit[0] != suit[0] || modSuit[1] != suit[1] || modSuit[2] != suit[2] || modSuit[3] != suit[3];
    const psyqo::Color flipC = flipped ? rgb(tint::mix(gc::FILTER, 0xffffff, .7)) : kText, blueC = rgb(gc::BLUE);
    const bool second = m_real / 90 & 1;  // DynaText's two strings take turns (real time: the run is paused)
    auto value = [&](int cx, int y, int a, int b) { label(cx, y, fmt("%d", second && a != b ? b : a), second && a != b ? blueC : flipC, 1); };

    frame(6, 4, 308, 230);
    const char* names[2] = {b_remaining, b_full_deck};
    tabs(m_dvRemaining ? names : names + 1, m_dvRemaining ? 2 : 1, m_dvRemaining ? m_otab : 0, 14);
    // Left: the deck, then Base Cards
    roundRect(8, 30, 128, 168, kUiBlack);
    const Entry& deck = kDecks[m_deck];
    roundRect(11, 33, 104, 54, kPanel);
    label(63, 36, deck.name, kText, 1);
    description(deck, 14, 46, 98, false, 1);
    roundRect(11, 90, 104, 105, kJokerGrey), roundRect(12, 91, 102, 103, kUiBlack);
    if (modded) label(63, 94, fmt("%s %s", k_base_cards, k_effective), kRed, 1);  // shortcut: "Effective" in red, not its own blue
    else label(63, 94, k_base_cards, kRed, 1);
    auto tally = [&](int cx, int y, int s, const char* t, int a, int b) {
        roundRect(cx - 6, y, 12, 11, kJokerGrey);
        if (t) text(cx - textW(t, 1) / 2, y + 2, t, kUiBlack, 1, false); else glyph(cx - 3, y + 2, s, suitRow(s, false));  // dark on light grey: no shadow
        value(cx, y + 13, a, b);
    };
    tally(33, 104, 0, "A", ace, modAce), tally(63, 104, 0, "J", face, modFace), tally(93, 104, 0, "#", num, modNum);
    tally(48, 132, run::kSpades, nullptr, suit[run::kSpades], modSuit[run::kSpades]), tally(78, 132, run::kHearts, nullptr, suit[run::kHearts], modSuit[run::kHearts]);
    tally(48, 160, run::kClubs, nullptr, suit[run::kClubs], modSuit[run::kClubs]), tally(78, 160, run::kDiamonds, nullptr, suit[run::kDiamonds], modSuit[run::kDiamonds]);
    static constexpr const char* kRank[15] = {"", "", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A"};
    for (int r = 14; r >= 2; r--) {  // the rank column, A to 2
        const int y = 33 + (14 - r) * 12 + (14 - r) / 2;
        roundRect(117, y, 11, 10, kPanel);
        label(123, y + 2, kRank[r], kJokerGrey, 1);
        value(132, y + 2, rank[r], modRank[r]);
    }
    // Right: a row a suit that has cards, Spades Hearts Clubs Diamonds
    roundRect(139, 30, 173, 168, kUiBlack);
    constexpr run::Suit kRows[4] = {run::kSpades, run::kHearts, run::kClubs, run::kDiamonds};
    int rows = 0;
    for (run::Suit s : kRows) rows += count[s] > 0;
    constexpr int kW = 24, kH = 32, kRowH = 40, kSpan = 165;
    int y = 30 + (168 - rows * kRowH) / 2 + (kRowH - kH) / 2;
    for (run::Suit s : kRows) {
        const int n = count[s];
        if (!n) continue;
        const int step = n > 1 && (kSpan - kW) / (n - 1) < kW + 1 ? (kSpan - kW) / (n - 1) : kW + 1;
        const int x0 = 143 + (kSpan - kW - step * (n - 1)) / 2;
        for (int i = 0; i < n; i++) {
            run::Card c = m_run.cards[row[s][i]];
            const bool greyed = rem && !inPile[row[s][i]] && !c.faceDown;
            c.faceDown = false;  // copy_card: the copy shows its face
            Fx f = fx(c);
            f.still = true, f.high = 0;
            runCard(c, x0 + step * i + kW / 2, y + kH / 2, kW, kH, 0, greyed ? grey(0x38) : cardTint(c), f);
        }
        y += kRowH;
    }
    // The notes under it (minh 0.8): the blue second values, then the face-down cards
    int ny = 200;
    if (modded) roundRect(20, ny, 7, 7, rgb(tint::mix(gc::BLUE, 0xffffff, .7))), text(30, ny, ph_deck_preview_effective, kText, 1), ny += 7;
    if (flipped) {
        roundRect(20, ny, 7, 7, flipC);
        char n[8];
        snprintf(n, sizeof(n), "%d", flipped);  // fmt's buffer can't hold both
        text(30, ny, fmt(flipped == 1 ? v_deck_preview_wheel_singular : v_deck_preview_wheel_plural, n), kText, 1);
    }
    backButton(10, 214, 300, true);
}

void MainScene::drawCardStats() {
    const prof::Profile& p = m_book.p;
    frame(6, 4, 308, 230);
    // usage_tabs: the tabs over one index space: Jokers 0..149, consumables 150..201 (Tarot, Planet, Spectral), Vouchers 202..233
    static constexpr struct { const char* name; uint8_t first, last; const char* head; } kTabs[6] = {
        {b_stat_jokers, 0, 150, ph_stat_joker}, {b_stat_consumables, 150, 202, ph_stat_consumable}, {b_stat_tarots, 150, 172, ph_stat_consumable},
        {b_stat_planets, 172, 184, ph_stat_consumable}, {b_stat_spectrals, 184, 202, ph_stat_consumable}, {b_stat_vouchers, 202, 234, ph_stat_voucher}};
    auto entry = [&](int i, prof::Kind& k, int& id) -> int {
        if (i < 150) return k = prof::kJoker, id = i, p.jokerUsage[i];
        if (i < 202) { id = i - 150, k = id < 22 ? prof::kTarot : id < 34 ? prof::kPlanet : prof::kSpectral; const int n = p.itemUsage[id]; id -= prof::itemAt(k); return n; }
        return k = prof::kVoucher, id = i - 202, p.voucherUsage[id];
    };
    const char* names[6];
    for (int i = 0; i < 6; i++) names[i] = kTabs[i].name;
    tabs(names, 6, m_otab, 14);
    roundRect(10, 32, 300, 172, rgb(0x464f53));
    roundRect(14, 37, 5, 5, kImportant);
    text(22, 36, kTabs[m_otab].head, kText, 1);
    // The top 10 discovered cards with a count, highest first; ties in collection order (table.sort isn't stable there).
    int top[10], counts[10], shown = 0;
    for (; shown < 10; shown++) {
        int best = -1, bc = 0;
        for (int i = kTabs[m_otab].first; i < kTabs[m_otab].last; i++) {
            prof::Kind k;
            int id;
            const int c = entry(i, k, id);
            const bool after = !shown || c < counts[shown - 1] || (c == counts[shown - 1] && i > top[shown - 1]);
            if (c > bc && after && m_book.discovered(k, id)) best = i, bc = c;
        }
        if (best < 0) break;
        top[shown] = best, counts[shown] = bc;
    }
    for (int i = 0; i < 10; i++) {  // the columns, bottom-aligned: the card standing on its bar, its count over it
        const int cx = 13 + 29 * i;
        roundRect(cx + 1, 46, 27, 154, rgb(0x2c3537));  // TRANSPARENT_DARK
        if (i >= shown) {
            label(cx + 15, 183, "-", rgb(tint::lighten(gc::FILTER, .2)), 1);
            roundRect(cx + 9, 193, 12, 3, rgb(0x647679));
            continue;
        }
        prof::Kind k;
        int id;
        entry(top[i], k, id);
        constexpr uint32_t kSet[5] = {gc::SECONDARY_SET_Joker, gc::SECONDARY_SET_Tarot, gc::SECONDARY_SET_Planet, gc::SECONDARY_SET_Spectral, gc::SECONDARY_SET_Voucher};
        const int h = counts[i] * 88 / counts[0] > 3 ? counts[i] * 88 / counts[0] : 3, barTop = 196 - h;
        roundRect(cx + 9, barTop, 12, h, rgb(kSet[k]));
        label(cx + 15, barTop - 9, fmt("%d", counts[i]), rgb(tint::lighten(gc::FILTER, .2)), 1);  // FILTER mixed 0.8 with white
        itemArt(k, id, cx + 3, barTop - 44, 24, 32);
    }
    backButton(13, 210, 294, true);
}

void MainScene::drawSeed() {
    drawPanel();
    label(160, 24, "Enter a button code");
    label(160, 44, "Any buttons, up to 12. The same code always deals the same run.", kText, 1);
    for (int i = 0; i < seedcode::kMaxPresses; i++) {
        int x = 17 + i * 24;
        if (i < m_typed.count) padIcon(m_typed.button[i], x, 80, 2);
        else roundRect(x, 80, 22, 22, i == m_typed.count ? kGrey : kUiBlack);
    }
    char seed[9];
    seedcode::toSeed(m_typed, seed);
    label(160, 126, k_seed, kText, 1);
    roundRect(100, 136, 120, 24, kUiBlack);
    label(160, 142, m_typed.count ? seed : "Random", m_typed.count ? kGold : kInactive);
    label(160, 188, "Start = OK");
    label(160, 206, m_typed.count ? "Select = Erase" : "Select = Cancel");
}

// The deck cycle at y: the deck's stack, its name and text, the stake-win column (stakes: the run setup's), the dots.
void MainScene::deckCycle(int d, int y, bool focused, bool stakes) {
    const Entry& deck = kDecks[d];
    const bool locked = m_book.locked(prof::kDeck, d);
    cycle(14, y, 292, 70, true, focused);
    for (int i = 4; i >= 0; i--) smallCardRot(kBackLayer + (locked ? 16 : d), 64 - i, y + 37 - i, 40, 54, 0);  // its own back, a little bigger
    roundRect(90, y + 6, 172, 58, kPanel);
    label(176, y + 8, locked ? k_locked : deck.name, kText, 2, true);
    description(deck, 94, y + 22, 164, locked);
    for (int i = 7; stakes && i >= 0; i--) {
        // G.UIDEF.deck_stake_column: a pip per stake the deck can be played on, in the stake's colour once won with it.
        if (locked || i >= m_book.stakes(d)) continue;
        const int py = y + 9 + (7 - i) * 7;
        const psyqo::Color c = m_book.p.deckWins[d] >> i & 1 ? rgb(kStakeColours[i]) : rgb(0x9ba1a1);
        if (i == 0) rect(268, py, 9, 5, c);
        else rect(271, py + 1, 3, 3, c);
    }
    for (int i = 0; i < 15; i++) rect(160 - 37 + i * 5, y + 73, 3, 3, i == d ? kText : kUiBlack);
}

void MainScene::drawSetup() {
    drawPanel();

    // create_tabs: b_continue needs a save (can_continue), else it's inactive.
    static constexpr const char* kSetupTabs[3] = {b_new_run, b_continue, b_challenges};
    tabs(kSetupTabs, 3, m_challengeTab ? 2 : m_continueTab, 16, m_savedSize ? -1 : 1);
    if (m_challengeTab) {  // setup_run's Challenges tab: Challenge mode, b_new_challenge, the unlocked/completed bars
        const int open = m_book.challenges();
        backButton(12, 206, 296, m_focus == kFocusBack);
        if (!open) {
            for (int i = 0; i < 3; i++) label(160, 80 + 14 * i, fmt(kChallengeLocked[i], prof::Book::kChallengeWins), kText, 2);
            label(160, 128, fmt(kChallengeLocked[3], m_book.decksWon(), prof::Book::kChallengeWins), kImportant, 3);
            return;
        }
        roundRect(74, 44, 172, 104, kUiBlack);
        label(160, 52, k_challenge_mode, kText, 2, true);
        button(82, 72, 156, 20, b_new_challenge, kRed, m_focus == kFocusPlay, 2);
        const int n[2] = {open, __builtin_popcount(m_book.p.challengesDone)};
        for (int i = 0; i < 2; i++) {
            const int y = 104 + 20 * i;
            roundRect(86, y, 148, 15, kPanel);
            if (n[i]) roundRect(86, y, 148 * n[i] / kChallengeCount, 15, i ? rgb(0x4e937d) : kImportant);
            label(160, y + 5, fmt(i ? v_completed : v_unlocked, n[i], kChallengeCount), kText, 1);
        }
        return;
    }
    const bool locked = !m_continueTab && m_book.locked(prof::kDeck, m_deck);
    int stake = m_stake;
    if (m_continueTab) {  // run_setup_option('Continue'): read from the save, the run isn't started
        save::Head h;
        __builtin_memcpy(&h, m_saved, sizeof(h));
        const uint8_t* r = m_saved + sizeof(h);
        static_assert(offsetof(run::Run, seeded) < save::kCardsAt && offsetof(run::Run, stake) < save::kCardsAt, "read before the cards");
        static constexpr uint32_t kAt[4] = {offsetof(run::Run, round), offsetof(run::Run, ante), offsetof(run::Run, money), offsetof(run::Run, stake)};
        static constexpr const char* kRows[4] = {k_round, k_ante, k_money, k_best_hand};
        int v[4];
        double best;
        for (int i = 0; i < 4; i++) __builtin_memcpy(v + i, r + kAt[i], 4);
        __builtin_memcpy(&best, r + offsetof(run::Run, bestHand), 8);
        stake = v[3] - 1;
        roundRect(14, 34, 292, 80, kUiBlack);
        for (int i = 4; i >= 0; i--) smallCardRot(kBackLayer + h.deck, 52 - i, 74 - i, 40, 54, 0);
        label(194, 38, kDecks[h.deck].name, kText, 2, true);
        roundRect(90, 54, 208, 56, kText);
        for (int i = 0; i < 4; i++) {
            // TEXT_DARK and the values on G.C.WHITE, no shadow (UI_definitions.lua:6042); money in ORANGE
            text(100, 57 + 13 * i, fmt("%s:", kRows[i]), kUiBlack, 2, false);
            text(196, 57 + 13 * i, i == 3 ? num(best) : fmt(i == 2 ? "$%d" : "%d", v[i]), i == 1 ? kBlue : i == 2 ? kOrange : kRed, 2, false);
        }
        if (r[offsetof(run::Run, seeded)]) label(184, 152, fmt("%s: %.8s", k_seed, r + save::runBytes(h.cards)), kText, 1);  // the typed code, after the run's bytes
    } else {
        deckCycle(m_deck, 34, m_focus == kFocusDeck, true);
        cycle(14, 116, 292, 44, false, m_focus == kFocusStake);  // G.UIDEF.stake_option: disabled with a single option
        roundRect(82, 119, 204, 38, kPanel);
        description(kStakes[stake], 86, 134, 196);
        // create_toggle k_seeded_run left of its box, then b_play_cap (greyed for a locked deck, can_start_run) and Back.
        toggle(171, k_seeded_run, m_seeded, m_focus == kFocusSeeded, 74, 1);
        if (m_seeded) {
            char seed[9];
            seedcode::toSeed(m_typed, seed);
            label(272, 166, seed, kGold);
            for (int i = 0; i < m_typed.count; i++) padIcon(m_typed.button[i], 230 + i % 6 * 14, 180 + i / 6 * 14);
        }
    }
    sprite(kPages - 1, (kStakes[stake].posY * 5 + kStakes[stake].posX) * 29, 146, 29, 29, 44, 124, 29, 29);
    label(184, 120, kStakes[stake].name);
    button(96, 166, 128, 26, b_play_cap, !locked ? kBlue : kBgInactive, m_focus == kFocusPlay, 3);
    backButton(12, 206, 296, m_focus == kFocusBack);
}

void MainScene::drawMenu() {
    const Intro& in = *m_intro;
    if (!m_splash) drawSwirl();
    if (m_splash) {  // held back until the music; 13.9 s by the clock with no disc, and a cap if the drive is slow
        // the splash's clock, from the drive reaching the intro, which the pad and its sounds are mixed into from 0 s (the pad
        // 0.2 s in, game.lua:1424); the player's own stamp comes about 0.3 s before. 2.9 s after boot with no disc: the drive
        // reads the face cards' art first, 0.9 s.
        if (m_splashT || (sound.introDone() != 0 && sound.sector() >= snd::kIntroLba) || m_real >= 175) m_splashT++;
        drawSplash(m_splashT);
        if (const int d = sound.introDone(); d > 0 || m_real >= (d < 0 ? kSplashFrames + 300 : kSplashFrames)) m_splash = false, m_flashT = 240;
        return;
    }
    if (m_flashT) {  // game.lua:1545: from the splash, mid_flash 1.6 eased to 0 over 4 s: the background white, clearing
        const int k = 2 * 255 * m_flashT-- / 240;
        psyqo::Prim::TPage add;
        add.attr.set(psyqo::Prim::TPageAttr::FullBackAndFullFront);
        viewer.gpu().sendPrimitive(add);
        viewer.gpu().sendPrimitive(screenRect(grey(k > 255 ? 255 : k), true));
    }
    m_menuT++;

    // G.title_top: the logo centred 1.2 units above the middle, the Ace of Spades (1.32x card size
    // in a 14.3-unit-wide logo) on top of it. The card materializes first, then the logo dissolves in.
    constexpr int cx = 160, cy = 100, cardW = 43, cardH = 58;
    if (m_menuT >= in.logoAt)
        sprite(kPages - 1, 0, 0, kLogoW, kLogoH, cx - kLogoW / 2, cy - kLogoH / 2, kLogoW, kLogoH, m_menuT - in.logoAt, in.logoLen);
    card(3 * 13 + 12, cx - cardW / 2, cy - cardH / 2, cardW, cardH, m_menuT, in.cardLen);

    // set_main_menu_UI: the button box rises from below once the intro is done.
    if (m_menuT < in.uiAt) return;
    int t = m_menuT - in.uiAt, dy = 0;
    if (t < kUiSlide) dy = 160 * (kUiSlide - t) * (kUiSlide - t) / (kUiSlide * kUiSlide);
    // the port's own line where the version tag was (y 6), dropping in from above as the bar rises
    text(kTrophyX + 16 - textW(kPortLine, 1), 6 - dy, kPortLine, kText, 1);
    roundRect(kPanelX, kPanelY + dy + 2, kPanelW, kPanelH, darken(kPanel));  // emboss
    roundRect(kPanelX, kPanelY + dy, kPanelW, kPanelH, kPanel);
    for (int i = 0; i < 3; i++) {
        const Button& b = kButtons[i];
        int y = kPanelY + dy + (kPanelH - b.h) / 2 - 1;
        bool sel = i == m_cursor;
        box(b.x, y, b.w, b.h, b.colour, sel);
        // create_UIBox_main_menu_buttons: b_play_cap at 0.9 (scale 3), the rest 0.54..0.675 (scale 2; b_collection_cap at 3 won't fit)
        const int sc = i == 0 ? 3 : 2, tx = b.x + (b.w - textW(b.label, sc, true)) / 2, ty = y + (b.h - 5 * sc) / 2;
        text(tx + 1, ty + 1, b.label, darken(darken(b.colour)), sc, CRT, true);
        text(tx, ty, b.label, kText, sc, CRT, true);
        if (i == 2 && anyUnseen()) badge(b.x + b.w - 4, y - 4);  // set_alerts
    }
    // create_UIBox_main_menu_buttons' corner column (align br, minw 3.2, padding 0.1): an icon button as Discord's (padding 0.1,
    // rounded, a grey-blue, shadow) with the trophy. shortcut: 12 px, not 0.6 units (10 px): smaller blurs it
    box(kTrophyX, kPanelY + dy + kPanelH - 16, 16, 16, rgb(tint::mix(gc::BLUE, gc::GREY, .4)), m_cursor == 3);
    icon(kTrophy, kTrophyX + 2, kPanelY + dy + kPanelH - 14, 12);
    if (m_book.p.allUnlocked) label(121, kPanelY + dy + kPanelH + 1, fmt("%s on", b_unlock_all), kGold, 1);
    if (m_book.p.pendingCount) drawUnlock();
}

void MainScene::drawSidebar(const char* line1, const char* line2) {
    // create_UIBox_HUD: a DYN_UI.MAIN rim (the coloured edge at x 108) round a BOSS_DARK column.
    const psyqo::Color main = dyn(0), cell = dyn(2), well = dyn(3);
    rect(-6, -6, 116, 252, main);  // past the edges, for the room's sway
    rect(-6, -6, 114, 252, well);
    if (line1) {
        label(54, 34, line1, kText, 2, true);
        label(54, 50, line2, kText, 2, true);
    } else {
        // create_UIBox_HUD_blind: the name bar in MAIN, then a DARK panel: (the boss's text,) the chip, and a BLACK box
        // with the target and the reward.
        const char* name = m_run.def().name;
        roundRect(6, 20, 96, 13, main);
        label(54, 22, name, kText, textW(name, 2, true) > 92 ? 1 : 2, true);
        const bool boss = m_run.blind == run::kBoss;
        int top = 40;
        if (boss) {
            int age = int(m_frames - m_bossJuiceAt);
            if (const int i = (m_noteT - 1) / kNoteTime; m_noteT && i < m_run.noteCount && m_run.notes[i].who == name) age = (m_noteT - 1) % kNoteTime;
            juiceRect(6, 34, 96, 46, dyn(1), age);
            top = 35 + 7 * wrapped(54, 35, 92, bossText(), kText) + 1;
        } else roundRect(6, 34, 96, 46, dyn(1));
        // A boss's box is shorter: its rows close up, the reward goes to scale 1, and ph_score_at_least goes if there's no room.
        const int h = 78 - top, ty = boss ? 59 : 53, ry = boss ? 71 : 69;
        roundRect(36, top, 64, h, kUiBlack);
        if (h >= 28) label(68, boss ? top + 2 : 43, ph_score_at_least, kText, 1);
        const char* target = num(shownTarget());
        stakePip(40, ty + 1);
        const Fit tf = fit(target, 48, 1);
        text(50, ty + 5 - 5 * tf.sc / 2, target, kRed, tf.sc, true, tf.bold);
        char cash[7] = {};
        for (int k = 0; k < m_run.reward() && k < 6; k++) cash[k] = '$';
        const bool none = m_run.noReward(m_run.blind);  // the challenge's
        text(40, ry, none ? k_no_reward : ph_blind_reward, kText, 1);
        if (!none) {  // the row's maxw = 2.8 shrinks the dollars (0.45 against the label's 0.3) to stay in the box
            const char* d = m_run.reward() > 6 ? fmt("$%d", m_run.reward()) : cash;
            const int dx = 40 + textW(ph_blind_reward, 1);
            const Fit df = boss ? Fit{1, false} : fit(d, 98 - dx, 1);
            text(dx, df.sc == 1 ? ry : 66, d, kMoney, df.sc, true, df.bold);
        }
        const int cs = 24, cy = top + (h - cs) / 2;
        if (const int t = int(m_frames - m_flyAt); t < 18) {  // still flying in from its panel
            const int k = t * 256 / 18;
            chip(m_run.id(m_run.blind), m_flyX + (9 - m_flyX) * k / 256, m_flyY + (cy - m_flyY) * k / 256, kChipSize - (kChipSize - cs) * k / 256);
        } else {
            const int d = cs * juice(int(m_frames - m_bossJuiceAt), 24) / 100;  // juice_up when it acts
            chip(m_run.id(m_run.blind), 9 - d / 2, cy - d / 2, cs + d);
        }
    }
    drawScore();
    // b_run_info_* (red) and b_options (orange; Start / Menu here, docs/controls.md), each over its drop.
    const char* kSide[4] = {b_run_info_1, b_run_info_2, "Start", "Menu"};
    for (int b = 0; b < 2; b++) {
        box(5, 158 + b * 38, 32, 32, b ? kOrange : kRed, m_side == b && (m_screen == Screen::Shop || m_screen == Screen::BlindSelect));
        bool big = true;
        for (const char* l : kSide) big &= textW(l, 2) <= 28;  // both buttons alike
        for (int l = 0; l < 2; l++) label(21, 158 + b * 38 + (big ? 5 + l * 12 : 9 + l * 8), kSide[b * 2 + l], kText, big ? 2 : 1);
    }
    // the four stage counts: a BOSS_MAIN cell with its label, over a BOSS_DARK well with the number.
    struct Stat { const char* name; int value; psyqo::Color c; int x, y; };
    const Stat stats[4] = {{k_hud_hands, m_run.hands, kBlue, 40, 158}, {k_hud_discards, m_run.discards, kRed, 73, 158},
                           {k_ante, m_run.ante, kImportant, 40, 210}, {k_round, m_run.round, kImportant, 73, 210}};
    for (int i = 0; i < 4; i++) {
        const Stat& st = stats[i];
        shown(m_statShown[i], st.value, 1);
        juiceRect(st.x, st.y, 31, 22, cell, age(m_statShown[i]));
        label(st.x + 15, st.y + 2, st.name, kText, 1);
        roundRect(st.x + 3, st.y + 9, 25, 12, well);
        const char* v = fmt("%d", st.value);
        if (i == 2) {  // the ante over the winning ante
            char of[8];
            snprintf(of, sizeof(of), "/%d", run::kWinAnte);
            const int w = textW(v, 2, true), tw = w + 2 + textW(of, 1);
            text(st.x + 15 - tw / 2, st.y + 10, v, st.c, 2, true, true), text(st.x + 15 - tw / 2 + w + 2, st.y + 14, of, kText, 1);
        } else label(st.x + 15, st.y + 10, v, st.c, 2, true);
        if (const int d = int(m_statShown[i].to - m_statShown[i].from); d && i < 2)
            coverText(st.x, st.y, 31, 22, fmt("%+d", d), d < 0 ? kRed : kGreen, cell, age(m_statShown[i]));
    }
    const bool scoring = m_screen == Screen::Table && m_scoreT;
    const int money = int(shown(m_moneyShown, scoring && scoreStep() <= m_run.last.totalAt ? m_moneyBefore : useT() < m_use.money_ ? m_use.money : m_run.money - m_goldOwed, 1));  // ease_dollars: at once, under its cover
    juiceRect(40, 184, 64, 22, cell, age(m_moneyShown));
    roundRect(42, 186, 60, 18, well);
    const char* cash = fmt("$%d", money);
    fitLabel(72, 195, cash, kMoney, 56, 1);
    // ease_dollars: the change pops over the box, gold when it comes in, red when it goes
    if (const int t = useT() - m_use.money_; useT() < kNoBeat && m_use.money_ < kNoBeat && t >= 0 && m_run.money == m_use.money)
        coverText(40, 184, 64, 22, "+$0", kMoney, cell, t);  // the money-doubling Tarot at $0 still shows the change
    else if (const int d = int(m_moneyShown.to - m_moneyShown.from); d)
        coverText(40, 184, 64, 22, fmt(d > 0 ? "+$%d" : "-$%d", d > 0 ? d : -d), d > 0 ? kMoney : kRed, cell, age(m_moneyShown));
}

// The round's score, and the hand's chips x mult: while it scores, or the preview of the picked cards.
void MainScene::drawScore() {
    const psyqo::Color cell = dyn(2), well = dyn(3);
    const run::HandResult& last = m_run.last;
    const bool scoring = m_screen == Screen::Table && m_scoreT;
    const int step = scoreStep(), all = last.totalAt;
    const int tt = totalAge();  // in the total's window: -1 outside it
    const double scoreNow = shown(m_scoreShown, scoring && (step <= all || (tt >= 0 && tt < kTotalMove)) ? m_scoreBefore : m_run.score, 30);
    // k_round + k_lower_score: a BOSS_MAIN row, the score in a BOSS_DARK well after the stake chip (create_UIBox_HUD, L:1376)
    roundRect(6, 84, 96, 22, cell);
    text(9, 86, k_round, kText, 1, CRT, true);
    text(9, 94, k_lower_score, kText, 1, CRT, true);
    juiceRect(42, 86, 58, 18, well, age(m_scoreShown));
    stakePip(45, 91);
    const char* score = num(luarng::floor(scoreNow));  // whole, and past 32 bits
    fitLabel(77, 95, score, kText, 46);
    // The hand: its name and its k_lvl level on one line, then chips (right-aligned) X mult (left-aligned). While it scores, its
    // chips so far x mult; otherwise the preview of the picked cards' hand, not a predicted score.
    roundRect(6, 110, 96, 42, kTipBody);
    auto title = [&](const char* name, int level, psyqo::Color c) {
        char lv[12];
        snprintf(lv, sizeof(lv), " %s%d", k_lvl, level);
        const int sc = textW(name, 2, true) > 70 ? 1 : 2, nw = textW(name, sc, true), x = 54 - (nw + textW(lv, 1)) / 2;
        text(x, sc == 2 ? 114 : 118, name, c, sc, CRT, true);
        text(x + nw, 119, lv, handLevel(level), 1);
    };
    auto boxes = [&](const char* c, const char* m) {
        juiceRect(8, 128, 42, 18, kBlue, age(m_chipsShown)), juiceRect(58, 128, 42, 18, kRed, age(m_multShown));
        label(54, 132, "X", kRed, 2, true);
        const Fit cf = fit(c, 38), mf = fit(m, 38);
        text(46 - textW(c, cf.sc, cf.bold), 137 - 5 * cf.sc / 2, c, kText, cf.sc, CRT, cf.bold);
        text(62, 137 - 5 * mf.sc / 2, m, kText, mf.sc, CRT, mf.bold);
    };
    run::Detected hand;
    bool hidden = false;
    const int picked = m_screen == Screen::Table && !scoring ? preview(hand, hidden) : 0;
    if (scoring) hand = last.hand;
    const run::HandState& type = m_run.handTypes.state[hand.type];
    double chips = type.chips, mult = type.mult;
    if (scoring) {
        if (step > all) chips = last.chips, mult = last.mult;
        else if (step > 0) chips = last.beats[step - 1].chips, mult = last.beats[step - 1].mult;
        else chips = last.baseChips, mult = last.baseMult;
    }
    int level = last.level;  // less any level from the Joker that levels the played hand not shown yet
    for (int i = step > 0 ? step : 0; i < all; i++) level -= last.beats[i].kind == run::Beat::LevelUp;
    if (levelShowing() && !scoring) {  // a Planet's level-up, told on the hand box, wherever it was used
        const int t = int(m_frames - m_levelUp.at);
        if (t >= 4 * 54) m_levelUp.type = -1, sound.play(snd::kButton, q(1.1), q(0.7));  // card.lua:1267, as the hand box clears
        else if (m_levelUp.type == kAllHands) {  // the Spectral that levels every hand: "...", then "+", "+", "+1"
            label(54, 115, t >= 162 ? fmt("%s +1", k_all_hands) : k_all_hands, kText, 1);
            boxes(t >= 108 ? "+" : "...", t >= 54 ? "+" : "...");
            return;
        } else {
            const run::HandState& now = m_run.handTypes.state[m_levelUp.type], &was = m_levelUp.old;
            title(kHandNames[m_levelUp.type], t >= 162 ? now.level : was.level, kText);
            shown(m_chipsShown, t >= 108 ? now.chips : was.chips, 1), shown(m_multShown, t >= 54 ? now.mult : was.mult, 1);
            char c[24];
            snprintf(c, sizeof(c), "%s", num(t >= 108 ? now.chips : was.chips));
            boxes(c, num(t >= 54 ? now.mult : was.mult));
            if (t >= 54 && t < 108) statusText(79, 108, fmt("+%s", num(now.mult - was.mult)), kRed, t - 54, 45);
            if (t >= 108 && t < 162) statusText(29, 108, fmt("+%s", num(now.chips - was.chips)), kBlue, t - 108, 45);
            return;
        }
    }
    const bool totalOn = scoring && (tt >= kTotalShow || (tt < 0 && step > all));  // chips and mult are 0, the total shows
    drawFlames(totalOn ? 0 : chips * mult);  // under the hand's name and the boxes
    if (totalOn) {
        chips = mult = 0;
        // the total counts down to 0 as the round score counts up (chip_total eased over 0.5 s)
        const double left = tt < 0 ? 0 : tt < kTotalMove ? last.total : last.total * (kTotalLen - tt) / (kTotalLen - kTotalMove);
        if (left >= 1) {
            const char* t = num(luarng::floor(left));
            label(54, 113, t, kText, textW(t) > 88 ? 1 : 2);
        }
    }
    else if (scoring && last.blocked) label(54, 115, k_not_allowed_ex, kText, 1);
    else if (scoring) title(hand.name(), level, kText);
    else if (picked && hidden) label(54, 114, kHiddenHandName, kText, 2, true);
    else if (picked) title(hand.name(), type.level, m_run.allowed(hand.type, picked) ? kText : kRed);
    shown(m_chipsShown, chips, 1), shown(m_multShown, mult, 1);  // each change juices its box
    const bool none = (!picked && !scoring) || totalOn;
    char c[24];
    snprintf(c, sizeof(c), "%s", none ? "0" : hidden ? "?" : num(chips));
    boxes(c, none ? "0" : hidden ? "?" : num(mult));
}

void MainScene::drawPile(int x, int y, int countY) {
    // align_cards for the deck: 0.15 units high at 52 cards, so 4 backs; fewer as they are dealt, none once it's empty.
    int left = m_run.deckLeft;
    for (int i = 0; i < m_handCount; i++) left += m_mo[m_hand[i]].onPile && m_mo[m_hand[i]].wait;  // still waiting on it
    for (int i = 3, n = !left ? 0 : left > 86 ? 6 : 1 + left * 3 / 52; n > 0; n--, i--) smallCardRot(back(), x - i + 13, y - i + 17, 26, 35, 0);
    int size = m_run.deckSize;  // still counting the cards the screen hasn't destroyed yet
    for (int i = 0; i < m_playedCount && m_scoreT; i++) size += (m_run.last.destroyed >> i & 1) && !destroyedYet(i);
    label(x + 13, countY, fmt("%d/%d", m_run.deckLeft, size), kText, 1);
}

void MainScene::drawBlindSelect() {
    drawFelt();
    drawSidebar(ph_choose_blind_1, ph_choose_blind_2);
    if (m_run.redeemed(run::VO_30) || m_run.redeemed(run::VO_29)) {  // create_UIBox_blind_select's b_reroll_boss, under the prompt
        box(10, 64, 88, 14, m_run.canRerollBoss() ? kRed : kBgInactive, false);
        label(48, 68, fmt("%s $10", b_reroll_boss), kText, 1), pip(Pad::Button::Triangle, 92, 71);
    }
    m_fx = m_tipTag = -1;
    drawTray(m_leaveAt ? -1 : m_tray);  // the Jokers and consumables stay in view, as the original keeps them; Up reaches them
    const bool tray = m_fx >= 0;
    for (int i = 0; i < run::kBlinds; i++) {
        const BlindDef& b = m_run.def(i);
        run::BlindState state = m_run.states[i];
        if (state == run::BlindState::Hide) continue;
        // create_UIBox_blind_choice in UIBox_dyn_container: a rim in get_blind_main_colour (BLACK once defeated or skipped)
        // round BOSS_DARK (the Boss's: 20% of its colour), then the inner panel; the blind on deck raised, the others veiled.
        const bool current = state == run::BlindState::Select, gone = state == run::BlindState::Defeated || state == run::BlindState::Skipped;
        // the original sets its top just under G.jokers (game.lua:3286), clear of the tray count at y 56
        const int x = 112 + i * 69, w = 66, y = (current ? 68 : 80) + rise(int(m_frames - m_blindAt) - i * 4) + leaving();
        if (y >= 240) continue;
        const psyqo::Color c = gone ? kUiBlack : i == run::kBoss ? rgb(b.colour) : mixColour(kUiBlack, i == run::kBig ? kOrange : kBlue, 154);
        roundRect(x, y, w, 200, c);
        roundRect(x + 1, y + 1, w - 2, 200, i == run::kBoss && !gone ? mixColour(kUiBlack, c, 51) : rgb(tint::lighten(gc::BLACK, .07)));
        roundRect(x + 3, y + 3, w - 6, 200, current ? c : kPanel);  // outline 1 L_BLACK; the current one's 1.5 in its colour
        roundRect(x + 4, y + 4, w - 8, 200, rgb(0x435256));
        blindColumn(i, x, y, w, false);
        if (!current) veil(x, y, w, 240 - y, state == run::BlindState::Skipped ? mixColour(kPanel, kBlue, 26) : kPanel);
    }
    drawTags(299, 62);
    if (m_leaveAt) m_fx = m_tipTag = -1, chip(m_run.id(m_run.blind), 112 + m_run.blind * 69 + 21, 68 + 39, 24);  // it stays behind, to fly to the sidebar (playBlind)
    if (m_tipTag >= 0) balloon(kTagNames[m_run.blindTags[m_tipTag].id], kTagTexts[m_run.blindTags[m_tipTag].id], nullptr, {}), m_fx = -1;
    if (tray && m_tray >= 0 && !m_leaveAt) {  // as the shop's: the balloon, then SELL / USE
        psyqo::Color c{};
        const run::Offer o = yours(m_tray >= m_run.jokers.count, m_tray >= m_run.jokers.count ? m_tray - m_run.jokers.count : m_tray);
        balloon(offerName(o), offerText(o), pillFor(o, c), c, varColour(o));
        if (!using_()) drawFocusTabs();
    }
    if (m_cardError || m_unsaved) label(214, 58, m_cardError ? fmt("Not saved: %s", m_cardError) : "Saving...", m_cardError ? kRed : kInactive, 1);
    noteBox(214, 48);
}
// create_UIBox_blind_choice's contents at (x, y), w wide. info: run_info's version (the state in a coloured pill, no
// buttons, b_skip_reward beside the tag, no ph_up_ante_*).
void MainScene::blindColumn(int i, int x, int y, int w, bool info) {
    const BlindDef& b = m_run.def(i);
    const run::BlindState state = m_run.states[i];
    const bool current = state == run::BlindState::Select, gone = state == run::BlindState::Defeated || state == run::BlindState::Skipped;
    const int cx = x + w / 2;
    const psyqo::Color c = gone && !info ? kUiBlack : i == run::kBoss ? rgb(b.colour) : mixColour(kUiBlack, i == run::kBig ? kOrange : kBlue, 154);
    {
        // the top button says the state: FILTER on the blind on deck, else greyed; run_info's is a pill in the state's colour
        const char* sn = kStateNames[int(info && current ? run::BlindState::Current : state)];
        if (info) {
            const psyqo::Color pc = state == run::BlindState::Defeated ? kGrey : state == run::BlindState::Skipped ? kBlue : state == run::BlindState::Upcoming ? kOrange : kRed;
            roundRect(x + 6, y + 7, w - 12, 14, darken(pc)), roundRect(x + 6, y + 6, w - 12, 14, pc);  // emboss
        } else box(x + 6, y + 6, w - 12, 14, current ? kImportant : kBgInactive, current && m_cursor == 0 && m_side < 0 && m_tray < 0);
        const bool sb = textW(sn, 2, true) <= w - 14;
        label(cx, y + (sb ? 8 : 10), sn, current || info ? kText : kInactive, sb ? 2 : 1, true);
        // the name: c darkened with a 1 px outline in c
        roundRect(x + 5, y + 24, w - 10, 13, c);
        roundRect(x + 6, y + 25, w - 12, 11, mixColour(c, kBlack, 77));
        label(cx, y + 26, b.name, kText, 1);  // the first blind's name only fits small: all three alike
        if (!m_leaveAt || !current) chip(m_run.id(i), cx - 12, y + 39, 24);
        int by = y + 65;
        if (i == run::kBoss) by += 7 * wrapped(cx, by, w - 6, bossText(), kText) + 1;
        // the score box: BLACK, ph_blind_score_at_least, the stake chip and the target, then the reward on one line
        roundRect(x + 4, by, w - 8, 34, kUiBlack);
        label(cx, by + 2, ph_blind_score_at_least, kText, 1);
        const char* score = num(m_run.target(i));
        const int ss = textW(score, 3) <= w - 22 ? 3 : textW(score, 2, true) <= w - 22 ? 2 : 1, sw = 10 + textW(score, ss, ss == 2);
        stakePip(cx - sw / 2, by + 11);
        text(cx - sw / 2 + 10, by + (ss == 3 ? 8 : 10), score, kRed, ss, CRT, ss == 2);
        char cash[8] = {};
        int k = 0;
        for (; k < b.reward && k < 6; k++) cash[k] = '$';
        cash[k] = '+';
        const char* rw = fmt("%s:", k_reward);
        const int rww = textW(rw, 1) + 2, tw = rww + textW(cash, 1);
        if (!m_run.noReward(i)) text(cx - tw / 2, by + 26, rw, kText, 1), text(cx - tw / 2 + rww, by + 26, cash, kMoney, 1);
        by += 37;
        if (i == run::kBoss && info) {
        } else if (i == run::kBoss) {  // ph_up_ante_* in a 12% black box
            roundRect(x + 4, by, w - 8, 28, mixColour(rgb(0x435256), kBlack, 31));
            label(cx, by + 2, ph_up_ante_1, kImportant, textW(ph_up_ante_1, 2, true) > w - 10 ? 1 : 2, true);
            label(cx, by + 14, ph_up_ante_2, kText, 1), label(cx, by + 21, ph_up_ante_3, kText, 1);
        } else if (info) {  // the tag beside b_skip_reward; a defeated or skipped blind keeps it here
            label(cx, by, k_or, kText, 2, true);
            art(kTagArt + m_run.blindTags[i].id, x + 6, by + 15, 16, 16);
            roundRect(x + 24, by + 16, w - 30, 14, mixColour(kBlue, kBlack, 102));
            label(x + 24 + (w - 30) / 2, by + 20, b_skip_reward, kText, 1);
        } else if (!gone && (m_tut.complete || m_tut.has(tut::kShop))) {  // the tutorial hides the tag until the shop's dialogue
            label(cx, by, k_or, kText, 2, true);
            roundRect(x + 4, by + 12, w - 8, 22, current ? kUiBlack : rgb(0x435256));
            art(kTagArt + m_run.blindTags[i].id, x + 6, by + 15, 16, 16);
            box(x + 24, by + 16, w - 30, 14, current ? kRed : kBgInactive, current && m_cursor == 1 && m_side < 0 && m_tray < 0);
            label(x + 24 + (w - 30) / 2, by + 20, b_skip_blind, current ? kText : kInactive, 1);
            if (current && m_cursor == 1 && m_side < 0 && m_tray < 0) {  // the tag's popup (hover_tag_proxy)
                focusAt(x + 6, by + 15, 16, 16), m_tipTag = i;  // drawBlindSelect shows it over every panel
            }
        }
    }
}

// Cash out, shop, win and game over: a panel with a title, two lines and what X does.
void MainScene::drawPrompt() {
    drawFelt();
    if (m_screen == Screen::CashOut) {  // create_UIBox_round_evaluation: the panel rises, then the rows come
        drawSidebar("", "");  // the blind panel has slid away
        const int t = int(m_frames - m_cashAt), rise = (t < 20 ? (20 - t) * (20 - t) / 3 : 0) + leaving();
        drawTray(-1), m_fx = -1;  // the Jokers stay in view
        CashRow rows[10];
        const int n = cashRows(rows);
        roundRect(116, 62 + rise, 196, 230, dyn(0));  // UIBox_dyn_container: MAIN round BOSS_DARK, a BLACK panel inside
        roundRect(118, 64 + rise, 192, 230, dyn(3));
        roundRect(122, 67 + rise, 184, 214, kUiBlack);
        int total = 0;
        const int pitch = n > 7 ? 112 / (n - 1) : 18;  // ten rows fit too
        for (int i = 0; i < n; i++) {
            const int at = t - 20 - i * kCashRow, y = 96 + rise + (i ? 18 + (i - 1) * pitch : 0);
            int textEnd = 0;  // where the row's words end, so the coins keep clear of them
            if (at < 0) break;
            if (i == 1) for (int x = 126; x < 302; x += 6) rect(x, y - 3, 3, 1, kText);  // the dotted line before the bonuses
            if (i == 0) {  // the chip, then the 'score at least' line over the stake chip and the target (the round-saving Joker instead, when it saved it)
                chip(m_run.id(m_run.blind), 126, y - 4, 19);
                if (m_run.savedRound) dynaText(180, y + 3, rows[i].name, kImportant, m_cashAt + 20, 1, 1);
                else {
                    text(150, y - 4, ph_score_at_least, kText, 1);
                    stakePip(150, y + 4), text(160, y + 3, num(shownTarget()), kRed, 2, CRT, true);
                }
            } else if (rows[i].c.g == kImportant.g && rows[i].c.b == kImportant.b) {
                text(126, y + 3, rows[i].name, kImportant, 1);  // a Joker's name, in FILTER
            } else {  // the number first, in its colour, then the text
                const char* d = fmt("%d", rows[i].dollars);
                const psyqo::Color c = rows[i].c.r == kGold.r ? kMoney : rows[i].c;
                text(126, y, d, c, 2, CRT, true);
                text(130 + textW(d, 2, true), y + 3, rows[i].name, kText, 1);
                textEnd = 134 + textW(d, 2, true) + textW(rows[i].name, 1);
            }
            const int coins = rows[i].dollars < 0 ? 0 : at / 4 < rows[i].dollars ? at / 4 : rows[i].dollars;
            char buf[24];
            int k = 0;
            for (; k < coins && k < 20; k++) buf[k] = '$';
            buf[k] = 0;
            const int big = rows[i].dollars;  // the row's size picks the coins' size: 2 bold up to 9, 1 up to 20, then "$N"
            if (big > 20 && coins) snprintf(buf, sizeof(buf), "$%d", coins);
            int sc = big <= 9 || big > 20 ? 2 : 1;
            if (sc == 1 && coins && 302 - textW(buf, 1) < textEnd) snprintf(buf, sizeof(buf), "$%d", coins), sc = 2;  // no room beside long words: "$N"
            text(302 - textW(buf, sc, sc == 2), sc == 2 ? y : y + 3, buf, kMoney, sc, CRT, sc == 2);
            if (coins == rows[i].dollars) total += rows[i].dollars;
        }
        const int done = 20 + n * kCashRow;
        if (t >= done) {  // b_cash_out, at the top of the panel
            juiceRect(158, 70 + rise, 112, 22, kOrange, t - done);
            const char* l = fmt("%s: $%d", b_cash_out, total);
            label(214, 70 + rise + (textW(l, 3) <= 106 ? 4 : 6), l, kText, textW(l, 3) <= 106 ? 3 : 2, textW(l, 3) > 106);
        }
        // The Jokers' notes were shown over them before this, and the held cards' over those (heldPay).
        auto shown = [this](const run::Note& n) { return n.joker >= 0 || n.who == kEnhancementNames[int(run::Enhancement::Gold)] || n.who == kSealNames[int(run::Seal::Blue)]; };
        int left = 0;
        for (int i = 0; i < m_run.noteCount; i++) left += !shown(m_run.notes[i]);
        for (int i = 0; i < m_run.noteCount; i++) if (!shown(m_run.notes[i])) label(214, 232 - 8 * left-- + leaving(), noteText(i), kText, 1);
        drawTags(299, 219, -18, 0);
        return;
    }
    // create_UIBox_game_over / win (L:2749): an overlay frame over the room tinted RED or GREEN, Jimbo on the left, the
    // title, a BLACK panel of stat rows, real buttons. Jimbo's quip comes after 2.5 s (only when lost before winning).
    const bool won = m_screen == Screen::Won;
    drawSidebar();
    drawTray(-1);
    const int t = int(m_frames - m_cashAt), r = rise(t);
    frame(6, 44 + r, 308, 194, won ? kGreen : kRed);
    art(jokerArt(run::J_001), 12, 84 + r, 52, 70);
    dynaText(189, 50 + r, won ? ph_you_win : ph_game_over, won ? kText : kRed, m_cashAt + 20, 2, 3);
    // create_UIBox_round_scores_row: a JOKER_GREY row, its label, the value in a BLACK box
    auto row = [&](int x, int y, int w, int vw, const char* name, const char* value, psyqo::Color c) {
        roundRect(x, y, w, 11, kStatRow);
        text(x + 3, y + 3, name, kText, 1);
        roundRect(x + w - vw - 2, y + 1, vw, 9, kUiBlack);
        label(x + w - 2 - vw / 2, y + 3, value, c, 1);
    };
    roundRect(70, 67 + r, 238, 103, kUiBlack);
    // ph_score_hand (the chip, the score) and ph_score_poker_hand (its name, the count in brackets), across
    row(73, 70 + r, 232, 120, ph_score_hand, "", kRed);
    {
        const char* v = num(m_run.bestHand);
        const int w = 10 + textW(v, 1);
        stakePip(245 - w / 2, 71 + r), text(255 - w / 2, 73 + r, v, kRed, 1);
    }
    int most = -1, times = 0;  // set_hand_usage's top: none until a hand is played
    for (int h = 0; h < run::kHandTypes; h++) if (m_run.handTypes.state[h].played > times) most = h, times = m_run.handTypes.state[h].played;
    row(73, 83 + r, 232, 120, ph_score_poker_hand, "", kText);
    {
        const char* name = most < 0 ? k_none : kHandNames[most];
        const char* n = fmt(" (%d)", times);
        const int w = textW(name, 1) + textW(n, 1), x = 245 - w / 2;
        text(x, 86 + r, name, kText, 1), text(x + textW(name, 1), 86 + r, n, kJokerGrey, 1);
    }
    // The counts on the left; ante, round and k_defeated_by (the blind's name and chip) on the right
    const struct { const char* name; int v; psyqo::Color c; } counts[5] = {
        {ph_score_cards_played, m_run.cardsPlayed, kBlue}, {ph_score_cards_discarded, m_run.cardsDiscarded, kRed},
        {ph_score_cards_purchased, m_run.cardsPurchased, kMoney}, {ph_score_times_rerolled, m_run.timesRerolled, kLuaGreen},
        {ph_score_new_collection, m_book.newCollection, kText}};
    for (int i = 0; i < 5; i++) row(73, 97 + r + 14 * i, 146, 30, counts[i].name, fmt("%d", counts[i].v), counts[i].c);
    row(223, 97 + r, 82, 26, ph_score_furthest_ante, fmt("%d", m_run.ante), kImportant);
    row(223, 111 + r, 82, 26, ph_score_furthest_round, fmt("%d", m_run.round), kImportant);
    if (!won) {
        roundRect(223, 125 + r, 82, 42, kStatRow);
        label(264, 127 + r, k_defeated_by, kText, 1);
        roundRect(225, 136 + r, 78, 29, kUiBlack);
        const char* name = m_run.def().name;
        label(264, 138 + r, name, kText, 1);
        chip(m_run.id(m_run.blind), 256, 147 + r, 17);
    }
    // The seed, with the buttons that type it (no Copy on a PS1)
    roundRect(70, 172 + r, 238, 25, kStatRow);
    text(74, 175 + r, k_seed, kText, 1);
    label(189, 174 + r, m_seeds.seed, kText, 2);
    for (int i = 0; i < m_runCode.count; i++) padIcon(m_runCode.button[i], 189 - (m_runCode.count * 14 - 3) / 2 + i * 14, 184 + r);
    // Two real buttons, stacked: D-pad to choose, X to press
    button(129, 200 + r, 120, 16, won ? b_endless : b_new_run, won ? kBlue : kRed, m_cursor == 0, 2);
    button(129, 218 + r, 120, 16, b_main_menu, kRed, m_cursor == 1, 2);
    if (t >= 150 && (won || m_run.ante <= run::kWinAnte)) {
        const Quip& q = won ? kWinQuips[m_quip % (sizeof(kWinQuips) / sizeof(*kWinQuips))] : kLoseQuips[m_quip % (sizeof(kLoseQuips) / sizeof(*kLoseQuips))];
        roundRect(40, 2 + r, 200, 38, kText);
        rect(44, 40 + r, 3, 3, kText);  // the bubble's tail, down towards Jimbo
        for (int i = 0; i < q.count; i++) dynaText(140, 21 + r - q.count * 5 + i * 10, q.lines[i], kBlack, m_cashAt + 150 + i * 10, 1, 1, false);  // dark on white: no shadow
    }
}

// --- The shop, an open pack and your cards -------------------------------------------------------------------------------
constexpr psyqo::Color kTile[5] = {kUiBlack, rgb(0x2f5f9a), rgb(0x9a3f58), rgb(0x6f46a0), rgb(0x10161c)};  // Jokers, by edition

const char* MainScene::offerName(const run::Offer& o) {
    static char buf[24];
    if (o.set == run::Set::Joker) return run::jokerName(o.joker.id);
    if (o.set != run::Set::Card) return run::itemName(o.set, o.id);
    snprintf(buf, sizeof(buf), kPlayingCardText, kRankNames[o.card.rank - 2], kSuitNames[o.card.suit]);
    return buf;
}
static const char* find(const char* s, const char* what) {  // strstr: the PS1 build has no libc one
    for (; *s; s++) {
        int k = 0;
        while (what[k] && s[k] == what[k]) k++;
        if (!what[k]) return s;
    }
    return nullptr;
}
// text with its current-value line (from offset nowAt), if `now` has one, showing v.
static const char* currently(const char* text, const char* now, int nowAt, double v) {
    static char buf[200], value[24];
    const char* at = now && nowAt ? text + nowAt : nullptr;
    if (!at) return text;
    char line[48];
    snprintf(line, sizeof(line), now, run::formatNumber(value, v));
    int n = 0;  // the text up to that line, copied by hand: this printf's "%.*s" cut it at 60 characters
    for (; text + n < at && n < int(sizeof(buf)) - 1; n++) buf[n] = text[n];
    for (int k = 0; line[k] && n < int(sizeof(buf)) - 1; k++) buf[n++] = line[k];
    buf[n] = 0;
    return buf;
}
const char* MainScene::offerText(const run::Offer& o) const {
    static char buf[200];
    if (o.set == run::Set::Tarot) return currently(kTarotTexts[o.id], kTarotNow[o.id], kTarotNowAt[o.id], m_run.temperance());
    if (o.set == run::Set::Spectral) return kSpectralTexts[o.id];
    if (o.set == run::Set::Planet) return kPlanetTexts[o.id];
    else if (o.set == run::Set::Card) {
        char chips[8];
        snprintf(chips, sizeof(chips), "%d", o.card.enhancement == run::Enhancement::Stone ? run::EN_06_bonus : o.card.rank == 14 ? 11 : o.card.rank > 10 ? 10 : o.card.rank);
        const int n = snprintf(buf, sizeof(buf), kCardChipsText, chips);
        snprintf(buf + n, sizeof(buf) - n, " %s %s %s", kEnhancementNames[int(o.card.enhancement)], kEditionNames[int(o.card.edition)], kSealNames[int(o.card.seal)]);
    } else if (o.set == run::Set::Joker) {
        const run::Joker& j = o.joker;
        const int order = run::kJokerSales[j.id].order - 1;
        const char* now = kJokerNow[order];
        snprintf(buf, sizeof(buf), "%s%s%s%s%s%s%s%s%s", j.pinned ? l_pinned_left : "", j.pinned ? ". " : "", j.edition != run::Edition::None ? kEditionNames[int(j.edition)] : "",
                 j.edition != run::Edition::None ? ". " : "", j.eternal ? l_eternal : j.perishable ? l_perishable : "", j.eternal || j.perishable ? ". " : "", j.rental ? l_rental : "", j.rental ? ". " : "",
                 currently(kJokerTexts[order], now, kJokerNowAt[order], now ? m_run.now(j, kJokerNowKind[order]) : 0));
    } else return "";
    return buf;
}
// Your i-th Joker (row 0) or consumable (row 1), as a tile.
run::Offer MainScene::yours(int row, int i) const {
    run::Offer o;
    if (row == 0) o.set = run::Set::Joker, o.joker = m_run.jokers.list[i];
    else o.set = m_run.items[i].set, o.id = m_run.items[i].id;
    return o;
}

void MainScene::tile(int x, int y, const char* name, psyqo::Color c, bool selected, const char* below) {
    if (selected) outline(x, y, kTileW, kTileH), focusAt(x, y, kTileW, kTileH);
    roundRect(x, y, kTileW, kTileH, c);
    wrapped(x + kTileW / 2, y + 6, kTileW - 4, name, kText);
    if (below) label(x + kTileW / 2, y + kTileH + 3, below, kGold, 1);
}
void MainScene::artTile(int tile, int x, int y, bool selected, const char* below, psyqo::Color tint, Fx f) {
    const int cx = x + (kTileW - kArtW) / 2;
    if (selected) outline(cx, y, kArtW, kArtH), focusAt(cx, y, kArtW, kArtH);
    art(tile, cx, y, kArtW, kArtH, tint, turned(f, 0, selected, f.uid ? f.uid : x));
    if (below) label(x + kTileW / 2, y + kArtH + 3, below, kGold, 1);
}
void MainScene::drawOffer(const run::Offer& o, int x, int y, bool selected, const char* below) {
    burnColour(o);
    if (o.set == run::Set::Card) {
        const int cx = x + (kTileW - kSmallW) / 2;
        if (selected) outline(cx, y, kSmallW, kSmallH), focusAt(cx, y, kSmallW, kSmallH);
        runCard(o.card, cx + kSmallW / 2, y + kSmallH / 2, kSmallW, kSmallH, 0, cardTint(o.card), fx(o.card, 0, selected));
        if (below) label(x + kTileW / 2, y + kTileH + 3, below, kGold, 1);
        return;
    }
    if (o.set == run::Set::Joker) artTile(jokerArt(o.joker.id), x, y, selected, below, jokerTint(o.joker), fx(o.joker));
    else artTile(itemArt(o.set, o.id), x, y, selected, below, grey(0x80), itemFx(o.set));
}
// What the cursor is on, and what the buttons do. After a press that did nothing, why.
void MainScene::drawInfo(const char* name, const char* what, const psyqo::Color* rim, const char* pill, psyqo::Color pillC, psyqo::Color v) {
    if (m_fx >= 0) {  // a card has focus: its balloon instead of the box
        balloon(name, what, pill, pillC, v);
        noteBox(214, 168);
        return;
    }
    if (rim) roundRect(110, 174, 208, 64, *rim);
    roundRect(112, 176, 204, 60, rgb(0x2c3537));
    label(214, 180, name, kText, 1);
    wrapped(214, 189, 196, what, kJokerGrey);
    noteBox(214, 168);
}

void MainScene::drawShop() {
    drawFelt();
    drawSidebar("", "");
    const int age = int(m_frames - m_shopAt);
    // The sign in the HUD's row_blind (L:637): framed in DYN_UI.MAIN, the sign's caption under it; it drops in from the top.
    const int drop = age < 30 ? -(30 - age) * (30 - age) * 80 / 900 : -leaving() / 3;
    roundRect(4, 4 + drop, 100, 70, dyn(0)), roundRect(6, 6 + drop, 96, 66, kUiBlack);
    for (int k = 0; k < 3; k++) art(kSignArt + int(m_frames / 6) % 4 * 3 + k, 6 + k * kSignCut, 8 + drop, kSignCut, kArtH);
    label(54, 60 + drop, ph_improve_run, rgb(tint::lighten(gc::GOLD, .3)), 1);
    if (m_tray >= m_run.jokers.count + m_run.itemCount) m_tray = m_run.jokers.count + m_run.itemCount - 1;  // one was sold or used
    drawTray(m_leaveAt ? -1 : m_tray);  // what you own stays in the top tray, as at the table; Up reaches it
    const int row = m_tray >= 0 || m_side >= 0 ? -1 : m_row;  // the shop's own cursor, while the tray or sidebar hasn't it
    // Game:update_shop: the shop rises from below (offset.y eased over about 0.5 s), overshooting a little; it drops out again
    const int down = age < 30 ? (30 - age) * (30 - age) * 240 / 900 - juice(age - 18, 3) : leaving();
    if (down) shift(0, down);
    roundRect(110, 62, 208, 190, dyn(0)), roundRect(112, 64, 204, 190, kUiBlack);
    // b_next_round_* (red) and k_reroll (GREEN, grey when you can't pay) on the left, their pips at their right edges
    constexpr int t = kShelfY - 6;  // the top row's top
    box(114, t, 44, 24, kRed, row == 2 && m_at == 1);
    label(134, t + 6, b_next_round_1, kText, 1), label(134, t + 14, b_next_round_2, kText, 1), pip(Pad::Button::Triangle, 161, t + 12);
    box(114, t + 28, 44, 26, m_run.canPay(m_run.rerollCost) ? kLuaGreen : kBgInactive, row == 2 && m_at == 0);
    label(134, t + 31, k_reroll, kText, 1), fitLabel(134, t + 45, fmt("$%d", m_run.rerollCost), kText, 40, 1), pip(Pad::Button::Square, 161, t + 41);
    roundRect(168, t - 1, 146, 60, darken(kPanel)), roundRect(168, t - 2, 146, 60, kPanel);  // the shelf's L_BLACK panel, embossed
    materialize();
    for (int i = 0; i < m_run.shelfCount; i++) {
        const int x = shelfX(i, m_run.shelfCount);
        priceTag(x + kTileW / 2, kShelfY, m_run.cost(m_run.shelf[i]));
        drawOffer(m_run.shelf[i], x, kShelfY, row == 0 && m_at == i);
    }
    const char *name = "", *what = "", *pill = nullptr;
    psyqo::Color pillC{}, var{};
    // Row 2: the Voucher in an L_BLACK panel round a BLACK box, the boosters in theirs
    if (m_run.voucherCount > m_vouchSlots) m_vouchSlots = m_run.voucherCount;
    const int vw = voucherW();
    roundRect(116, kPackY - 4, vw, 64, kPanel), roundRect(118, kPackY - 2, vw - 4, 60, kUiBlack);
    roundRect(120 + vw - 4, kPackY - 4, 314 - 116 - vw, 64, kPanel);
    if (!m_run.voucherCount) {  // the empty area keeps its ante_x_voucher caption (UI_definitions.lua:714), in two lines
        char s[24];
        char n[8];
        snprintf(n, sizeof n, "%d", m_run.ante), snprintf(s, sizeof s, v_ante_x_voucher, n);
        char* sp = nullptr;
        for (char* c = s; *c; c++) if (*c == ' ') sp = c;
        if (sp) *sp = 0;
        label(116 + vw / 2, kPackY + 20, s, kPanel, 1);
        if (sp) label(116 + vw / 2, kPackY + 30, sp + 1, kPanel, 1);
    }
    const int n = shopRow(1);
    for (int i = 0; i < n; i++) {
        const bool on = row == 1 && m_at == i;
        const int x = rowX(i);
        if (i < m_run.voucherCount) {
            const run::Voucher v = m_run.vouchers[i];
            materialize(), m_burnEdge = rgb(gc::SECONDARY_SET_Voucher);
            priceTag(x + kArtW / 2, kVoucherY, m_run.price(10));
            if (on) focusAt(x, kVoucherY, kArtW, kArtH);
            art(kVoucherArt + v, x, kVoucherY, kArtW, kArtH, grey(0x80), turned(shine(kVoucherFx, v), 0, on, v + 1));
            if (on) name = kVoucherNames[v], what = kVoucherTexts[v], pill = k_voucher, pillC = rgb(gc::SECONDARY_SET_Voucher);
            continue;
        }
        const int slot = packAt(i - m_run.voucherCount);
        const run::PackDef p = run::packDef(m_run.packs[slot]);
        const int kind = int(p.kind) * 3 + p.size;
        materialize(), m_burnEdge = rgb(gc::BOOSTER);
        priceTag(x + kPackW / 2, kPackY - 1, m_run.packCost(slot));
        if (on) focusAt(x, kPackY, kPackW, kPackH);
        art(kBoosterArt + m_run.packs[slot], x, kPackY, kPackW, kPackH, grey(0x80), turned(shine(kBoosterFx, slot), 0, on, slot + 60));
        if (on) name = kPackNames[kind], what = kPackTexts[kind], pill = k_booster, pillC = rgb(gc::BOOSTER);
    }
    if (row == 0 && m_at < m_run.shelfCount) {
        const run::Offer& o = m_run.shelf[m_at];
        name = offerName(o), what = offerText(o), pill = pillFor(o, pillC), var = varColour(o);
    }
    if (m_tray >= 0) {
        const run::Offer o = yours(m_tray >= m_run.jokers.count, m_tray >= m_run.jokers.count ? m_tray - m_run.jokers.count : m_tray);
        name = offerName(o), what = offerText(o), pill = pillFor(o, pillC), var = varColour(o);
    }
    if (m_leaveAt) m_fx = -1;
    if (m_fx >= 0) balloon(name, what, pill, pillC, var);
    noteBox(214, 168);
    m_burn = -1;
    if (!using_()) drawFocusTabs(); else m_fx = -1;  // as the table: no tabs while a use plays
    if (const int t = int(m_frames - m_redeemAt); m_redeemed >= 0 && t < 72) {
        if (t >= 30) m_burn = (t - 30) * 256 / 42, m_burnEdge = kOrange;
        const int d = juice(t, 12) * kArtW / 100;
        art(kVoucherArt + m_redeemed, 196 - d / 2, kShelfY - 6 - d / 2, kArtW + d, kArtH + d, grey(0x80), shine(kVoucherFx, m_redeemed));
        m_burn = -1;
        popText(214, kShelfY - 18, kVoucherNames[m_redeemed], rgb(0x2c3537), t, 72);
        if (t < 66) dynaText(214, kShelfY + 46, k_redeemed_ex, kGold, m_redeemAt, 1);
    }
    if (down) shift(0, 0);
    drawTags(299, 200);
    if (const int t = int(m_frames - m_flying.at); m_flying.tile >= 0 && t < 18) {
        const Flying& f = m_flying;
        art(f.tile, f.x0 + (f.x1 - f.x0) * t / 18, f.y0 + (f.y1 - f.y0) * t / 18, kArtW, kArtH, f.tint, f.fx);
    }
}

void MainScene::drawTags(int x, int y, int dx, int dy) {
    for (int k = 0; k < m_run.firedCount; k++) {  // take the ones just used, one 0.4 s after the other
        const run::Tag t = m_run.fired[k];
        uint32_t at = m_screen == Screen::Shop && m_shopAt + 30 > m_frames ? m_shopAt + 30 : m_frames;  // once the shop is up
        for (const FiredTag& f : m_fired) if (f.at && f.at + 24 > at) at = f.at + 24;
        for (FiredTag& f : m_fired) {
            if (f.at) continue;
            f = {int8_t(t), at, {}};
            snprintf(f.text, sizeof(f.text), "%s", kTagNames[t]);  // shortcut: the Tag's name when no note says what it did
            for (int i = 0; i < m_run.noteCount; i++)
                if (const run::Note& n = m_run.notes[i]; n.who != kTagNames[t]) continue;
                else if (n.what) snprintf(f.text, sizeof(f.text), "%s", n.what);
                else snprintf(f.text, sizeof(f.text), "+$%d", n.money);
            if (t == run::TG_18) snprintf(f.text, sizeof(f.text), "+");  // its '+' note
            f.nope = t == run::TG_02 && m_run.rareWasted;
            if (f.nope) snprintf(f.text, sizeof(f.text), "%s", kTagNopeText);
            break;
        }
    }
    m_run.firedCount = 0, m_run.rareWasted = false;
    int n = 0;
    for (int i = 0; i < m_run.tagCount; i++) art(kTagArt + m_run.tags[i].id, x + n * dx, y + n * dy, 17, 17), n++;
    for (FiredTag& f : m_fired) {
        if (!f.at) continue;
        const int t = int(m_frames - f.at), yy = y + n * dy, xx = x + n * dx;
        n++;
        if (t >= 42) { f.at = 0; continue; }
        art(kTagArt + f.id, xx, yy, 17, 17);
        if (t >= 24) {
            const int w = textW(f.text) + 8;
            coverText(xx + 17 - w, yy - 2, w, 21, f.text, kGold, rgb(0x2c3537), t - 24);
        }
    }
}

void MainScene::onShopEvent(const Pad::Event& e) {
    using B = Pad::Button;
    if (sideEvent(e)) return;
    // Up from the cards reaches your Jokers and consumables (the table's tray, R1 use, L1 sell); Down comes back.
    if (m_tray >= 0 && e.button != B::Square && e.button != B::Triangle) {
        const int dir = e.button == B::Left ? -1 : e.button == B::Right ? 1 : 0;
        if (e.button == B::Down) {  // to the first card for sale; else the first pack; else the Voucher; else Next Round
            m_tray = -1;
            if (shopRow(0)) m_row = 0, m_at = 0;
            else if (packsLeft()) m_row = 1, m_at = m_run.voucherCount;
            else if (m_run.voucherCount) m_row = 1, m_at = 0;
            else m_row = 2, m_at = 1;
        }
        else trayEvent(e, dir);
        return;
    }
    // The original's layout: b_next_round_* over k_reroll, left of the cards. Left off the cards' first reaches k_reroll,
    // Up from it b_next_round_*, and Right from either goes back to the cards.
    // Left off the buttons reaches the sidebar's b_run_info_* (the nearer of its two). Not off the Voucher row: with the shelf
    // sold that would leave the buttons out of reach.
    if (m_row == 2) {
        if (e.button == B::Up) { if (m_at == 0) m_at = 1; else if (m_run.jokers.count + m_run.itemCount) m_tray = 0; }  // Next Round: up to the Jokers
        if (e.button == B::Down) { if (m_at == 1) m_at = 0; else if (shopRow(1)) m_row = 1, m_at = 0; }  // Reroll: down to the Voucher (or first pack)
        if (e.button == B::Right) m_row = shopRow(0) ? 0 : 1, m_at = 0;
        if (e.button == B::Left) m_side = 0;
    } else {
        if (e.button == B::Up) { if (m_row == 1 && shopRow(0)) m_row = 0; else if (m_run.jokers.count + m_run.itemCount) m_tray = 0; }
        if (e.button == B::Down && m_row == 0 && shopRow(1)) m_row = 1;
        if (e.button == B::Left) { if (m_at > 0) m_at--; else m_row = 2, m_at = 0; }
        if (e.button == B::Right) m_at++;
    }
    // docs/controls.md: R1 buys, redeems or opens what has focus, L1 buys and uses it; X presses the buttons row;
    // Square rerolls and Triangle leaves from anywhere (the cursor comes back after a reroll).
    const bool now = e.button == B::L1 && m_row == 0;
    bool go = (e.button == B::R1 && m_row < 2) || now || (e.button == B::Cross && m_row == 2);
    const int8_t wasRow = int8_t(m_row), wasAt = int8_t(m_at);
    if (e.button == B::Square || e.button == B::Triangle) m_row = 2, m_at = e.button == B::Triangle, go = true;
    struct Back { MainScene* s; int8_t row, at; bool on; ~Back() { if (on && s->m_screen == Screen::Shop) s->m_row = row, s->m_at = at; } }
        back{this, wasRow, wasAt, e.button == B::Square && wasRow != 2};
    if (go && m_at < shopRow(m_row)) {
        m_run.noteCount = 0, m_noteT = 1;
        if (m_row == 0) {
            if (m_run.canBuy(m_at, now)) {
                const run::Offer o = m_run.shelf[m_at];
                const int jokers = m_run.jokers.count, items = m_run.itemCount, from = shelfX(m_at, m_run.shelfCount) + (kTileW - kArtW) / 2;
                const int had = m_run.money;
                const int paid = m_run.cost(o);
                if (now) {  // bought to use at once: the price goes first, then the card pays, each with its own pop
                    useBefore(o.set, o.id, from, kShelfY, nullptr, 0, false), m_use.money = had - paid;
                    if (paid) sound.play(snd::kCoin1), m_heardMoney = had - paid;
                }
                m_run.buy(m_at, m_seeds, now), sound.play(snd::kCard1);
                if (now) useAfter();
                m_book.add(prof::kShopDollarsSpent, paid);
                m_book.add(o.set == run::Set::Tarot ? prof::kTarotsBought : o.set == run::Set::Planet ? prof::kPlanetsBought : prof::kPlayingCardsBought,
                           o.set == run::Set::Tarot || o.set == run::Set::Planet || o.set == run::Set::Card);
                const int row = m_run.jokers.count > jokers ? 0 : m_run.itemCount > items ? 1 : -1, n = row ? m_run.itemCount : m_run.jokers.count;
                if (row >= 0 && offerArt(o) >= 0)  // it went to a row of yours, not into the deck or used at once
                    m_flying = {int16_t(offerArt(o)), int16_t(from), kShelfY, int16_t(trayX(row, n - 1)), 5,
                                int16_t(row), int16_t(n - 1), m_frames, o.set == run::Set::Joker ? jokerTint(o.joker) : grey(0x80),
                                o.set == run::Set::Joker ? fx(o.joker) : Fx{}};
            }
        } else if (m_row == 1 && m_at < m_run.voucherCount) {
            const int v = m_run.vouchers[m_at];
            const int had = m_run.money;
            if (m_run.redeem(m_at, m_seeds)) m_redeemed = int8_t(v), m_redeemAt = m_frames, m_book.add(prof::kShopDollarsSpent, had - m_run.money), m_book.add(prof::kVouchersBought),
                 m_book.add(prof::kBlankRedeems, v == run::VO_23), m_book.redeemed(v);
        } else if (m_row == 1) {
            if (const int slot = packAt(m_at - m_run.voucherCount); m_run.canPay(m_run.packCost(slot))) saveRun(Screen::Shop, slot);
            const int i = m_at, n = shopRow(1), tile = kBoosterArt + m_run.packs[packAt(m_at - m_run.voucherCount)];
            if (const int had = m_run.money; m_run.openPack(packAt(m_at - m_run.voucherCount), m_seeds)) {
                m_book.add(prof::kShopDollarsSpent, had - m_run.money);
                openedPack(Screen::Shop);
                m_packTile = int16_t(tile), m_packX = int16_t(rowX(i) + (kPackW - kArtW) / 2);
                (void)n;
                return;
            }
        } else if (m_at == 0) {
            run::Offer old[run::Run::kMaxShelf];
            const int n = m_run.shelfCount;
            for (int i = 0; i < n; i++) old[i] = m_run.shelf[i];
            const int had = m_run.money;
            if (m_run.reroll(m_seeds)) {
                sound.play(snd::kCoin2), sound.play(snd::kOther1);
                m_book.add(prof::kShopRerolls), m_book.add(prof::kShopDollarsSpent, had - m_run.money);  // the old cards burn away first; the new ones burn in once they mostly have
                for (int i = 0; i < n; i++)
                    if (offerArt(old[i]) >= 0) dissolve(offerArt(old[i]), shelfX(i, n) + (kTileW - kArtW) / 2, 8, old[i].set == run::Set::Joker ? jokerTint(old[i].joker) : grey(0x80));
                saveRun(Screen::Shop), m_appearAt = m_frames + 12;
            }
        } else {
            leave(&MainScene::leaveShop);
            return;
        }
    }
    while (!shopRow(m_row)) m_row++;
    if (m_at >= shopRow(m_row)) m_at = shopRow(m_row) - 1;
}

void MainScene::leaveShop() { m_run.leaveShop(m_seeds), toBlindSelect(); }
// The next blind's select screen, once the Tags that act there have: those that open a pack do it first.
void MainScene::toBlindSelect() {
    if (m_screen != Screen::BlindSelect) m_blindAt = m_frames, jiggle(3);  // not again after a skip
    m_screen = Screen::BlindSelect, m_cursor = 0, m_tray = -1, m_handCount = 0, m_noteT = 1;
    saveRun(Screen::BlindSelect);
    if (m_run.blindTag(m_seeds)) openedPack(Screen::BlindSelect);
}

void MainScene::saveRun(Screen screen, int opening) {
    m_run.discoveries = uint16_t(m_book.newCollection);  // the profile counts them; the run keeps them for Continue
    m_savedSize = save::write(m_saved, m_run, m_seeds, buildId(), {.deck = uint8_t(m_deck), .screen = uint8_t(screen), .opening = int8_t(opening), .tut = m_tut});
    if (!m_savedSize) m_cardError = "run too long";  // can't be: save::kMax holds the most a run can be
    m_unsaved = m_savedSize > 0;
    writeSave();
}
// Puts the last save on the card in slot 1, a few frames at a time. One asked for meanwhile follows when it is done.
void MainScene::writeSave() {
    // Waits for the cards to stop moving, so that a hand on its way isn't saved many times over.
    if (!m_unsaved || !viewer.m_files.isIdle() || m_diffBusy || !settled()) return;
    m_unsaved = false;
    const int size = m_savedSize ? m_savedSize : int(sizeof(save::Head));  // 0: loseSave's head, still to write
    if (m_chainLen && m_chainLen == blocks(size)) {  // the file keeps its blocks: rewrite only the sectors that differ
        psyqo::SIO0Bus::acquire();
        m_cardWhat = "run write, changed sectors";
        m_diffBusy = true, m_diffAt = m_diffCount = 0, m_diffSize = size;
        diffStep();
        return;
    }
    m_chainLen = 0;
    __builtin_memcpy(m_writing, m_saved, size);
    auto& icon = cardIcon(1, 0x001f);
    for (int i = 0; i < 128; i++) icon.pixels[0][i] = i < 8 || i >= 120 ? 0x11 : i % 8 == 0 ? 0x21 : i % 8 == 7 ? 0x12 : 0x22;  // a red card
    m_writes++, m_cardWhat = "run write, whole file";
    viewer.m_files.writeFile(psyqo::MemoryCard::Port::Port0, kSaveName, "PSX port run", icon, m_writing, size, [this](psyqo::MemoryCard::Error e) {
        m_writes--;
        m_cardError = e == psyqo::MemoryCard::Error::OK ? nullptr : psyqo::MemoryCard::errorMessage(e);
        LOG("saved %d bytes: %s", m_savedSize, psyqo::MemoryCard::errorMessage(e));
        if (e != psyqo::MemoryCard::Error::OK) return;
        m_cardSize = m_savedSize ? m_savedSize : int(sizeof(save::Head));
        psyqo::SIO0Bus::acquire();
        m_diffBusy = true, m_cardWhat = "directory read";
        readDir(0);  // the file may have moved: find its blocks again
    });
}
// The card's directory, sectors 1 to 15, one a call; then the chain of blocks of our file.
void MainScene::readDir(int frame) {
    if (frame < 15) {
        viewer.m_card.readSector(psyqo::MemoryCard::Port::Port0, uint16_t(1 + frame), m_dir[frame], [this, frame](psyqo::MemoryCard::Error e) {
            if (e == psyqo::MemoryCard::Error::OK) return readDir(frame + 1);
            psyqo::SIO0Bus::release(), m_diffBusy = false;  // m_chainLen stays 0: the next save is a whole one
        });
        return;
    }
    auto ours = [](const uint8_t* name) {
        for (int i = 0; i < 21; i++) if (name[i] != uint8_t(kSaveName[i])) return false; else if (!name[i]) return true;
        return false;
    };
    int b = 0, n = 0;
    for (int i = 0; i < 15; i++) if (m_dir[i][0] == 0x51 && ours(m_dir[i] + 0x0a)) b = i + 1;
    while (b >= 1 && b <= 15 && n < 15) {
        m_chain[n++] = uint8_t(b);
        const int next = m_dir[b - 1][8] | m_dir[b - 1][9] << 8;
        b = next == 0xffff ? -1 : next + 1;
    }
    m_chainLen = uint8_t(b == -1 && n == blocks(m_cardSize) ? n : 0);
    LOG("save file in %d blocks, from block %d", m_chainLen, m_chain[0]);
    psyqo::SIO0Bus::release(), m_diffBusy = false;
}
// The next sector of the save that differs from the card's copy (m_writing), written; then the one after.
void MainScene::diffStep() {
    while (m_diffAt * 128 < m_diffSize && !__builtin_memcmp(m_saved + m_diffAt * 128, m_writing + m_diffAt * 128, 128)) m_diffAt++;
    if (m_diffAt * 128 >= m_diffSize) {
        LOG("saved %d bytes, %d sectors changed", m_diffSize, m_diffCount);
        psyqo::SIO0Bus::release(), m_diffBusy = false;
        return;
    }
    __builtin_memcpy(m_sector, m_saved + m_diffAt * 128, 128);  // m_saved may change meanwhile: the next save catches up
    const int f = kHeaderFrames + m_diffAt;
    viewer.m_card.writeSector(psyqo::MemoryCard::Port::Port0, uint16_t(m_chain[f / 64] * 64 + f % 64), m_sector, [this](psyqo::MemoryCard::Error e) {
        if (e != psyqo::MemoryCard::Error::OK) {  // the next save is a whole one
            m_cardError = psyqo::MemoryCard::errorMessage(e), m_chainLen = 0, m_unsaved = true;
            psyqo::SIO0Bus::release(), m_diffBusy = false;
            return;
        }
        __builtin_memcpy(m_writing + m_diffAt * 128, m_sector, 128);
        m_diffAt++, m_diffCount++;
        diffStep();
    });
}
// The run is over. The card's copy goes too: overwritten, as a delete would have to wait for a write under way.
void MainScene::loseSave() {
    save::Head h = {.magic = {'B', 'J', 'R', 'N'}, .build = buildId(), .tut = m_tut};  // no run after it, so check() fails
    __builtin_memcpy(m_saved, &h, sizeof(h));
    m_savedSize = sizeof(save::Head), m_unsaved = true;
    writeSave();
    m_savedSize = 0;
}
void MainScene::loadSave() {
    m_book.fresh();
    viewer.m_files.readFile(psyqo::MemoryCard::Port::Port0, kSaveName, m_writing, save::kMax, &m_readSize, [this](psyqo::MemoryCard::Error e) {
        readProfile();
        save::Head h;
        if (e != psyqo::MemoryCard::Error::OK || m_savedSize) return;
        if (save::check(m_writing, buildId(), h)) __builtin_memcpy(m_saved, m_writing, h.size), m_savedSize = int(h.size);
        if (!__builtin_memcmp(h.magic, "BJRN", 4) && h.build == buildId() && TUTORIAL) m_tut = h.tut;
        LOG("save read: %s, %d bytes", psyqo::MemoryCard::errorMessage(e), m_savedSize);
    });
}
// Only a card that answers and has no profile file gets a fresh one: any other failure may hide a real profile, and writing
// would lose it. A card that fails is asked again every 2 s; a file we can't make sense of (damaged, or a newer layout) is
// left alone and the profile isn't saved.
void MainScene::readProfile() {
    m_profRetryAt = 0;
    viewer.m_files.readFile(psyqo::MemoryCard::Port::Port0, kProfileName, profBuf(), kProfBufSize, &m_profRead, [this](psyqo::MemoryCard::Error e) {
        LOG("profile read: %s", psyqo::MemoryCard::errorMessage(e));
        const bool none = e == psyqo::MemoryCard::Error::FileNotFound;
        if (e == psyqo::MemoryCard::Error::OK && !m_book.read(profBuf())) { m_cardError = "profile unreadable"; return; }
        if (e != psyqo::MemoryCard::Error::OK && !none) { m_profRetryAt = m_frames + 120; return; }
        if (none) m_book.dirty = true;  // this session's, from a fresh book
        m_profLoaded = true, m_clutDirty = true;  // its b_high_contrast_cards choice
    });
}
void MainScene::resumeRun() {
    save::Head h;
    if (!save::read(m_saved, m_run, m_seeds, buildId(), h)) return;
    m_deck = h.deck, m_runCode = seedcode::fromSeed(m_seeds.seed);
    m_book.off = m_run.seeded || m_run.challenge != run::kNoChallenge, m_book.seeded = m_run.seeded, m_book.newCollection = m_run.discoveries, m_book.maxJokers = m_run.jokers.count;
    m_book.unlockJoker(run::J_114);  // continue_game
    m_handCount = m_playedCount = m_scoreT = m_endT = m_noteT = m_row = m_at = 0;
    if (Screen(h.screen) == Screen::BlindSelect) { toBlindSelect(); return; }
    if (Screen(h.screen) == Screen::CashOut) { m_screen = Screen::CashOut, m_cashAt = m_frames; return; }
    m_screen = Screen::Shop, m_row = shopRow(0) ? 0 : shopRow(1) ? 1 : 2;
    if (h.opening >= 0 && m_run.openPack(h.opening, m_seeds)) openedPack(Screen::Shop);  // the same cards again
}

void MainScene::openedPack(Screen from) {
    m_book.discover(prof::kBooster, m_run.pack);
    m_packFrom = from, m_screen = Screen::Pack, m_row = m_at = m_handCount = 0, m_noteT = 1, jiggle(3), m_appearAt = m_frames, m_packTile = -1;
    const run::PackKind kind = run::packDef(m_run.pack).kind;
    startMotes(int(kind));
    if (kind != run::PackKind::Arcana && kind != run::PackKind::Spectral) return;
    for (int n = m_run.drawCount(0); n > 0 && m_handCount < kHand; n--) {
        m_picked[m_handCount] = false;
        const int c = m_hand[m_handCount++] = m_run.pile[--m_run.deckLeft];
        m_run.cards[c].faceDown = m_run.drawnFaceDown(m_run.cards[c], false, m_seeds);  // the Voucher's face-down rule; no boss is in play here
    }
    sortHand();
    for (int i = 0; i < m_handCount; i++) m_mo[m_hand[i]] = {int16_t(290 * 16), int16_t(192 * 16), 0, 0, uint8_t(i * 4), false, true};  // dealt one by one
}
void MainScene::leavePack(bool skipped) {
    m_run.closePack(skipped, m_hand, m_handCount);
    m_grab = false;
    if (m_moteKind >= 0) m_motesOutAt = m_frames;  // end_consumeable: the layer fades out over 1 s after the pack goes
    m_handCount = m_row = m_at = 0;
    if (m_packFrom == Screen::BlindSelect) toBlindSelect();
    else m_screen = Screen::Shop, m_row = shopRow(0) ? 0 : shopRow(1) ? 1 : 2, saveRun(Screen::Shop);
}

void MainScene::drawPack() {
    drawFelt();
    drawSidebar("", "");
    // The pack's header (common_events.lua:317) in its DYN_UI.MAIN rim, kept in the sidebar at 4:3; Skip under it.
    const psyqo::Color packRim = bgNow().rim;
    roundRect(4, 8, 100, 44, packRim), roundRect(6, 10, 96, 40, kUiBlack);
    const char* kind = kPackNames[int(run::packDef(m_run.pack).kind) * 3];  // no Jumbo / Mega in the header
    label(54, 15, kind, kText, textW(kind, 2, true) <= 92 ? 2 : 1, true);
    label(54, 31, fmt("%s %d", k_choose, m_run.choices), kText, 2, true);
    box(40, 56, 29, 19, kGrey, false);
    label(54, 60, b_skip, kText, 2, true), pip(Pad::Button::Triangle, 54, 78);
    drawTags(299, 219, -18, 0);
    drawTray(m_row == 2 ? m_at : -1);  // the Jokers and consumables stay in view, to sell or use while choosing
    const int pt = packAge(), n = m_run.offerCount, hand = m_handCount ? 1 : 0;
    // The offers in the middle, bigger than in the shop; above the hand when there is one.
    const int ow = kArtW * 5 / 4, oh = kArtH * 5 / 4, oy = hand ? 60 : 78;
    const int ostep = n > 1 && (200 - ow) / (n - 1) < ow + 6 ? (200 - ow) / (n - 1) : ow + 6, ox = 214 - (ostep * (n - 1) + ow) / 2;
    if (pt < kPackShake) {  // the pack, where it stood in the shop
        const int g = pt < 24 ? juice(pt, 12) : 15 * (pt - 24) / (kPackShake - 24), w = kArtW + kArtW * g / 100, h = kArtH + kArtH * g / 100;
        const int amp = pt < 24 ? 0 : 1 + 3 * (pt - 24) / (kPackShake - 24), sx = isin(int(m_frames) * 700) * amp / 4096, sy = icos(int(m_frames) * 910) * amp / 4096;
        art(m_packTile, m_packX + kArtW / 2 - w / 2 + sx, kPackY + kArtH / 2 - h / 2 + sy, w, h);
        if (pt >= 24) spark(m_packX + kArtW / 2, kPackY + kArtH / 2, kArtW / 2, kArtH / 2, kText, 20);
        if (pt == kPackShake - 1) for (int k = 0; k < 12; k++) spark(m_packX + kArtW / 2, kPackY + kArtH / 2, 4, 4, kText, 40);  // the burst
    } else {
        const uint32_t at = m_appearAt;
        m_appearAt = at + kPackShake, materialize(), m_appearAt = at;
        const int f = pt - kPackShake >= kPackGlide ? 256 : (pt - kPackShake) * 256 / kPackGlide, e = 256 - (256 - f) * (256 - f) / 256;  // eased out
        for (int i = 0; i < n; i++) {
            const run::Offer& o = m_run.offers[i];
            const bool sel = m_row == 0 && m_at == i && f == 256;
            const int px = m_packX, x = px + (ox + i * ostep - px) * e / 256, y = kPackY + (oy - (sel ? 4 : 0) - kPackY) * e / 256 - useSlide();
            if (sel) outline(x, y, ow, oh), focusAt(x, y, ow, oh);
            burnColour(o);
            if (o.set == run::Set::Card) runCard(o.card, x + ow / 2, y + oh / 2, ow, oh, 0, cardTint(o.card), fx(o.card, 0, sel));
            else if (o.set == run::Set::Joker) art(jokerArt(o.joker.id), x, y, ow, oh, jokerTint(o.joker), fx(o.joker, 0, sel));
            else art(itemArt(o.set, o.id), x, y, ow, oh, grey(0x80), turned(itemFx(o.set), 0, sel, 60 + i));
        }
        m_burn = -1;
    }
    // The hand comes from the pile only once the pack has burst, as the game draws it after opening.
    const int hstep = m_handCount > 1 ? (200 - kSmallW) / (m_handCount - 1) : 0;
    for (int i = 0; pt >= kPackShake && i < m_handCount; i++) {
        const int step = hstep > 26 ? 26 : hstep, tx = 114 + (200 - (step * (m_handCount - 1) + kSmallW)) / 2 + i * step;  // centred, as the table's
        if (madeHidden(m_hand[i])) { m_mo[m_hand[i]] = {int16_t(tx * 16), int16_t(128 * 16), 0, 0, 0, false}; continue; }
        // align_cards for a pack's hand: twice the table's fan, and a squared arc
        const int spread = 2 * i - m_handCount + 1, arc = 676 * spread * spread / (100 * m_handCount * m_handCount), was = m_mo[m_hand[i]].x / 16;
        const bool sel = m_row == 1 && m_at == i && !using_();
        const Hold hd = hold(sel);  // held: rises like a picked card, unless it's moving (it keeps its height), and rocks
        const auto p = glide(m_hand[i], gapHeld() ? was : tx, (m_picked[i] || (hd.grow && !m_grabMoved) ? 118 : 128) - (sel && !hd.grow && !m_under ? 2 : 0) + arc);  // the cursor's 2 px
        run::Card keep{};
        keep.rank = 0;
        int grow = 0;
        const int fw = useCard(m_hand[i], keep, grow);  // a use's change: the flip, or the pop
        int eighths;
        const run::Card c = shown(m_hand[i], eighths);
        grow += hd.grow;
        const int w = kSmallW + kSmallW * grow / 100, h = kSmallH + kSmallH * grow / 100;
        const int cx = p.x + hd.dx + kSmallW / 2, cy = p.y + kSmallH / 2 + floatY(tx), rot = 65 * spread / m_handCount + lean(m_hand[i]) + hd.turn * 2;
        Fx f = fx(c, 0, sel);
        f.still = true;  // no sway nor tilt, as the table's hand
        runCard(c, cx, cy, w * fw / 256 * eighths / 8, h, rot, cardTint(c), f);
        if (sel) handFlash(c, f, cx, cy, w * fw / 256 * eighths / 8, h, rot);
        if (keep.rank) m_run.cards[m_hand[i]] = keep;
        m_burn = -1;
    }
    const bool offer = m_row == 0 && m_at < n, joker = m_row == 2 && m_at < m_run.jokers.count + m_run.itemCount, item = m_at >= m_run.jokers.count;
    static run::Offer mine;
    if (joker) mine = yours(item, item ? m_at - m_run.jokers.count : m_at);
    if (m_fx >= 0) {  // the focused card's balloon; no info box
        psyqo::Color pillC{};
        const char* pill = offer ? pillFor(m_run.offers[m_at], pillC) : joker ? pillFor(mine, pillC) : nullptr;
        if (offer || joker) balloon(offerName(offer ? m_run.offers[m_at] : mine), offerText(offer ? m_run.offers[m_at] : mine), pill, pillC, varColour(offer ? m_run.offers[m_at] : mine));
    }
    m_burn = -1;
    drawFocusTabs();
}

void MainScene::onPackEvent(const Pad::Event& e) {
    if (packAge() < kPackShake + kPackGlide) return;  // input waits for the opening, as stop_use() does
    if (e.button == Pad::Button::Triangle) { leavePack(true); return; }
    const int dir = e.button == Pad::Button::Left ? -1 : e.button == Pad::Button::Right ? 1 : 0;
    if (dir && m_grab && m_row) { moveHeld(m_at, dir, m_row == 2); return; }  // hold X, as at the table (row 2: the Jokers)
    if (e.button == Pad::Button::Up || e.button == Pad::Button::Down) m_grab = false;
    if (e.button == Pad::Button::Up) m_row = m_row == 1 ? 0 : m_run.jokers.count + m_run.itemCount ? 2 : 0;
    if (e.button == Pad::Button::Down) m_row = m_row == 2 ? 0 : m_handCount ? 1 : 0;
    if (m_row == 1 && dir && m_handCount) m_at = (m_at + dir + m_handCount) % m_handCount;  // the hand wraps at the ends, as the table's
    else if (e.button == Pad::Button::Left && m_at > 0) m_at--;
    else if (e.button == Pad::Button::Right) m_at++;
    const int n = m_row == 2 ? m_run.jokers.count + m_run.itemCount : m_row ? m_handCount : m_run.offerCount;
    if (m_at >= n) m_at = n ? n - 1 : 0;
    if (m_row == 2 && (e.button == Pad::Button::L1 || e.button == Pad::Button::R1) && n) {  // the tray's: L1 sells, R1 uses (docs/controls.md)
        m_tray = m_at, trayEvent(e, 0), m_at = m_tray < 0 ? 0 : m_tray, m_row = m_tray < 0 ? 0 : 2, m_tray = -1;
        return;
    }
    if (e.button == Pad::Button::Circle && m_row == 1) { for (int i = 0; i < m_handCount; i++) if (m_picked[i] && !m_run.cards[m_hand[i]].forced) togglePick(i); return; }
    if (m_row && e.button == Pad::Button::Cross && n) { grab(m_row == 1 ? m_at : -1); return; }
    if (e.button != Pad::Button::R1 || !n || m_row != 0) return;
    m_grab = false;
    uint8_t ids[kHand], before[kHand];
    const int picked = picks(ids), count = m_handCount;
    if (!m_run.canTake(m_at, m_handCount, ids, picked)) return;
    for (int i = 0; i < count; i++) before[i] = m_hand[i];
    const run::Offer o = m_run.offers[m_at];
    auto take = [&] { m_run.takeOffer(m_at, m_hand, m_handCount, ids, picked, m_seeds); };
    if (o.set == run::Set::Tarot || o.set == run::Set::Planet || o.set == run::Set::Spectral) {
        const int n = m_run.offerCount, ow = kArtW * 5 / 4, oy = m_handCount ? 60 : 78;  // where drawPack has it
        const int ostep = n > 1 && (200 - ow) / (n - 1) < ow + 6 ? (200 - ow) / (n - 1) : ow + 6, ox = 214 - (ostep * (n - 1) + ow) / 2;
        useBefore(o.set, o.id, ox + m_at * ostep, oy, ids, picked, false), take(), useAfter();
    } else take(), m_noteT = 1, sound.play(snd::kCard1, q(0.8), q(0.6)), sound.play(snd::kGeneric1);
    handChanged(before, count);
    if (!m_run.choices || !m_run.offerCount) { if (using_()) m_use.close = true; else leavePack(false); }
    else if (m_at >= m_run.offerCount) m_at = m_run.offerCount - 1;
}

// After a card was used: nothing stays picked, and cards that weren't there come from the pile.
void MainScene::handChanged(const uint8_t* before, int count) {
    if (using_() && !m_use.goneN && !m_use.madeN) { m_use.settle = true; return; }  // the picks drop, and the hand sorts, at its end
    for (int i = 0; i < kHand; i++) m_picked[i] = false, m_lift[i] = m_liftVel[i] = m_juice[i] = 0;
    for (int i = 0; i < m_handCount; i++) {
        bool there = false;
        for (int k = 0; k < count; k++) there |= before[k] == m_hand[i];
        if (!there) m_mo[m_hand[i]] = {int16_t(287 * 16), int16_t(189 * 16), 0, 0, 0, !using_(), !using_()};  // a use's made cards burn in at their slot
        m_picked[i] = m_run.cards[m_hand[i]].forced;
    }
    sortHand();
}

// The Jokers and consumables along the top, as on the table; sel outlines a Joker.
void MainScene::drawTray(int sel) {
    constexpr int kLeft = 112, kRight = 316;
    // Jokers on the left of the top row, consumables on the right, as in the game; values over the art's foot.
    roundRect(kLeft, 3, 152, 52, kArea);  // CardArea: 10% black over the felt
    roundRect(kLeft + 154, 3, kRight - kLeft - 154, 52, kArea);
    const run::Jokers& jokers = shownJokers();  // one that wore out stays until its turn is shown
    const int noteK = noteJoker(), noteAge = (m_noteT - 1) % kNoteTime;
    if (const bool down = jokers.count && jokers.list[0].faceDown; !m_jokersFlip && down != m_jokersBack) m_jokersFlip = 16;
    else if (m_jokersFlip && --m_jokersFlip == 8) m_jokersBack = down;
    const int outroK = (m_outroT - 1) / kNoteTime, outroAge = (m_outroT - 1) % kNoteTime, outroAt = m_outroT ? outroNote(outroK) : -1;
    text(kLeft + 4, 56, fmt("%d/%d", jokers.count, m_run.jokerSlots()), kText, 1);
    const run::Beat* turn = beatNow();
    const bool squeezed = jokers.count > 1 && (148 - kArtW) / (jokers.count - 1) < kArtW;  // overlapping: only the focused or busy one's words
    const int selJ = sel < jokers.count ? sel : -1;  // the focused Joker goes on top of the others
    for (int pass = 0; pass < 2; pass++) for (int k = 0; k <= jokers.count; k++) {  // the art, then the words over it all
        const int i = k < jokers.count ? k : selJ;
        if ((k < jokers.count && i == selJ) || i < 0) continue;
        const bool mine = turn && turn->joker && turn->index == i;
        const run::Note* said = outroAt >= 0 && m_run.notes[outroAt].joker == i ? &m_run.notes[outroAt] : noteK == i ? &m_run.notes[(m_noteT - 1) / kNoteTime] : nullptr;  // its end_of_round beat, or a note
        const int sayAge = noteK == i ? noteAge : outroAge;
        if (pass && squeezed && !mine && !said && i != sel) continue;  // no words: skip the rest, as 64 of them cost a frame
        run::Joker j = jokers.list[i];
        if (m_outroT && j.leaving) {  // gone once its last note is shown
            bool later = false;
            for (int k = outroK; outroNote(k) >= 0; k++) later |= m_run.notes[outroNote(k)].joker == i;
            if (!later) continue;
        }
        if (flying(0, i)) continue;  // still gliding in from the shelf
        const int x = kLeft + 2 + (jokers.count > 1 && i * (148 - kArtW) / (jokers.count - 1) < 38 * i ? i * (148 - kArtW) / (jokers.count - 1) : 38 * i), y = 5, cx = x + kArtW / 2, ut = useT();  // trayX's
        int popped = 0;  // a use's beat on it: made (hidden, then burning in), or its edition popping
        if (ut < kNoBeat && j.age == m_use.newAge) {
            if (ut < m_use.pop) continue;
            if (ut < m_use.pop + 36) m_burn = 256 - (ut - m_use.pop) * 256 / 36, m_burnEdge = rarityColour(j.id);
        }
        if (ut < kNoBeat && j.age == m_use.popAge) {
            if (ut < m_use.pop) j.edition = m_use.popOld;
            else popped = useJuice(ut - m_use.pop, 30);
        }
        if (const int step = squeezed ? (148 - kArtW) / (jokers.count - 1) : kArtW, neg = fx(j).ed == kNegativeFx;
            !pass && squeezed && i != selJ && i != jokers.count - 1 && !mine && !said && !popped && m_burn < 0 && !j.faceDown &&
            (step <= 3 || (jokers.count > 16 && !artResident(neg ? jokerArt(j.id) | kNegative : jokerArt(j.id))))) {
            // Covered, showing no more than its edge, or in a crowd with its art not in VRAM: that edge as a strip, so 64 Jokers don't push
            // the 42 art slots round every frame. shortcut: no other edition or debuff on a strip; give the tray its own slots if that shows
            rect(x, y, step, kArtH, rgb(neg ? 0x211919 : 0xdee6e6)), rect(x + 1, y + 1, step - 1, kArtH - 2, grey(neg ? 0 : 0xff));
            continue;
        }
        if (!pass) {
            const Hold hd = hold(i == sel);
            if (said && m_outroT && j.leaving && outroAge == kNoteTime - 1) {  // its last note: k_extinct_ex, k_eaten_ex...
                bool last = true;
                for (int k = outroK + 1; outroNote(k) >= 0; k++) last &= m_run.notes[outroNote(k)].joker != i;
                if (last && eaten(said->what)) burn(jokerArt(j.id), x, y, jokerTint(j), kArtW, kArtH, {}, true), sound.play(snd::kTarot1);
                else if (last) dissolve(jokerArt(j.id), x, y, jokerTint(j));
            }
            const int ka = kickAge(m_kickJ[i]);  // its shake, on real time (F1)
            const int d = ka < 24 ? juice(ka, 24) : popped ? popped : hd.grow ? hd.grow : waitPulse(j), w = kArtW + kArtW * d / 100, h = kArtH + kArtH * d / 100;
            const int kick = ka < 24 ? juiceTurn(ka, 13) : hd.turn;
            const int rot = kick * 2 + 16 * (2 * i - jokers.count + 1) / jokers.count + sway(x);  // align_cards (cardarea.lua:512), half the hand's
            if (i == sel) outline(cx - w / 2, y + kArtH / 2 - h / 2, w, h), focusAt(x, y, kArtW, kArtH);
            const int e = !m_jokersFlip ? 8 : m_jokersFlip > 8 ? m_jokersFlip - 8 : 8 - m_jokersFlip;
            if (m_jokersBack) runCard(m_backCard, cx, y + kArtH / 2, w * e / 8, h, rot, grey(0x80), {});
            else art(jokerArt(j.id), cx - w * e / 16 + hd.dx, y + kArtH / 2 - h / 2 + hd.dy, w * e / 8, h, jokerTint(j), turned(fx(j, kick, i == sel), rot));
            m_burn = -1;
            continue;
        }
        m_burn = -1;
        const bool again = m_sweepK >= 0 && m_sweepK < m_handCount && m_endT && againFrom(m_sweepK, m_sweepRep) == i;  // the held-card retrigger Joker's repeat of a held card
        if (j.faceDown || (squeezed && !mine && !said && !again && i != sel)) continue;
        // What it wants this round, for those that pick something.
        if (j.id == run::J_060) label(cx, y + 30, kHandNames[j.wants], kText, 1);
        if (j.id == run::J_099 || j.id == run::J_103) label(cx, y + 30, kSuitNames[j.id == run::J_099 ? m_run.ancientSuit : m_run.castleSuit], kText, 1);
        if (j.id == run::J_127) label(cx, y + 30, fmt("%s %c", kRankNames[m_run.idolRank - 2], "HCDS"[m_run.idolSuit]), kText, 1);
        const run::Answer& a = j.stored;
        const psyqo::Color grown = kGold;
        if (again) statusText(cx, y + kArtH + 1, k_again_ex, kRed, kNoteTime - m_endT, kNoteTime);
        else if (mine && turn->alsoCard < 0) beatLabel(cx, y + kArtH + 1, *turn, 1);  // one on a card says it over the card  // just under the Joker, as the original
        else if (said) statusText(trayCx(cx, noteWords(*said)), y + kArtH + 1, noteWords(*said), said->what ? kRed : kGold, sayAge, kNoteTime);
        else if (j.id == run::J_148 && a.xmult == 1) label(cx, y + 38, fmt("%d left", j.uses), grown, 1);
        else if (j.id == run::J_102) label(cx, y + 38, fmt("%d left", j.uses), grown, 1);
        else if (a.mult) label(cx, y + 38, fmt("+%s", num(a.mult)), grown, 1);
        else if (a.chips) label(cx, y + 38, fmt("+%s", num(a.chips)), grown, 1);
        else if (a.xmult != 1) label(cx, y + 38, fmt("X%s", num(a.xmult)), grown, 1);
    }
    const int item = sel - jokers.count;  // the selected consumable goes on top of the others
    for (int k = 0; k <= m_run.itemCount; k++) {
        const int i = k < m_run.itemCount ? k : item;
        if ((k < m_run.itemCount && i == item) || i < 0 || i >= m_run.itemCount || flying(1, i)) continue;
        if (const int ut = useT(), beat = m_use.made_ + 24 * (i - m_use.itemsFrom); ut < kNoBeat && m_use.itemsFrom >= 0 && i >= m_use.itemsFrom) {
            if (ut < beat) continue;  // made by a use: burns in on its beat, in its set's colour
            if (ut < beat + 36) m_burn = 256 - (ut - beat) * 256 / 36, m_burnEdge = setColour(m_run.items[i].set);
        }
        const Hold hd = hold(i == item);
        const int w = kArtW + kArtW * hd.grow / 100, h = kArtH + kArtH * hd.grow / 100, x = trayX(1, i) + kArtW / 2 - w / 2;
        const int y = 5 + kArtH / 2 - h / 2 + ((875 * isin(int(m_real) * 1811 / 100 + x * 186 / 10) / 1000 + 2048) >> 12);  // the hand's bob (cardarea.lua)
        if (i == item) outline(x, y, w, h), focusAt(trayX(1, i), 5, kArtW, kArtH);
        art(itemArt(m_run.items[i].set, m_run.items[i].id), x + hd.dx, y + hd.dy, w, h, grey(0x80), turned({}, hd.turn * 2, i == item, 60 + i));
        m_burn = -1;
    }
    const char* items = fmt("%d/%d", m_run.itemCount, m_run.itemSlots());
    text(kRight - 4 - textW(items, 1), 56, items, kText, 1);
}

void MainScene::drawTable() {
    drawFelt();
    drawSidebar();

    // Layout right of the sidebar (x 112..316): modifier row on top, play area in the
    // middle, hand along the bottom with the draw pile in the bottom-right corner.
    constexpr int kLeft = 112, kRight = 316, kMid = (kLeft + kRight) / 2;

    m_peekDrop = int16_t(m_peekDrop + ((m_peek ? 30 * 16 : 0) - m_peekDrop) / 4);  // the Lua's 15*dt lerp
    if (m_tray >= m_run.jokers.count + m_run.itemCount) m_tray = m_run.jokers.count + m_run.itemCount - 1;  // one was destroyed
    drawTray(m_scoreT || m_endT || using_() ? -1 : m_tray);
    // What just happened between hands, one thing at a time.
    noteBox(232, 52);
    // attention_text of the Boss's rule over the play area, held longer for a longer text (blind.lua:241).
    // shortcut: at scale 1 with no pop in or out; scale it as the original's 0.7 if it looks small
    if (const char* say = bossText(); m_bossSayAt && int(m_frames - m_bossSayAt) >= 0 && int(m_frames - m_bossSayAt) < int(__builtin_strlen(say)) * 21 / 10 + 78)
        wrapped(kMid, 84, 180, say, kText);

    drawTags(301, 150, 0, m_run.tagCount > 4 ? -88 / m_run.tagCount : -18);  // up from the deck: the Tags stay in view
    // Play area: the last hand played, spaced to fit however many cards maxSelect allows.
    roundRect(kLeft, 136, 172, 56, kArea);  // the hand's area; the play area has none (cardarea.lua)
    int pstep = m_playedCount > 1 ? (kRight - kLeft - 8 - kSmallW) / (m_playedCount - 1) : 0;
    if (pstep > kSmallW + 4) pstep = kSmallW + 4;
    int pw = pstep * (m_playedCount - 1) + kSmallW;
    // Scoring cards stand higher; each pops and shows its chips on its turn.
    const run::Beat* now = beatNow();
    psyqo::Vertex said = {};  // the scoring card's place: its text goes over everything, once the cards are down
    for (int i = 0; i < m_playedCount; i++) {
        const bool scores = m_run.last.scoring >> i & 1;
        auto p = glide(m_played[i], kMid - pw / 2 + i * pstep, scores ? 65 : 76);
        if (destroyedYet(i)) continue;
        const bool mine = now && !now->held && (now->joker ? now->alsoCard == i : now->index == i);  // a Joker's beat on it: its text here
        if (mine) said = p;
        const int ka = kickAge(m_kickC[i]), pop = juice(ka);  // its shake, on real time (F1)
        int dw = kSmallW * pop / 50, dh = kSmallH * pop / 50;
        int eighths;
        run::Card c = shown(m_played[i], eighths);
        if (m_scoreT && scoreStep() <= m_run.last.beatCount) c.enhancement = playedLook(i);
        // the card's big pop: 24% bigger at most, and a turn of 2 x 0.04 rad (13 raw)
        const int kick = juiceTurn(ka, 13);
        Fx f = fx(c, kick);
        if (scores && !m_mo[m_played[i]].wait) f.high = 35;  // highlighted: higher off the table
        runCard(c, p.x + kSmallW / 2, p.y + kSmallH / 2, (kSmallW + dw) * eighths / 8, kSmallH + dh, kick * 2 + lean(m_played[i]), cardTint(c), f);
    }
    if (m_tray >= 0 && !m_scoreT && !m_endT && !using_()) {  // the tray's cursor: what's under it, over the empty play area
        const bool item = m_tray >= m_run.jokers.count;
        const int i = item ? m_tray - m_run.jokers.count : m_tray;
        const run::Offer o = yours(item, i);
        m_trayInfo = o;  // its balloon goes over the hand too: drawn at the end, with the tabs
    } else if (m_peek && !m_scoreT && !m_endT) {  // L2 held: the cards left in the deck (G.UIDEF.deck_preview)
        drawDeckMatrix();
    }
    if (now && !now->held && (now->joker ? now->alsoCard >= 0 && now->alsoCard < m_playedCount : now->index < m_playedCount)) beatLabel(said.x + kSmallW / 2, said.y - 16, *now, 2);
    drawPile(290, 192, 230);
    if (now && now->kind == run::Beat::Balanced) beatLabel(303, 182, *now, 1);  // from the deck
    if (!m_scoreT && !m_endT && !m_outroT && !m_peek) {  // deck_preview hides the buttons
        // cardarea.lua:368, during hand selection: a kDeckPillWords pill with its pip; over the deck, as the hand's area is left of it
        roundRect(285, 170, 34, 20, mixColour(kFelt, kPanel, 128));
        pip(Pad::Button::L2, 293, 180), text(301, 172, kDeckPillWords[0], kText, 1), text(301, 181, kDeckPillWords[1], kText, 1);
        drawTableButtons();
    }
    label(198, 194, fmt("%d/%d", m_handCount, m_run.handSize()), kText, 1);  // G.hand's count
    // 8 half-size cards across the space to the right of the sidebar.
    // CardArea:align_cards for the hand (cardarea.lua), with 1 game unit ~ 17.5 px at this card size:
    //   the cards fan out, turned and dropped more toward the ends, each swaying and bobbing slowly on its own phase
    // Angles below are in 1/1024ths of pi: 1 rad = 326.
    // Like a sorted draw: a card joins the layout when it leaves the pile, so the
    // hand re-sorts and re-spaces as each card arrives. Cards still waiting take no slot.
    int n = 0;
    for (int i = 0; i < m_handCount; i++) n += !(m_mo[m_hand[i]].onPile && m_mo[m_hand[i]].wait);
    // The hand fits between the sidebar and the pile (x 112..284), whatever its size.
    int hstep = n > 1 ? (284 - kLeft - kSmallW) / (n - 1) : 0;
    if (hstep > 24) hstep = 24;
    const int hx = kLeft + (284 - kLeft - (n > 0 ? hstep * (n - 1) + kSmallW : 0)) / 2;  // align_cards: a short hand stays centred
    for (int i = 0, k = -1; i < m_handCount; i++) {
        if (m_mo[m_hand[i]].onPile) {
            if (m_mo[m_hand[i]].wait) { m_mo[m_hand[i]].wait--; continue; }
            m_mo[m_hand[i]].onPile = false;
        }
        k++;  // this card's slot among the cards on show
        // Spring towards the lifted or resting height: overshoots a little, then settles.
        const Hold hd = hold(i == m_cursor && m_tray < 0 && m_button < 0);
        const bool moving = m_grab && m_grabMoved && i == m_cursor;  // hold X + left/right: it keeps its picked height while it moves
        int target = (m_picked[i] || (hd.grow && !moving) ? 12 * 16 : 0) + (hd.grow || m_under || !(i == m_cursor && m_tray < 0 && m_button < 0) ? 0 : 2 * 16);  // held cards rise like picked ones; the cursor's 2 px
        m_liftVel[i] = int16_t((m_liftVel[i] + (target - m_lift[i]) / 5) * 3 / 4);
        m_lift[i] = int16_t(m_lift[i] + m_liftVel[i]);
        int px = hx + k * hstep, spread = 2 * (k + 1) - n - 1;  // spread/2n: the card's place from the hand's middle
        const int bob = floatY(px);  // by its slot, so neighbours are out of phase
        int arc = 875 * (spread < 0 ? -spread : spread) / (200 * n);    // 8.75 px * |spread|/2n
        if (madeHidden(m_hand[i])) { m_mo[m_hand[i]] = {int16_t(px * 16), int16_t((140 + m_peekDrop / 16 + arc) * 16), 0, 0, 0, false}; continue; }
        auto at = glide(m_hand[i], gapHeld() ? m_mo[m_hand[i]].x / 16 : px, 140 + m_peekDrop / 16 + arc);
        px = at.x;
        // The fan by where the card is, not its slot: it turns smoothly as the hand opens or closes a gap.
        int fan = hstep ? 652 * (px - hx - hstep * (n - 1) / 2) / (10 * n * hstep) : 0;
        fan = fan > 33 ? 33 : fan < -33 ? -33 : fan;
        const bool under = i == m_cursor && m_tray < 0 && m_button < 0;
        // No sway, and (Fx::still) no tilt: at this size they snap the corners a pixel at a time. The card floats as a whole, by whole pixels.
        int rot = fan + lean(m_hand[i]);
        int y = at.y - m_lift[i] / 16 + bob;
        int pop = m_juice[i] > 0 ? juice(24 - m_juice[i]--) : m_sweepK == i && (againFrom(i, m_sweepRep) < 0 || againFrom(i, m_sweepRep) == run::kMaxJokers) ? juice(kNoteTime - m_endT) : 0;
        if (hd.grow) pop += hd.grow, px += hd.dx, rot += hd.turn * 2;  // held: rocks (no sink, that's Jokers only)
        int w = kSmallW + kSmallW * pop / 100, h = kSmallH + kSmallH * pop / 100;
        // The cursor card is drawn a little brighter (0x80 = normal).
        run::Card keep{};
        keep.rank = 0;  // stays 0 unless useCard() swapped the old card in
        int grow = 0;
        const int fw = useCard(m_hand[i], keep, grow);
        int eighths;
        const run::Card c = shown(m_hand[i], eighths);
        w = (w + w * grow / 100) * fw / 256 * eighths / 8, h += h * grow / 100;
        Fx f = fx(c, 0, under);
        f.still = true;
        if (hd.grow) f.high = 35;  // dragged
        runCard(c, px + kSmallW / 2, y + kSmallH / 2, w, h, rot, c.faceDown ? grey(i == m_cursor ? 0x96 : 0x80) : cardTint(c, i == m_cursor ? 0x96 : 0x80), f);
        if (under) handFlash(c, f, px + kSmallW / 2, y + kSmallH / 2, w, h, rot);
        if (m_sweepK == i && m_endT && againFrom(i, m_sweepRep) == run::kMaxJokers) statusText(px + 18, y - 9, k_again_ex, kRed, kNoteTime - m_endT, kNoteTime);
        else if (m_sweepK == i && m_endT && againFrom(i, m_sweepRep) < 0) { const char* pay = heldPay(i); statusText(px + 18, y - 9, pay, *pay == '$' ? kGold : setColour(run::Set::Planet), kNoteTime - m_endT, kNoteTime); }
        if (now && now->held && (now->joker ? now->alsoCard : now->index) == i) beatLabel(px + 16, y - 9, *now, 1);
        else if (c.forced) label(px + 12, y - 8, "Forced", kGold, 1);
        if (keep.rank) m_run.cards[m_hand[i]] = keep;  // its new self back, after showing the old
        m_burn = -1;
    }
    // On to the discard pile: they glide off the right, and are dropped once out of sight.
    for (int i = 0; i < m_goneCount; i++) {
        const int c = m_gone[i];
        const auto p = glide(c, 340, 88);  // G.discard: off the right, 4.2 of 11.5 units down
        if (p.x >= 330) { m_gone[i--] = m_gone[--m_goneCount]; continue; }
        runCard(m_run.cards[c], p.x + kSmallW / 2, p.y + kSmallH / 2, kSmallW, kSmallH, lean(c), cardTint(m_run.cards[c]), fx(m_run.cards[c]));
    }
    if (m_tray >= 0 && !m_scoreT && !m_endT && !using_() && m_fx >= 0) {
        psyqo::Color c{};
        const char* pill = pillFor(m_trayInfo, c);
        balloon(offerName(m_trayInfo), offerText(m_trayInfo), pill, c, varColour(m_trayInfo));
    }
    if (!m_scoreT && !m_endT && !using_()) drawFocusTabs();
}

void MainScene::drawDeck() {
    drawFelt();
    // 13 ranks overlapped 19px apart, one row per suit 48px apart: all 52 fit 320x240.
    for (int s = 0; s < 4; s++)
        for (int r = 0; r < 13; r++) card(s * 13 + r, 10 + r * 19, 2 + s * 48);
}

// Nothing is moving any more: the menu is up, the cards have arrived.
bool MainScene::settled() const {
    if (m_wipeAt || m_leaveAt) return false;
    if (m_screen == Screen::Menu) return m_menuT >= m_intro->uiAt + kUiSlide;
    if (m_screen != Screen::Table) return true;
    if (m_scoreT || m_endT || m_outroT) return false;
    auto still = [this](int c) { return !m_mo[c].wait && !m_mo[c].flip && !m_mo[c].vx && !m_mo[c].vy; };
    for (int i = 0; i < m_handCount; i++) if (!still(m_hand[i]) || m_liftVel[i] || m_juice[i]) return false;
    for (int i = 0; i < m_playedCount; i++) if (!still(m_played[i])) return false;
    if (m_goneCount) return false;
    return true;
}

void MainScene::debugTick() {
    using debug::g_mailbox;
    if (g_mailbox.seq == g_mailbox.ack) return;
    m_debugged = true;
    if (m_splash) skipSplash();  // tools/dbg.py doesn't sit through the splash: as Start
    if (g_mailbox.jokers) {
        while (m_run.jokers.count) m_run.drop(m_run.jokers.count - 1);
        int given = 0;  // how many ids came: past them, a count over 10 goes on 10 ids further each time (tools/dbg.py DBG_JOKER_FILL)
        // ids come as JokerId + 1, so 0 ends the list
        while (given < int(sizeof(g_mailbox.jokerIds)) && given < g_mailbox.jokers - 1 && g_mailbox.jokerIds[given]) given++;
        for (int k = 0; k < g_mailbox.jokers - 1 && given; k++)
            if (const int i = k % given, id = (g_mailbox.jokerIds[i] - 1 + k / given * 10) % run::kJokerIds; g_mailbox.jokerIds[i] <= run::kJokerIds && m_run.gain(run::JokerId(id), m_seeds)) {
                run::Joker& j = m_run.jokers.list[m_run.jokers.count - 1];
                const int e = g_mailbox.editions[i];  // bits 0..2 the edition, then Eternal, Perishable, Rental, expired
                j.edition = run::Edition((e & 7) % 5), j.eternal = e >> 3 & 1, j.perishable = e >> 4 & 1, j.rental = e >> 5 & 1;
                if (e >> 6 & 1) j.expired = j.debuffed = true, j.rounds = 0;
            }
        m_run.jokersChanged();
        g_mailbox.jokers = 0;
    }
    if (g_mailbox.money) m_run.money = g_mailbox.money - 1, g_mailbox.money = 0;
    if (g_mailbox.plasma) m_run.plasma = true, g_mailbox.plasma = 0;  // the deck itself is still locked
    if (g_mailbox.pack && (m_screen == Screen::BlindSelect || m_screen == Screen::Shop)) {
        m_run.packs[0] = uint8_t(g_mailbox.pack - 1), m_run.money += m_run.packCost(0);
        if (m_run.openPack(0, m_seeds)) openedPack(m_screen);
    }
    g_mailbox.pack = 0;
    if (const int op = g_mailbox.profOp; op) {
        if (op == 1) m_book.p.allUnlocked = true;
        if (op == 2) m_book.fresh();
        if (op == 40) m_book.p.challengesUnlocked = uint8_t(g_mailbox.profArg), m_book.p.allUnlocked = false;
        if (op == 41) m_book.p.challengesDone = g_mailbox.profArg;
        if (op == 42) m_book.p.gameSpeed = uint8_t(g_mailbox.profArg & 3);
        if (op == 43) m_book.p.achievements = (m_book.p.achievements & 0xffff0000) | g_mailbox.profArg;
        if (op == 44) m_book.p.achievements = (m_book.p.achievements & 0xffff) | uint32_t(g_mailbox.profArg) << 16;
        if (op == 45) m_book.p.allUnlocked = g_mailbox.profArg;
        if (op >= 3 && op - 3 < prof::kStats) m_book.p.stats[op - 3] = g_mailbox.profArg;
        m_book.dirty = true, m_clutDirty = true, g_mailbox.profOp = 0;
    }
    if (const int it = g_mailbox.item; it) {
        const run::Set set = run::Set((it - 1) >> 8);
        const int id = (it - 1) & 255;
        if (m_screen == Screen::Pack && m_run.offerCount) m_run.offers[0].set = set, m_run.offers[0].id = uint8_t(id);
        else if (m_screen == Screen::Shop && m_run.shelfCount) m_run.shelf[0] = run::Offer{}, m_run.shelf[0].set = set, m_run.shelf[0].id = uint8_t(id);  // the shop: its first card
        else m_run.gainItem(set, id);
        g_mailbox.item = 0;
    }
    if (g_mailbox.boss && g_mailbox.boss <= kBlindIds) {
        m_run.blind = run::kBoss, m_run.boss = BlindId(g_mailbox.boss - 1);
        for (run::BlindState& s : m_run.states) s = run::BlindState::Defeated;
        m_run.states[run::kBoss] = run::BlindState::Select;
        m_run.hands = run::kHandsPerRound, m_run.discards = run::kDiscardsPerRound, m_run.score = 0;
        m_run.handsPlayed = m_run.discardsUsed = 0, m_run.mouthHand = run::kHandTypes;
        for (run::HandState& h : m_run.handTypes.state) h.playedThisRound = 0;
        m_scoreT = m_endT = m_cursor = 0, m_screen = Screen::BlindSelect;
        g_mailbox.boss = 0;
    }
    if ((m_screen == Screen::Table || m_screen == Screen::Pack) && !m_scoreT) {
        for (int i = 0; i < g_mailbox.cardCount && i < m_handCount && i < 8; i++) {
            const int v = g_mailbox.cards[i];
            run::Card& c = m_run.cards[m_hand[i]];
            c.rank = uint8_t(v & 15), c.suit = run::Suit(v >> 4 & 3), c.enhancement = run::Enhancement(v >> 6 & 15);
            c.edition = run::Edition(v >> 10 & 3), c.seal = run::Seal(v >> 12 & 7), c.permanentChips = 0;
            c.debuffed = m_run.bossDebuffs(c);
        }
        if (g_mailbox.cardCount) sortHand();
    }
    g_mailbox.cardCount = 0;
    int count = g_mailbox.count;
    if (count > int(sizeof(g_mailbox.buttons))) count = sizeof(g_mailbox.buttons);
    if (m_dbgPress < count) {
        // One press every 4 frames, held back while the menu intro ignores input.
        if ((m_screen == Screen::Menu && m_menuT < m_intro->uiAt) || ++m_dbgTimer < 4) return;
        m_dbgTimer = 0;
        const int b = g_mailbox.buttons[m_dbgPress++];  // a tap; bit 4: only press it (held), bit 5: only let go
        if (!(b & 0x20)) press({Pad::Event::ButtonPressed, Pad::Pad::Pad1a, Pad::Button(b & 15)});
        if (!(b & 0x10)) press({Pad::Event::ButtonReleased, Pad::Pad::Pad1a, Pad::Button(b & 15)});
        return;
    }
    // Then the frames asked for, and until the animations end (at most 20 s more: a long hand at game speed 0.5).
    const bool now = g_mailbox.wait & 0x8000;  // dbg.py press --now: stop mid-animation
    int extra = ++m_dbgTimer - (g_mailbox.wait & 0x7fff);
    if (extra < 3 || (!now && !settled() && extra < 1200)) return;
    m_dbgPress = m_dbgTimer = 0;
    debugState();
    g_mailbox.ack = g_mailbox.seq;
}

void MainScene::debugState() {
    debug::Json j;
    auto buttons = [&](const char* key, const seedcode::Code& c) {
        j.add("\"%s\":[", key);
        for (int i = 0; i < c.count; i++) j.add("%s\"%s\"", i ? "," : "", kPadNames[kPadIcons[c.button[i]].button]);
        j.add("]");
    };
    auto yes = [](bool b) { return b ? "true" : "false"; };
    char seed[9];
    seedcode::toSeed(m_typed, seed);
    j.add("{\"vsync\":%d,", int(viewer.gpu().getFrameCount()));  // vsyncs - frames = frames dropped
    j.add("\"real\":%d,\"scoreT\":%d,\"speed\":%d,", int(m_real), int(m_scoreT), int(m_book.p.gameSpeed));
    j.add("\"useT\":%d,\"levelUp\":%d,", using_() ? useT() : -1, int(m_levelUp.type));  // a use's clock (-1: none), the hand box's level-up  // drawn frames, the scoring clock, game speed
    j.add("\"skins\":[%d,%d,%d,%d],\"skinsIn\":%s,\"contrast\":%s,", m_book.p.skin[0], m_book.p.skin[1], m_book.p.skin[2], m_book.p.skin[3], yes(m_skinsIn), yes(m_book.p.highContrast));  // by Suit: hearts, clubs, diamonds, spades
    j.add("\"fade\":%d,\"fadeAt\":%d,", sound.fade(), int(uintptr_t(&sound.fade()) & 0x1fffff));  // the music's volume and where it is, for timing a change
    j.add("\"drawUs\":%d,", int(m_lastDraw) * 64);  // the last frame's drawing, in us
    j.add("\"wins\":%d,\"losses\":%d,\"streak\":%d,", int(m_book.p.stats[prof::kWins]), int(m_book.p.stats[prof::kLosses]), int(m_book.p.currentStreak));
    j.add("\"saveSizes\":{\"now\":%d,\"head\":%d,\"run240\":%d,\"seeds\":%d,\"keys\":%d,\"max\":%d},", m_savedSize, int(sizeof(save::Head)), int(save::runBytes(run::kMaxCards)),
          int(sizeof(m_seeds.seed) + sizeof(m_seeds.hashed)), int(save::kStream), save::kMax);
    j.add("\"spu\":{\"music\":%d,\"game\":%d,\"cd\":%d,\"cdAt\":%d,\"volAt\":%d,\"voices\":[", sound.levelMusic(), sound.levelGame(), snd::Player::cdOut(), int(uintptr_t(&sound.cdSet()) & 0x1fffff), int(uintptr_t(m_book.p.volume) & 0x1fffff));
    for (int v = 0; v < snd::kVoices; v++) j.add("%s%d", v ? "," : "", snd::Player::voiceOut(v));
    j.add("]},");
    j.add("\"sound\":{\"loaded\":%s,\"state\":%d,\"track\":%d,\"sector\":%d,\"count\":%d,\"loops\":[%d,%d,%d,%d],\"played\":[", yes(sound.ready()), sound.state(), sound.track(), int(sound.sector()), int(sound.m_played), m_loopVol[0] / 256, m_loopVol[1] / 256, m_loopVol[2] / 256, m_loopVol[3] / 256);
    for (uint32_t n = sound.m_played > sound.kLog ? sound.m_played - sound.kLog : 0, first = n; n < sound.m_played; n++) {
        const auto& p = sound.m_log[n % sound.kLog];
        j.add("%s[%d,%d,%d,%d,%d]", n > first ? "," : "", p.sfx, p.pitch, p.vol, p.at, p.voice);
    }
    j.add("]},");
    j.add("\"frame\":%d,\"screen\":\"%s\",\"settled\":%s,\"cursor\":%d,\"rngSelfTest\":%d,", int(m_frames),
          kScreenNames[int(m_screen)], yes(settled()), m_cursor, m_rngTest);
    if (m_screen == Screen::Menu) j.add("\"menuItem\":\"%s\",", m_cursor < 3 ? kButtons[m_cursor].label : kAchievementsTitle);
    j.add("\"setup\":{\"focus\":\"%s\",\"deck\":\"%s\",\"deckIndex\":%d,\"unlocked\":%s,", kFocusNames[m_focus],
          kDecks[m_deck].name, m_deck, yes(!m_book.locked(prof::kDeck, m_deck)));
    j.add("\"stake\":\"%s\",\"seeded\":%s,\"typedSeed\":\"%s\",", kStakes[m_stake].name, yes(m_seeded), seed);
    j.add("\"tab\":\"%s\",\"challenges\":%d,", m_challengeTab ? b_challenges : m_continueTab ? b_continue : b_new_run, m_book.challenges());
    if (m_overlay == Overlay::Challenges) j.add("\"list\":{\"focus\":%d,\"page\":%d,\"selected\":%d,\"tab\":%d},", m_ofocus, m_chPage, m_chSel, m_otab);
    buttons("typedButtons", m_typed);
    j.add("},\"run\":");
    if (!m_seeds.seed[0]) { j.add("null}"); return; }  // no run started since boot
    // The last run stays here after quitting to the menu.
    j.add("{\"seed\":\"%s\",", m_seeds.seed);
    buttons("seedButtons", m_runCode);
    j.add(",\"ante\":%d,\"blind\":\"%s\",\"round\":%d,\"tags\":%d,", m_run.ante, m_run.def().name, m_run.round,
          m_run.tagCount);
    // As text: JSON has no infinity, and the PS1's printf no doubles.
    j.add("\"boss\":\"%s\",\"target\":\"%s\",", m_run.def(run::kBoss).name, num(m_run.target()));
    j.add("\"challenge\":%d,\"handSize\":%d,\"jokerSlots\":%d,\"bookOff\":%s,", m_run.challenge, m_run.handSize(), m_run.jokerSlots(), yes(m_book.off));
    j.add("\"score\":\"%s\",\"blinds\":[", num(m_run.score));
    for (int i = 0; i < run::kBlinds; i++) j.add("%s\"%s\"", i ? "," : "", kStateNames[int(m_run.states[i])]);
    j.add("],");
    j.add("\"money\":%d,\"hands\":%d,\"discards\":%d,\"maxSelect\":%d,\"sort\":\"%s\",\"hand\":[", m_run.money,
          m_run.hands, m_run.discards, m_run.maxSelect, m_sortSuit ? "suit" : "rank");
    for (int i = 0; i < m_handCount; i++) {
        const Motion& m = m_mo[m_hand[i]];
        j.add("%s{\"card\":\"%s\",\"picked\":%s,\"debuffed\":%s,", i ? "," : "", cardName(m_hand[i]), yes(m_picked[i]),
              yes(m_run.cards[m_hand[i]].debuffed));
        const run::Card& c = m_run.cards[m_hand[i]];
        j.add("\"enhancement\":\"%s\",\"edition\":\"%s\",", kEnhancementNames[int(c.enhancement)], kEditionNames[int(c.edition)]);
        j.add("\"seal\":\"%s\",\"permanentChips\":%d,", kSealNames[int(c.seal)], c.permanentChips);
        j.add("\"faceDown\":%s,\"forced\":%s,\"x\":%d,\"y\":%d}", yes(m_run.cards[m_hand[i]].faceDown), yes(m_run.cards[m_hand[i]].forced),
              m.x / 16, (m.y - m_lift[i]) / 16);
    }
    j.add("],\"preview\":");
    run::Detected hand;
    bool hidden;
    if (!preview(hand, hidden)) j.add("null");
    else {
        const run::HandState& h = m_run.handTypes.state[hand.type];
        j.add("{\"hand\":\"%s\",\"hidden\":%s,\"level\":%d,", hand.name(), yes(hidden), h.level);
        j.add("\"chips\":\"%s\",", num(h.chips));
        j.add("\"mult\":\"%s\",\"cards\":[", num(h.mult));
        for (int i = 0, bit = 0, first = 1; i < m_handCount; i++)
            if (m_picked[i] && (hand.cards >> bit++ & 1)) j.add("%s\"%s\"", first ? "" : ",", cardName(m_hand[i])), first = 0;
        j.add("],\"contains\":[");
        for (int t = 0, first = 1; t < run::kHandTypes; t++)
            if (hand.has(run::HandType(t))) j.add("%s\"%s\"", first ? "" : ",", kHandNames[t]), first = 0;
        j.add("]}");
    }
    j.add(",\"played\":[");
    for (int i = 0; i < m_playedCount; i++) j.add("%s\"%s\"", i ? "," : "", cardName(m_played[i]));
    if (m_playedCount) {
        const run::HandResult& r = m_run.last;
        j.add("],\"lastHand\":{\"hand\":\"%s\",\"blocked\":%s,\"chips\":\"%s\",", r.hand.name(), yes(r.blocked), num(r.chips));
        j.add("\"mult\":\"%s\",", num(r.mult));
        j.add("\"total\":\"%s\",\"scoring\":[", num(r.total));
        for (int i = 0, first = 1; i < m_playedCount; i++)
            if (r.scoring >> i & 1) j.add("%s\"%s\"", first ? "" : ",", cardName(m_played[i])), first = 0;
        j.add("],\"destroyed\":[");
        for (int i = 0, first = 1; i < m_playedCount; i++)
            if (r.destroyed >> i & 1) j.add("%s\"%s\"", first ? "" : ",", cardName(m_played[i])), first = 0;
        j.add("]},");
    } else j.add("],\"lastHand\":null,");
    j.add("\"deckLeft\":%d,\"deckSize\":%d,\"drawPile\":[", m_run.deckLeft, m_run.deckSize);  // next card first
    if (m_handCount + m_playedCount)  // nothing has been shuffled before the first deal
        for (int i = m_run.deckLeft - 1; i >= 0; i--) j.add("%s\"%s\"", i < m_run.deckLeft - 1 ? "," : "", cardName(m_run.pile[i]));
    j.add("],\"castle\":\"%c\",\"notes\":[", "HCDS"[m_run.castleSuit]);
    for (int i = 0; i < m_run.noteCount; i++) j.add("%s\"%s\"", i ? "," : "", noteText(i));
    j.add("],\"ancient\":\"%c\",\"idol\":\"%c%c\",", "HCDS"[m_run.ancientSuit], "23456789TJQKA"[m_run.idolRank - 2], "HCDS"[m_run.idolSuit]);
    j.add("\"jokerCount\":%d,\"jokers\":[", m_run.jokers.count);
    for (int i = 0; i < m_run.jokers.count && i < 40; i++) {  // more doesn't fit in debug::kJsonMax
        int by = m_run.jokers.resolve(i).index;  // who answers for it: itself, or the one it copies
        j.add("%s{\"name\":\"%s\",", i ? "," : "", run::jokerName(m_run.jokers.list[i].id));
        const run::Joker& own = m_run.jokers.list[i];
        j.add("\"mult\":\"%s\",", num(own.stored.mult));
        j.add("\"chips\":\"%s\",", num(own.stored.chips));
        j.add("\"xmult\":\"%s\",\"edition\":\"%s\",", num(own.stored.xmult), kEditionNames[int(own.edition)]);
        if (own.id == run::J_102 || own.id == run::J_148) j.add("\"uses\":%d,", own.uses);
        if (own.id == run::J_060) j.add("\"wants\":\"%s\",", kHandNames[own.wants]);
        j.add("\"eternal\":%s,\"pinned\":%s,", yes(own.eternal), yes(own.pinned));
        j.add("\"debuffed\":%s,\"faceDown\":%s,\"answers\":", yes(m_run.jokers.list[i].debuffed), yes(m_run.jokers.list[i].faceDown));
        j.add(by < 0 ? "null}" : "\"%s\"}", by < 0 ? "" : run::jokerName(m_run.jokers.list[by].id));
    }
    auto offers = [&](const char* key, int n, auto get) {
        j.add("],\"%s\":[", key);
        for (int i = 0; i < n; i++) { const run::Offer o = get(i); j.add("%s\"%s $%d\"", i ? "," : "", offerName(o), m_run.cost(o)); }
    };
    offers("items", m_run.itemCount, [&](int i) { return yours(1, i); });
    offers("shelf", m_run.shelfCount, [&](int i) { return m_run.shelf[i]; });
    offers("pack", m_run.offerCount, [&](int i) { return m_run.offers[i]; });
    j.add("],\"vouchers\":[");
    for (int i = 0; i < m_run.voucherCount; i++) j.add("%s\"%s\"", i ? "," : "", kVoucherNames[m_run.vouchers[i]]);
    j.add("],\"packs\":[");
    for (int i = 0, n = packsLeft(); i < n; i++) j.add("%s\"%s\"", i ? "," : "", kPackNames[int(run::packDef(m_run.packs[packAt(i)]).kind) * 3 + run::packDef(m_run.packs[packAt(i)]).size]);
    j.add("],\"reroll\":%d,\"choices\":%d,\"skipTags\":[\"%s\",", m_run.rerollCost, m_run.choices, (m_run.blindTags[0].id < run::kTags ? kTagNames[m_run.blindTags[0].id] : ""));
    j.add("\"%s\"],\"row\":%d,\"at\":%d", (m_run.blindTags[1].id < run::kTags ? kTagNames[m_run.blindTags[1].id] : ""), m_row, m_at);
    j.add(",\"side\":%d,\"tray\":%d,\"tut\":[%d,%d,%d]", m_side, m_tray, int(m_tutPart), int(m_tutStep), m_tutPart == tut::kNone ? -1 : int(tut::kSteps[m_tutStep].act));
    j.add(",\"handTypes\":{");
    for (int t = 0; t < run::kHandTypes; t++) {
        const run::HandState& h = m_run.handTypes.state[t];
        j.add("%s\"%s\":{\"level\":%d,\"chips\":\"%s\",", t ? "," : "", kHandNames[t], h.level, num(h.chips));
        j.add("\"mult\":\"%s\",\"played\":%d,\"visible\":%s}", num(h.mult), h.played, yes(h.visible));
    }
    j.add("}}}");
}

// docs/tutorial.md phase 5: once a frame, start the part that is due; then the one on screen.
void MainScene::tutFrame() {
    if (m_tutPart == tut::kNone && !m_tut.complete && m_run.challenge == run::kNoChallenge) {
        const bool was = m_tut.complete;
        const tut::Part p = tut::next(m_tut, {m_screen == Screen::BlindSelect, m_screen == Screen::Table && m_handCount && settled(),
                                              m_screen == Screen::Shop, m_run.round});
        if (m_tut.complete != was) { saveTut(); return; }
        if (p == tut::kNone) return;
        m_tut.begin(p), m_tutPart = p, m_tutStep = tut::kFirst[p], m_tutEnd = tut::kFirst[p + 1], m_tutItems = m_run.itemCount;
        bool empress = false;  // the second hand's last two steps are about it
        for (int i = 0; i < m_run.itemCount; i++) empress |= m_run.items[i].set == run::Set::Tarot && m_run.items[i].id == run::TA_04;
        if (p == tut::kSecondHand && !empress) m_tutEnd = m_tutStep + 1;
        if (p == tut::kSmallBlind || p == tut::kBigBlind) m_cursor = 0;
        saveTut();  // a part never comes back once started, even if the game is switched off during it
    }
    if (m_tutPart == tut::kNone) return;
    if (tut::kSteps[m_tutStep].act == tut::kUse && m_run.itemCount < m_tutItems) { tutNext(); if (m_tutPart == tut::kNone) return; }
    tutCursor();
    drawTutorial();
}
// The cursor on what the step asks for, from the moment it shows: the press that follows can only be that.
void MainScene::tutCursor() {
    const tut::Act act = tut::kSteps[m_tutStep].act;
    if (act == tut::kSelectBlind && m_screen == Screen::BlindSelect) m_cursor = 0;
    if (act == tut::kBuy && m_screen == Screen::Shop && m_run.shelfCount) m_row = 0, m_at = m_run.shelfCount - 1;  // the Joker, then the Tarot
    if (act == tut::kLeaveShop && m_screen == Screen::Shop) m_row = 2, m_at = 1;
}
void MainScene::tutNext() {
    if (++m_tutStep < m_tutEnd) { m_tutItems = m_run.itemCount; return; }
    m_tut.finished |= 1 << m_tutPart, m_tutPart = tut::kNone;  // on the card with the next save, as in the original
}
// The input lock (phase 4.2): while Jimbo talks only what he points at works. True: the press is used up.
bool MainScene::tutBlocks(const Pad::Event& e) {
    if (m_tutPart == tut::kNone) return false;
    using B = Pad::Button;
    const tut::Act act = tut::kSteps[m_tutStep].act;
    // Select skips, but for the step that asks for it as b_run_info_* (docs/controls.md)
    if (e.button == B::Select && act != tut::kRunInfo) { m_tut.skip(m_tutPart), m_tutPart = tut::kNone, saveTut(); return true; }
    switch (act) {
        case tut::kNext: if (e.button == B::Cross) tutNext(); return true;
        case tut::kSelectBlind: if (e.button != B::Cross) return true; tutNext(); return false;
        case tut::kRunInfo: if (e.button != B::Select) return true; tutNext(); return false;
        case tut::kPlay: case tut::kDiscard: {
            const B go = act == tut::kPlay ? B::Square : B::Triangle;
            if (e.button == (act == tut::kPlay ? B::Triangle : B::Square) || e.button == B::Up || e.button == B::Down) return true;
            if (e.button == go && pickedCount() && !m_scoreT && !m_endT) tutNext();
            return false;
        }
        case tut::kBuy:
            if (e.button != B::R1 || m_row != 0 || m_tray >= 0) return true;
            if (m_run.canBuy(m_at, false)) tutNext();
            return false;
        case tut::kLeaveShop: if (e.button != B::Triangle) return true; tutNext(); return false;
        case tut::kUse: return false;  // ends when a consumable is used, in tutFrame
    }
    return false;
}
// The run's save with the new tutorial state in its head; or the head alone, when there is no run to continue.
void MainScene::saveTut() {
    if (!m_savedSize) { loseSave(); return; }
    save::Head h;
    __builtin_memcpy(&h, m_saved, sizeof(h)), h.tut = m_tut, __builtin_memcpy(m_saved, &h, sizeof(h));
    m_unsaved = true;
    writeSave();
}
// What the step is about, lit through the dark layer (docs/tutorial.md phase 6's "Lit" column): places on these screens.
int MainScene::tutLit(Box* b) const {
    const int k = m_tutStep - tut::kFirst[m_tutPart];
    const Box hand{110, 130, 180, 108}, runInfo{4, 157, 34, 36}, counters{39, 157, 66, 24}, ante{39, 209, 33, 24};
    const auto column = [](int i) { return Box{111 + i * 69, 66, 68, 174}; };  // drawBlindSelect's current panel
    int n = 0;
    const auto lit = [&](Box x) { b[n++] = x; };
    switch (m_tutPart) {
        case tut::kSmallBlind: if (k >= 2) lit(column(0)); break;
        case tut::kFirstHand: if (k == 1) lit({5, 85, 98, 68}); if (k == 2) lit(runInfo); break;
        case tut::kFirstHand2: case tut::kFirstHand3: lit(hand), lit(runInfo); break;
        case tut::kFirstHand4: if (k == 0) lit(counters); else lit({39, 157, 66, 50}), lit({5, 22, 98, 58}); break;
        case tut::kShop:
            if (k == 11) { lit({215, 137, 100, 22}); break; }
            lit({5, 24, 98, 40});  // the shop's sign, with the money under it
            if (k == 1 || k == 5) lit({113 + (m_run.shelfCount - 1) * 51, 4, 48, 64});
            if (k >= 2 && k <= 4) lit({5, 66, 98, 44});
            if (k == 6 || k == 7) lit({5, 108, 98, 46});
            if (k == 8 || k == 9) lit({113, 70, 48, 64});
            if (k == 10) lit({113 + 51 * m_vouchSlots, 70, 51 * packsLeft() - 3, 64});
            break;
        case tut::kBigBlind: lit(k < 2 ? column(1) : k < 4 ? column(2) : Box{111, 66, 206, 174}); if (k >= 3) lit(ante); break;
        case tut::kSecondHand: lit(k == 0 ? Box{111, 2, 154, 54} : Box{265, 2, 52, 54}); if (k == 2) lit(hand); break;
        default: break;
    }
    return n;
}
// The dark layer over the whole screen but the lit places: cut into the cells of a grid on their edges.
void MainScene::dim(const Box* b, int n) {
    int xs[2 + 2 * 4] = {0, 320}, ys[2 + 2 * 4] = {0, 240}, nx = 2, ny = 2;
    for (int i = 0; i < n; i++) xs[nx++] = b[i].x, xs[nx++] = b[i].x + b[i].w, ys[ny++] = b[i].y, ys[ny++] = b[i].y + b[i].h;
    auto sort = [](int* a, int len) { for (int i = 1; i < len; i++) for (int j = i; j > 0 && a[j] < a[j - 1]; j--) { int t = a[j]; a[j] = a[j - 1], a[j - 1] = t; } };
    sort(xs, nx), sort(ys, ny);
    psyqo::Prim::TPage mode;  // untextured see-through shapes blend as the last draw mode says
    mode.attr.set(psyqo::Prim::TPageAttr::HalfBackAndHalfFront).setDithering(CRT);
    viewer.gpu().sendPrimitive(mode);
    for (int i = 0; i + 1 < nx; i++) for (int j = 0; j + 1 < ny; j++) {
        const int x0 = xs[i] < 0 ? 0 : xs[i], x1 = xs[i + 1] > 320 ? 320 : xs[i + 1], y0 = ys[j] < 0 ? 0 : ys[j], y1 = ys[j + 1] > 240 ? 240 : ys[j + 1];
        if (x1 <= x0 || y1 <= y0) continue;
        bool hole = false;
        for (int k = 0; k < n; k++) hole |= x0 >= b[k].x && x1 <= b[k].x + b[k].w && y0 >= b[k].y && y1 <= b[k].y + b[k].h;
        if (hole) continue;
        psyqo::Prim::Rectangle r(rgb(gc::OVERLAY));  // at half where the game has 0.6
        r.setSemiTrans();
        r.position = {{.x = int16_t(x0), .y = int16_t(y0)}};
        r.size = {{.x = int16_t(x1 - x0), .y = int16_t(y1 - y0)}};
        viewer.gpu().sendPrimitive(r);
    }
}
// shortcut: Jimbo stands in a box at the top, middle or bottom, the first that covers nothing lit; the game puts him
// beside what he talks about. No arrival animation or sounds.
void MainScene::drawTutorial() {
    const tut::Step& s = tut::kSteps[m_tutStep];
    Box lit[4];
    const int n = tutLit(lit);
    dim(lit, n);
    const int tries[4] = {m_screen == Screen::Shop ? 176 : 4, 90, 66, m_screen == Screen::Shop ? 4 : 176};  // 66: between the tray and the hand
    int y = tries[0], least = 1 << 30;
    for (int t : tries) {  // the first that covers nothing lit; if none, the one that covers the least of it
        int over = 0;
        for (int i = 0; i < n; i++) { const int lo = t > lit[i].y ? t : lit[i].y, hi = t + 60 < lit[i].y + lit[i].h ? t + 60 : lit[i].y + lit[i].h; if (hi > lo) over += (hi - lo) * lit[i].w; }
        if (over < least) y = t, least = over;
        if (!over) break;
    }
    roundRect(2, y - 2, 316, 64, kText);  // the box's white border
    roundRect(4, y, 312, 60, rgb(0x2c3537));
    art(jokerArt(run::J_001), 10, y + 6);
    for (int i = 0; i < s.count; i++) label(186, y + 5 + i * 10, s.lines[i], kText, 1);
    char press[48];  // the pad hint, the game's words in it
    switch (s.act) {
        case tut::kRunInfo: snprintf(press, sizeof(press), "Select %s %s", b_run_info_1, b_run_info_2); break;
        case tut::kDiscard: snprintf(press, sizeof(press), "Triangle %s", b_discard); break;
        case tut::kUse: snprintf(press, sizeof(press), "Up to the %s, then R1", k_tarot); break;
        case tut::kLeaveShop: snprintf(press, sizeof(press), "Triangle %s %s", b_next_round_1, b_next_round_2); break;
        default: {
            constexpr const char* kPress[] = {"X next", "X select", "", "Square play", "", "R1 buy"};
            snprintf(press, sizeof(press), "%s", kPress[s.act]);
        }
    }
    label(186, y + 49, s.act == tut::kRunInfo ? press : fmt("%s   Select skip", press), kGold, 1);
}
// G.UIDEF.run_info: create_UIBox_generic_options over the table, three tabs (the Stake tab is left out: one stake).
void MainScene::drawRunInfo() {
    drawTable();
    frame(8, 4, 304, 232);
    static constexpr const char* kTabs[3] = {b_poker_hands, b_blinds, b_vouchers};
    tabs(kTabs, 3, m_otab, 16);
    if (m_otab == 0) {
        for (int t = 0, y = 36; t < run::kHandTypes; t++) {  // create_UIBox_current_hand_row, best first
            const run::HandState& h = m_run.handTypes.state[t];
            if (!h.visible) continue;
            roundRect(14, y, 292, 13, kStatRow);
            roundRect(16, y + 1, 30, 11, kText), roundRect(17, y + 2, 28, 9, handLevel(h.level));  // the level pill, white outline
            const char* lv = fmt("%s%d", k_lvl, h.level);
            text(31 - textW(lv, 1) / 2, y + 2, lv, kPanel, 1, false);  // dark on the pill's light colour: no shadow
            label(104, y + 2, kHandNames[t], kText, 1);
            roundRect(166, y + 1, 74, 11, kUiBlack);
            roundRect(168, y + 2, 30, 9, kBlue), roundRect(208, y + 2, 30, 9, kRed);
            const char* c = fmt("%d", int(h.chips));
            text(196 - textW(c, 1), y + 2, c, kText, 1);
            text(201, y + 2, "X", kRed, 1);
            text(210, y + 2, fmt("%d", int(h.mult)), kText, 1);
            rect(247, y + 3, 1, 7, kText), rect(250, y + 3, 1, 7, kText), rect(245, y + 5, 7, 1, kText), rect(245, y + 8, 7, 1, kText);  // "#": not in the font
            roundRect(256, y + 1, 46, 11, kPanel);
            label(279, y + 2, fmt("%d", h.played), kImportant, 1);
            y += 14;
        }
    } else if (m_otab == 1) {  // G.UIDEF.current_blinds: each column in a 2 px BLACK outline
        for (int i = 0; i < run::kBlinds; i++) {
            if (m_run.states[i] == run::BlindState::Hide) continue;
            const int x = 22 + i * 94;
            roundRect(x, 36, 88, 170, kUiBlack), roundRect(x + 2, 38, 84, 166, kPanel);
            roundRect(x + 4, 40, 80, 162, rgb(0x435256));
            blindColumn(i, x + 4, 38, 80, true);
        }
    } else {  // G.UIDEF.used_vouchers: a Voucher and its upgrade share a slot, 5 slots a row
        int groups = 0;
        for (int g = 0; g < run::kVouchers / 2; g++) groups += (m_run.bought >> (2 * g) & 3) != 0;
        if (!groups) { label(160, 110, ph_no_vouchers, kText, 2, true); }
        else {
            label(160, 44, ph_vouchers_redeemed, kText, 2, true);
            const int w = groups >= 10 ? 27 : kArtW, h = groups >= 10 ? 36 : kArtH, rows = (groups + 4) / 5;
            roundRect(20, 58, 280, rows * (h + 6) + 6, kUiBlack);
            for (int g = 0, n = 0; g < run::kVouchers / 2; g++) {
                const int two = m_run.bought >> (2 * g) & 3;
                if (!two) continue;
                const int inRow = n / 5 < rows - 1 ? 5 : groups - n / 5 * 5, slot = w * 4 / 3 + 6;
                const int x = 160 - inRow * slot / 2 + n % 5 * slot + 3, y = 64 + n / 5 * (h + 6);
                if (two == 3) art(kVoucherArt + 2 * g, x, y, w, h), art(kVoucherArt + 2 * g + 1, x + w / 3, y, w, h);
                else art(kVoucherArt + 2 * g + (two == 2), x + w / 6, y, w, h);
                n++;
            }
        }
    }
    backButton(14, 214, 292, false);  // focus stays on the tabs (snap_to_nav)
}

// docs/settings-menu.md 4: one 1/60 s step of the game's timelines. m_frames is game time; drawing only reads it.
void MainScene::tick() {
    m_frames++;
    if (m_leaveAt && int(m_frames - m_leaveAt) >= kLeave) m_leaveAt = 0, (this->*m_leaveThen)();
    if (const int k = noteJoker(); k >= 0 && (m_noteT - 1) % kNoteTime == 0) m_kickJ[k] = m_real;  // a note's Joker shakes as it starts
    if (m_levelBy.joker >= 0 && m_levelBy.joker < run::kMaxJokers && m_levelUp.type != -1 && m_levelUp.at == m_levelBy.at)  // level_up_hand: 3 more, with the hand box
        for (int j = 1; j <= 3; j++) if (passed(m_levelUp.at + 54 * j)) m_kickJ[m_levelBy.joker] = m_real;
    if (m_noteT && (m_noteT - 1) / kNoteTime < m_run.noteCount) m_noteT++;  // what happened, one note at a time (drawn by each screen)
    const bool disabled = m_run.bossDisabled && m_run.blind == run::kBoss;  // the boss-disabling Joker or Tag: disable() wiggles it
    if (disabled && !m_wasDisabled && m_screen == Screen::Table) wiggle();
    m_wasDisabled = disabled;
    if (m_screen != Screen::Table) return;
    if (m_bossSayDue && m_handCount && settled()) {  // alert_debuff, once the hand is selectable
        using namespace snd;
        m_bossSayDue = false, m_bossSayAt = m_bossJuiceAt = m_frames + 3;
        sound.play(kWhoosh1, q(0.55), q(0.62), 3);
        for (int i = 1; i <= 4; i++) sound.play(kCancel, q(0.7 + 0.05 * i), q(0.7), 3 + 6 * (i - 1));
    }
    if (m_endT && --m_endT == 0) { if (m_sweepK >= 0) sweepNext(); else endRound(); }
    if (m_outroT && (m_outroT - 1) % kNoteTime == 0) {
        m_jiggle += 4;
        if (const int n = outroNote((m_outroT - 1) / kNoteTime); n >= 0 && m_run.notes[n].joker < run::kMaxJokers) m_kickJ[m_run.notes[n].joker] = m_real;
    }
    if (m_outroT && outroNote((m_outroT++ - 1) / kNoteTime) < 0) m_outroT = 0, m_screen = m_after, sweepStart();
    if (const run::Beat* b = beatNow(); b && beatAge() == 0) {
        m_jiggle += 4;  // card_eval_status_text: jiggle + 0.7
        if (b->joker) m_kickJ[b->index] = m_real;
        if (b->alsoJoker >= 0) m_kickJ[b->alsoJoker] = m_real;
        if (const int h = b->joker ? b->alsoCard : b->index; b->held && h >= 0 && h < m_handCount) m_juice[h] = 24;  // a held card's beat shakes it
        else if (b->alsoCard >= 0) m_kickC[b->alsoCard] = m_real;
        else if (!b->joker && !b->held && b->index < kHand) m_kickC[b->index] = m_real;
        for (int k = 0; k < kHand; k++) if (b->kicks >> k & 1) m_kickC[k] = m_real;
    }
    // level_up_hand (CE:464-485): the Joker that levels the played hand shakes 3 more times as chips, mult and level change
    if (const run::Beat* b = beatNow(); b && b->joker && b->kind == run::Beat::LevelUp && beatAge() && beatAge() % 11 == 0 && beatAge() <= 33) m_kickJ[b->index] = m_real;
    if (m_hookHold) { if (m_hookHold > 1 || !m_goneCount) m_hookHold--; }  // and until BL_14's cards are off screen, at any speed
    else if (m_scoreT && m_scoreT++ >= m_playedCount * 6 + 16 + m_run.last.beatCount * kCardBeat + kTotalLen + kAfterTotal) finishScoring();
}
// game.lua:2484-2496: the game speed, plus a catch-up while a hand scores or the round ends. Ticks per frame in quarter steps. Game speed counts only while a hand scores (docs/settings-menu.md 4):
// everything else runs at 1, and what is drawn on its own clock (m_real) never changes speed.
int MainScene::ticks() {
    const bool run = m_screen == Screen::BlindSelect || m_screen == Screen::Table || m_screen == Screen::Shop || m_screen == Screen::Pack ||
                     m_screen == Screen::CashOut || m_screen == Screen::Won || m_screen == Screen::GameOver;
    const uint8_t phase = m_screen != Screen::Table ? 0 : m_scoreT ? 1 : m_endT || m_outroT ? 2 : 0;
    // a used card's show (its events run on TIMERS.TOTAL) and a level-up: at speed, no catch-up. k_nope_ex holds in real time,
    // so it stays readable at 4 (the original's hold is 1.4 s + 0.1 on TOTAL)
    const bool nope = using_() && m_use.nope && useT() >= m_use.pop && useT() < m_use.pop + kNopeHold;
    const bool sped = (using_() && !nope) || m_levelUp.type != -1;
    int q = phase == 1 || sped ? speedQ() : 4;
    if ((run && m_overlay != Overlay::None) || m_collectionReturn.on) q = 0;  // paused: the run waits under the overlay
    if (phase != m_accPhase) m_acc = 0, m_accPhase = phase;  // the catch-up starts again when the state changes
    if (phase) {  // the catch-up grows while it lasts, to a cap (game.lua:2490-2496); m_acc is it x 1200
        m_acc = m_acc + q < 16 * 1200 ? m_acc + q : 16 * 1200;
        if (m_acc > 2 * 1200) q += (m_acc - 2 * 1200) / 300;
    }
    m_speedAcc += q;
    int n = m_speedAcc / 4;
    if (n > 8) n = 8;  // shortcut: tick cap 8/frame; raise if a long hand's end looks slow
    m_speedAcc -= n * 4;
    if (m_speedAcc > 8) m_speedAcc = 8;  // don't bank a backlog past the cap
    return n;
}

void MainScene::frame() {
    m_real++;
    const uint16_t t0 = COUNTERS[1].value;  // psyqo's clock: hblanks, 64 us each
    const int steps = ticks();
    for (int i = 0; i < steps; i++) tick();
    if (m_held >= 0 && ++m_heldFor >= m_repress) m_repress = 6, m_heldFor = 0, pressed({Pad::Event::ButtonPressed, Pad::Pad::Pad1a, Pad::Button(m_held)});  // real time, as dt
    if (m_skinsIn != sound.skinsReady()) m_skinsIn = !m_skinsIn, m_clutDirty = true, LOG("face card art: %s", m_skinsIn ? "in" : "out");
    if (m_clutDirty) m_clutDirty = false, uploadCluts();
    if (m_overlay == Overlay::Customize) uploadBigSkin();
    edUpdate();  // before anything is drawn, so no upload waits on the GPU mid-frame
    {  // the offset PSYQo set for this buffer, moved; it sets its own again at the next swap
        // common_events.lua:1142-1145, with the default 50 of Screenshake. shortcut: no lean towards the cursor nor drift, smooth
        // there but whole-pixel jumps of the picture here, which read as shakes; only with sub-pixel drawing
        m_roomX = int16_t((m_jiggle * isin(108 * int(m_real)) / 4096 + 8) >> 4), m_roomY = int16_t((m_jiggle * isin(119 * int(m_real)) / 4096 + 8) >> 4);
        shift(0, 0);
        m_jiggle = m_jiggle * 11 / 12;  // eases off (common_events.lua:1142)
    }
    {  // debug: log frames that took more than one vsync
        static uint32_t last; uint32_t v = viewer.gpu().getFrameCount();
        // What the last frame did, kept and printed once the card is idle, so that printing doesn't slow a save further.
        if (last && v - last > 1) {
            const uint16_t all = uint16_t(t0 - m_perf.start);
            if (m_slowCount < kSlowKept) m_slow[m_slowCount++] = {m_real - 1, m_perf.card, uint16_t(v - last), m_perf.game, m_perf.draw, uint16_t(all - m_perf.game - m_perf.draw), uint16_t(m_perf.vram >> 10), uint8_t(m_loggedScreen), m_perf.ticks, uint8_t(sound.state())};
            else m_slowMissed++;
        }
        last = v;
        if (v >= m_beatAt) m_beatAt = v + 300, LOG("beat: %d vsyncs", int(v));  // tools/run.sh stamps it with the real time
        if (m_slowCount && (!cardAtWork() || m_slowCount == kSlowKept)) {
            for (int i = 0; i < m_slowCount; i++) {
                const Slow& s = m_slow[i];
                auto ms = [](int hblanks) { return hblanks * 64 / 1000; };
                LOG("slow frame: %d vsyncs, %s, frame %d: game %d ms, draw %d ms, rest %d ms, ticks %d, vram %d KB, cd %d, card %s", s.vsyncs, kScreenNames[s.screen], int(s.at), ms(s.game), ms(s.draw),
                    ms(s.rest), s.ticks, s.vram, s.cd, s.card ? s.card : "idle");
            }
            if (m_slowMissed) LOG("slow frames not kept: %d", m_slowMissed);
            m_slowCount = m_slowMissed = 0;
        }
        m_perf = {.start = t0, .ticks = uint8_t(steps), .card = cardAtWork() ? m_cardWhat : nullptr};
    }
    psyqo::Prim::TPage dither;  // the GPU's own dither, for the shaded panels and tinted art; textured shapes keep it
    dither.attr.setDithering(CRT);
    viewer.gpu().sendPrimitive(dither);
    writeSave();
    writeProfile();
    if (m_profRetryAt && m_frames >= m_profRetryAt && !cardAtWork()) readProfile();
    if (m_frames % 20 == 0 && (m_screen == Screen::Table || m_screen == Screen::Shop || m_screen == Screen::Pack || m_screen == Screen::BlindSelect))
        m_book.check(m_run);
    debugTick();
    if (m_screen != m_loggedScreen) LOG("screen %s", kScreenNames[int(m_screen)]), m_loggedScreen = m_screen;
    m_perf.game = uint16_t(COUNTERS[1].value - t0);
    m_under = m_overlay != Overlay::None;
    if (m_screen != Screen::Shop && m_screen != Screen::BlindSelect && m_screen != Screen::RunInfo) m_side = -1;  // only those two have it
    // shortcut: the deck view's 52+ cards cost about 11 ms, so the run under it isn't drawn (the felt shows at its border); draw it if a cheaper card comes
    if (m_overlay == Overlay::DeckView) drawFelt();
    else switch (m_screen) {
        case Screen::Menu: drawMenu(); break;
        case Screen::Setup: drawSetup(); break;
        case Screen::Seed: drawSeed(); break;
        case Screen::BlindSelect: drawBlindSelect(); break;
        case Screen::Table:
            drawTable();
            break;
        case Screen::Shop: drawShop(); break;
        case Screen::Pack: drawPack(); break;
        case Screen::CashOut: case Screen::Won: case Screen::GameOver: drawPrompt(); break;
        case Screen::Deck: drawDeck(); break;
        case Screen::RunInfo: drawRunInfo(); break;
        case Screen::Collection: drawCollection(); break;
    }
    drawUse();
    if (m_use.at && !using_()) {  // the show is over: input comes back, the picks drop, a finished pack closes
        m_use.at = 0;
        if (m_use.settle) handChanged(m_hand, m_handCount);
        if (m_use.close) leavePack(false);
    }
    drawBurning(), drawParticles();  // over the screen, under the tutorial
    tutFrame();
    drawWipe();
    m_fx = -1;  // a focus no screen's tabs used
    m_under = false;
    drawOverlay();
    drawToast();
    drawSaving();
    music(), hear();
    m_perf.draw = uint16_t(COUNTERS[1].value - t0 - m_perf.game), m_lastDraw = m_perf.draw;
    sound.frame(viewer.gpu().getFrameCount());
}
// What the buttons change, but not what has focus or is picked.
uint32_t MainScene::pressState() const {
    uint32_t h = 0;
    for (const int v : {int(m_screen), int(m_overlay), int(m_otab), int(m_wipeAt != 0), int(m_sortSuit), int(m_challengeTab), int(m_continueTab), int(m_seeded), int(m_deck), int(m_stake), int(m_chPage), int(m_chSel),
                        int(m_typed.count), int(m_book.p.highContrast), int(m_book.p.skin[0] | m_book.p.skin[1] << 3 | m_book.p.skin[2] << 6 | m_book.p.skin[3] << 9), int(m_book.p.allUnlocked), int(m_audioTab), m_run.money, m_run.hands, m_run.discards, int(m_run.shelfCount), m_run.jokers.count, m_run.itemCount, int(m_run.offerCount), int(m_use.at), int(m_run.boss)})
        h = h * 31 + uint32_t(v);
    return h;
}
// The sounds that follow a timeline or something on show, once a frame after the drawing.
void MainScene::hear() {
    using namespace snd;
    sound.levels(m_book.p.volume[0], m_book.p.volume[1], m_book.p.volume[2]);
    if (m_volumeMoved && m_overlay != Overlay::Settings) m_volumeMoved = false, m_book.dirty = true;  // saved once, not at each step
    const bool table = m_screen == Screen::Table, shop = m_screen == Screen::Shop, pack = m_screen == Screen::Pack;
    // Focus on another card, Joker or item (Card:hover).
    const bool cards = m_overlay == Overlay::None && ((table && m_button < 0 && !m_scoreT) || (shop && (m_row < 2 || m_tray >= 0)) || pack || (m_screen == Screen::Collection && m_tab >= 0));
    const uint32_t place = !cards ? 0 : 1u << 31 | uint32_t(m_screen) << 24 | uint32_t(table ? (m_tray + 1) * 64 + m_cursor : (shop ? (m_tray + 1) * 256 : 0) + m_row * 64 + m_at);
    if (place != m_heardPlace && cards && m_heardPlace) {
        const prof::Kind k = m_screen == Screen::Collection && m_tab >= 0 ? kTabs[m_tab] : prof::kJoker;
        const int per = between(q(0.55), q(0.65));
        if (k == prof::kTag) sound.play(kPaper1, per, q(0.42)), sound.play(kTarot2, per, q(0.09));
        else if (k == prof::kBlind) sound.play(kChips1, per, q(0.12));
        else sound.play(kPaper1, between(q(0.9), q(1.1)), q(0.35));
    }
    const int said = m_tutPart != tut::kNone ? m_tutStep + 1 : 0;
    if (said != m_heardTut && said) voices(2 * tut::kSteps[m_tutStep].count + 1);
    m_heardTut = said;
    m_heardPlace = place;
    if (m_wipeAt && passed(m_wipeAt + kWipe / 2)) sound.play(kCardFan2);
    if (m_screen == Screen::Menu) {  // set_screen_positions: the card, then the logo
        auto at = [&](int t) { return m_heardMenu < t && m_menuT >= t; };
        const bool boot = m_intro == &kFromSplash;
        if (m_menuT < m_heardMenu) m_heardMenu = 0;
        if (at(1)) {
            if (boot) sound.play(kWhoosh1, between(q(0.3), q(0.4)), q(0.3)), crumple(q(0.6), q(0.8), q(0.65));
            else sound.play(kWhoosh1, between(q(0.6), q(0.7)), q(0.3)), crumple(q(1.2), q(1.4), q(0.8));
        }
        if (at(m_intro->logoAt)) sound.play(boot ? kMagicCrumple2 : kMagicCrumple3, boot ? 4096 : q(1.3), q(0.9)), sound.play(kWhoosh1, q(0.4), q(0.8));
        m_heardMenu = m_menuT;
    } else m_heardMenu = 0;
    if (m_screen == Screen::BlindSelect && passed(m_blindAt)) sound.play(kCancel);
    if (table) {
        if (passed(m_flyAt)) sound.play(kTimpani, q(0.8)), sound.play(kGeneric1);
        if (passed(m_flyAt + 18)) sound.play(kChips1, between(q(0.55), q(0.65)), q(0.42)), sound.play(kGoldSeal, between(q(1.85), q(1.95)), q(0.26));
        hearHand();
    }
    for (const FiredTag& f : m_fired) if (f.at && f.nope) {
        if (passed(f.at + 12)) sound.play(kCancel, q(1.4), q(0.5));
        if (passed(f.at + 18)) sound.play(kCancel, q(1.26), q(0.5));
    } else if (f.at && passed(f.at)) sound.play(kGeneric1, between(q(0.9), 4096), q(0.8)), sound.play(kHolo1, between(q(1.2), q(1.3)), q(0.4));
    if (m_screen == Screen::CashOut) {
        if (passed(m_cashAt)) sound.play(kCardFan2);
        CashRow rows[10];
        const int n = cashRows(rows);
        for (int i = 0; i < n; i++) {
            const uint32_t at = m_cashAt + 20 + i * kCashRow;
            const int per = q(0.95) + q(0.06) * i, coins = rows[i].dollars;
            if (passed(at)) sound.play(kCancel, per), sound.play(kHighlight1, per * 3 / 2, q(0.2));
            if (passed(at) && rows[i].slot >= 0) m_kickJ[rows[i].slot] = m_real;  // CE:1017: its Joker shakes as its row comes
            if (coins > 60) { if (passed(at + 4)) sound.play(kCoin3, between(q(0.9), q(1.1)), q(0.7)), sound.play(kCoin6, q(1.3), q(0.8)); }
            else for (int k = 1; k <= coins; k++) if (passed(at + 4 * k)) sound.play(kCoin3, between(q(0.9), q(1.1)), coins > 20 ? q(0.5) : q(0.7));
        }
        if (passed(m_cashAt + 20 + n * kCashRow)) sound.play(kCoin6, q(0.95) + q(0.06) * n);
    }
    if (shop && passed(m_shopAt)) sound.play(kCardFan2);
    if (m_redeemAt && passed(m_redeemAt + 24)) sound.play(kCard1), sound.play(kCoin1);
    if ((shop && passed(m_appearAt)) || (pack && passed(m_appearAt + (m_packTile >= 0 ? kPackShake : 0)))) sound.play(kWhoosh1, between(q(0.6), q(0.7)), q(0.3)), crumple(q(1.2), q(1.4), q(0.8));
    if (pack && m_packTile >= 0 && passed(m_appearAt + 24)) sound.play(kExplosionBuildup1);
    if (pack && m_packTile >= 0 && passed(m_appearAt + kPackShake - 1)) sound.play(kExplosionRelease1);
    // A Joker's or the Boss's note, one at a time.
    const int note = m_noteT ? 1 + (m_noteT - 1) / kNoteTime : m_outroT ? 100 + (m_outroT - 1) / kNoteTime : 0;
    if (note != m_heardNote && note) {
        const int i = note < 100 ? note - 1 : -1;
        if (i < 0 ? outroNote(note - 100) >= 0 : i < m_run.noteCount && (m_run.notes[i].joker >= 0 || noteJoker() >= 0)) sound.play(kGeneric1);  // card_eval_status_text
        if (i >= 0 && i < m_run.noteCount && eaten(m_run.notes[i].what)) {  // the Joker that shrinks with discards, on a discard
            sound.play(kTarot1, 4096, 4096, 8);
            if (m_sold.who == m_run.notes[i].who && !m_sold.at) burn(m_sold.tile, m_sold.x, m_sold.y, grey(0x80), kArtW, kArtH, {}, true);
        }
        else if (i >= 0 && i < m_run.noteCount && m_run.notes[i].who == run::jokerName(run::J_149)) sound.play(kTimpani, 4096, 4096, 24), sound.play(kGeneric1, 4096, 4096, 24);  // after the blind's own
    }
    m_heardNote = note;
    hearUse();
    // ease_dollars, except what a hand's own beats tell, and a run being started or picked up.
    if (m_run.money - m_goldOwed != m_heardMoney && !m_scoreT && !using_()) {
        if (m_heardScreen != Screen::Menu && m_heardScreen != Screen::Setup && m_heardScreen != Screen::GameOver && m_screen != Screen::Menu) sound.play(kCoin1);
        m_heardMoney = m_run.money - m_goldOwed;
    }
    m_heardScreen = m_screen;
    if ((m_book.toastCount > 0 && m_book.toastAt) != m_heardToast)
        if (m_heardToast = !m_heardToast; m_heardToast) sound.play(kHighlight1, 4096, q(0.5)), sound.play(kFoil2, q(0.5), q(0.4));
    if (m_unlockAt && passed(m_unlockAt)) {
        for (const Play& p : kUnlockSounds) sound.play(p.s, p.per, p.vol, p.wait);
        if (m_book.p.pendingCount && prof::Kind(m_book.p.pending[0].kind) == prof::kJoker)
            for (const Play& p : kJokerUnlockSounds) sound.play(p.s, p.per, p.vol, p.wait);
    }
    hearLoops();
    m_heardTo = m_frames;
}
// The hand being scored (docs/sound.md 5.3).
void MainScene::hearHand() {
    using namespace snd;
    const run::HandResult& r = m_run.last;
    if (!m_scoreT) { m_heardStep = m_heardScore = m_heardOrgan = 0; return; }
    auto at = [&](int t) { return m_heardScore < t && m_scoreT >= t; };
    for (int i = 0, k = 0; i < m_playedCount; i++)
        if (r.scoring >> i & 1) { if (at(m_playedCount * 6 + 1 + 3 * k)) sound.play(kCardSlide1, q(0.85) + q(0.04) * k); k++; }
    const int total = m_playedCount * 6 + 16 + r.totalAt * kCardBeat, step = scoreStep();
    if (at(m_playedCount * 6 + 16) && r.blocked) nope(), m_bossJuiceAt = m_frames;  // the Boss doesn't allow it
    else if (at(m_playedCount * 6 + 16) && (m_run.facing(BL_02) || m_run.facing(BL_20)) && m_run.triggered) wiggle();  // debuff_hand acted
    else if (at(m_playedCount * 6 + 16) && m_run.facing(BL_11)) sound.play(kChips2);
    if (at(total)) sound.play(kButton, q(0.9), q(0.6));
    if (at(total + kTotalMove) && r.total > 0) sound.play(kChips2);
    if (const run::Beat* b = beatNow(); b && step != m_heardStep) {
        const int p = q(0.8) + q(0.2) * (30 + 8 * (step - 1)) / 100;
        if (b->edition) sound.play(kFoil2, p, q(0.3));
        else switch (b->kind) {
            case run::Beat::Chips: sound.play(kChips1, p); break;
            case run::Beat::Mult: sound.play(kMulthit1, p); break;
            case run::Beat::XMult: sound.play(kMulthit2, p, q(0.7)); break;
            case run::Beat::Money: sound.play(kCoin3, p), sound.play(kCoin1); break;
            case run::Beat::Debuffed: sound.play(kCancel, p), m_bossJuiceAt = b->joker ? m_bossJuiceAt : m_frames; break;
            case run::Beat::Say: sound.play(kGeneric1, p); if (eaten(b->say)) sound.play(kTarot1, 4096, 4096, 8); break;  // the Jokers that wear out
            case run::Beat::LevelUp: sound.play(kTarot1), sound.play(kButton, q(0.9), q(0.7)); break;
            case run::Beat::Balanced: sound.play(kGong, q(0.94), q(0.3)), sound.play(kGong, q(1.41), q(0.2), 1), sound.play(kTarot1, q(1.5)); break;
        }
        // The organ's level, from the score against the target (misc_functions.lua:747), in 1/4096ths.
        const double x = b->chips * b->mult / (m_run.target() + 1);
        uint64_t bits;
        __builtin_memcpy(&bits, &x, 8);
        const int log2 = x > 1 ? int((bits >> 40) - (1023u << 12)) : 0;  // shortcut: the mantissa taken as straight, 0.09 off at most
        m_heardOrgan = log2 * 10 / 232 < q(0.4) ? log2 * 10 / 232 : q(0.4);
        m_heardMoney = m_run.money;
    }
    m_heardStep = step, m_heardScore = m_scoreT;
}
// A consumable's show, and a level going up.
void MainScene::hearUse() {
    using namespace snd;
    if (m_levelUp.type != -1)
        for (int j = 0; j <= 3; j++) if (passed(m_levelUp.at + 54 * j)) {  // card.lua:1265: a button as the hand shows (0.8); drawing it clears it (1.1)
            if (j == 0) sound.play(kButton, q(0.8), q(0.7));
            else sound.play(kTarot1);
            if (j == 3) sound.play(kButton, q(0.9), q(0.7));
        }
    if (!m_use.at) return;
    const UseShow& u = m_use;
    auto on = [&](int t) { return t < kNoBeat && passed(u.at + t); };
    if (on(kUseIn)) sound.play(kTarot1);
    if (u.kind == kUseFlip)  // the cards turn over and back
        for (int k = 0; k < u.n; k++) {
            const int d = u.n > 1 ? q(0.3) * k / (u.n - 1) : 0;
            if (on(flipDown(k))) sound.play(kCard1, q(1.15) - d);
            if (on(flipUp(k))) sound.play(kTarot2, q(0.85) + d, q(0.6));
        }
    if (on(u.pop)) {
        if (u.nope) nope();
        else if (u.popAge >= 0) { for (int i = 0; i < m_run.jokers.count; i++) if (m_run.jokers.list[i].age == u.popAge) editionSound(m_run.jokers.list[i].edition); }
        else if (u.newAge >= 0) sound.play(kTimpani);
        else if (const run::Card& c = m_run.cards[u.ids[0]]; c.seal != u.old[0].seal) sound.play(kGoldSeal, q(1.2), q(0.4));
        else editionSound(c.edition);
    }
    if (u.made_ < kNoBeat) for (int j = 0; j < (u.itemsFrom >= 0 ? m_run.itemCount - u.itemsFrom : 1); j++) if (on(u.made_ + 24 * j)) sound.play(kTimpani);
    if (on(u.money_)) sound.play(kTimpani), sound.play(kCoin1), m_heardMoney = m_run.money;
}
// modulate_sound's four loops, eased by 1/60 a frame. The mult flame is as strong as the chip one here.
void MainScene::hearLoops() {
    const bool on = m_screen == Screen::Table;
    const int flame = on ? int((m_flame + m_flameVel) * 409.6f) : 0, f = flame < 4096 ? flame : 4096, rise = on ? int(m_flameChange * 4096) : 0, third = q(0.3);
    const int want[4] = {f > third ? (f - third) * 8 / 7 : 0, f < third ? f * 3 : q(0.9), rise * 8 / 10 < 4096 ? rise * 8 / 10 : 4096,  // misc_functions.lua:752
                          m_heardOrgan * 6 / 10 * (m_book.p.volume[1] + 100) / 200};
    for (int i = 0; i < 4; i++) m_loopVol[i] += (want[i] * 256 - m_loopVol[i]) / 60, sound.ambient(i, m_loopVol[i] / 256);
}
// modulate_sound: the song each screen wants. The ones not here lie over another and keep its song.
void MainScene::music() {
    const bool boss = m_run.blind == run::kBoss;
    switch (m_screen) {
        case Screen::Menu: case Screen::Setup: case Screen::Seed: case Screen::BlindSelect: sound.music(m_splash ? snd::kPad : snd::kMusic1); break;
        case Screen::Table: case Screen::CashOut: case Screen::Won: sound.music(boss ? snd::kMusic5 : snd::kMusic1); break;
        case Screen::GameOver: sound.music(boss ? snd::kMusic5Slow : snd::kMusic1Slow); break;
        case Screen::Shop: sound.music(snd::kMusic4); break;
        case Screen::Pack: sound.music(run::packDef(m_run.pack).kind == run::PackKind::Celestial ? snd::kMusic3 : snd::kMusic2); break;
        default: break;
    }
}

}  // namespace

// The card driver's next transfer (tools/card_driver.py), once the card has rested: 16 ms since the last one ended, the BIOS's
// pace of a sector a vblank. The timer can fire early, as psyqo's clock is only read when a frame ends, so time is checked here.
static eastl::function<void()> s_cardNext;
volatile uint16_t g_cardSince;
static void cardWait() {
    constexpr int kRest = 250;  // hblanks
    const int left = kRest - uint16_t(COUNTERS[1].value - g_cardSince);
    if (left > 0) { viewer.gpu().armTimer(viewer.gpu().now() + left * 64, [](uint32_t) { cardWait(); }); return; }
    auto go = eastl::move(s_cardNext);
    s_cardNext = nullptr, go();
}
void cardLater(eastl::function<void()>&& start) {
    s_cardNext = eastl::move(start);
    cardWait();
}

int main() { return viewer.run(); }
