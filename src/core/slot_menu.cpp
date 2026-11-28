#include "core/slot_menu.h"

#include <imgui.h>

#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "common/rdrvr_api.h"
#include "core/api.h"
#include "core/config.h"
#include "core/controllers.h"
#include "core/hands.h"
#include "core/holster.h"
#include "core/log.h"
#include "core/xr.h"

namespace rdrvr::slot_menu {
namespace {

constexpr int kWeaponCount = 38;  // eWeapon 0..37 (holster.cpp's kWeaponLabel)
constexpr int kCols = 8, kRowsMax = 8;
constexpr int kFists = -1;        // a box's weapon: the fists
constexpr double kTapMs = 120.0;  // a short press's tap for the game, after its release
constexpr double kFadeInMs = 100.0, kGrowMs = 400.0;  // the panel's fade in; a highlighted box's growth
// the panel: the menu's 1024 x 768 image on a 0.55 x 0.4125 m quad, its centre kLift above the hand at the press and kAhead
// beyond it (away from the head), level, facing the head. Positions below are metres from the hand at the press, along the
// head's right and up then
constexpr float kPanelW = 0.55f, kPanelH = kPanelW * 0.75f, kLift = 0.155f, kAhead = 0.04f;
constexpr float kColW = 0.060f, kColGap = 0.006f, kBoxH = 0.030f, kRowGap = 0.005f;
constexpr float kRow0 = 0.040f;   // the column names' bottom above the hand: the hand starts in the clear (nothing picked)
constexpr float kHeadH = 0.022f;  // the column names' height, the first box above them
constexpr float kHyst = 0.006f;   // a highlighted box stays highlighted while the hand is this near it

const char* const kCatName[kCols] = {"Sidearms", "Repeaters", "Rifles", "Shotguns", "Throwables", "Melee", "Lasso", "Fists"};
// the boxes' labels (6 cm wide): by eWeapon
const char* const kShort[kWeaponCount] = {
    "Volcanic",   "Semi-Auto",   "High Power",   "Mauser",      "Cattleman",   "Schofield",   "Double-Action", "LeMat",
    "Carbine",    "Winchester",  "Henry",        "Evans",       "Springfield", "Bolt Action", "Buffalo",       "Sawed-off",
    "Double-Barrel", "Pump-action", "Semi-Auto SG", "Rolling Block", "Carcano", "Lasso",       "Knife",         "Fire Bottle",
    "Dynamite",   "Throw. Knife", "Gatling",     "Browning",    "Cannon",      "Tomahawk",    "Bow",           "Explosive",
    "Zombie Spit", "Torch",      "Blunderbuss",  "Holy Water",  "Zombie Bait", "Boom Bait"};

// a weapon's column; -1: not offered (the mounted guns 26-28, the zombie spit 32)
int category(int w) {
    if (w >= 0 && w <= 7) return 0;
    if (w >= 8 && w <= 11) return 1;
    if ((w >= 12 && w <= 14) || w == 19 || w == 20 || w == 30 || w == 31) return 2;
    if ((w >= 15 && w <= 18) || w == 34) return 3;
    if ((w >= 23 && w <= 25) || (w >= 35 && w <= 37)) return 4;
    if (w == 22 || w == 29 || w == 33) return 5;
    if (w == 21) return 6;
    return -1;
}

struct Box {
    int weapon = kFists;
    int col = 0;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // metres from the hand at the press (right, up)
};
struct Layout {
    int n = 0, ncols = 0;
    Box box[kCols * kRowsMax];
    int col_cat[kCols] = {};
    float col_x0[kCols] = {};
};

std::atomic<bool> g_enabled{true};
std::atomic<int> g_hold{300};
std::atomic<bool> g_shown{false};
std::atomic<uint64_t> g_opens{0}, g_picks{0}, g_cancels{0}, g_taps{0};

std::mutex g_mx;  // everything below: the pad's poll writes, the XR frame end (menu.cpp) reads
// each controller's upper button: 0 idle (the game's), 1 held back (a menu may open; let go first: a tap), 2 holding the
// menu open, 3 swallowed until its release (the menu cancelled under it: no tap), 4 the game's (began while the menu could
// not open, or the wrist HUD's)
int g_state[2] = {0, 0};
bool g_was[2] = {false, false};
double g_down_ms[2] = {0, 0}, g_tap_until[2] = {0, 0};
int g_ctrl = -1;  // the controller holding the menu open
double g_open_ms = 0.0;
float g_start[3] = {};                  // the hand at the press (LOCAL)
float g_right[3] = {1, 0, 0}, g_fwd[3] = {0, 0, -1};  // the head's right and forward then, level (LOCAL)
float g_yaw_q[4] = {0, 0, 0, 1};        // the panel's turn: the head's yaw then
Layout g_lay;
bool g_known = false;                   // the plugin has posted the owned weapons
int g_in_hand = -1;                     // the weapon in hand at the open
int g_sel = -1;                         // the highlighted box (index into g_lay.box), -1 none
double g_sel_ms = 0.0;
float g_hand_xy[2] = {0, 0};            // the hand now, as the boxes are (for the drawn pointer)

bool hand_pos(int c, float out[3]) {
    const hands::Hand hd = hands::get(c);
    if (!(hd.grip_valid || hd.valid)) return false;
    std::memcpy(out, hd.grip_valid ? hd.grip_pos : hd.pos, 12);
    return true;
}

void build(const RdrvrActorState& st) {
    Layout L;
    int rows[kCols] = {};
    int ws[kCols][kRowsMax] = {};
    g_known = st.valid && st.owned_tick != 0;
    if (g_known)
        for (int w = 0; w < kWeaponCount; ++w)
            if ((st.owned >> w) & 1ull) {
                const int c = category(w);
                if (c >= 0 && rows[c] < kRowsMax) ws[c][rows[c]++] = w;
            }
    ws[7][0] = kFists;
    rows[7] = 1;
    int cols[kCols], nc = 0;
    for (int c = 0; c < kCols; ++c)
        if (rows[c]) cols[nc++] = c;
    const float total = nc * kColW + (nc - 1) * kColGap;
    for (int i = 0; i < nc; ++i) {
        const int c = cols[i];
        const float x0 = -0.5f * total + i * (kColW + kColGap);
        L.col_cat[i] = c;
        L.col_x0[i] = x0;
        for (int r = 0; r < rows[c]; ++r) {
            Box& b = L.box[L.n++];
            b.weapon = ws[c][r];
            b.col = i;
            b.x0 = x0;
            b.x1 = x0 + kColW;
            b.y0 = kRow0 + kHeadH + r * (kBoxH + kRowGap);
            b.y1 = b.y0 + kBoxH;
        }
    }
    L.ncols = nc;
    g_lay = L;
}

void begin(int c, double now) {
    float p[3];
    if (!hand_pos(c, p)) return;
    xr::EyeView v[2];
    float yaw = 0.0f;
    if (xr::eye_views_peek(v)) {
        const float* q = v[0].orientation;
        const float fx = -2.0f * (q[0] * q[2] + q[3] * q[1]), fz = -(1.0f - 2.0f * (q[0] * q[0] + q[1] * q[1]));
        yaw = std::atan2(-fx, -fz);  // the head's yaw (as the mod's menu is placed): the panel level, facing the eyes
    }
    g_right[0] = std::cos(yaw), g_right[1] = 0.0f, g_right[2] = -std::sin(yaw);
    g_fwd[0] = -std::sin(yaw), g_fwd[1] = 0.0f, g_fwd[2] = -std::cos(yaw);
    g_yaw_q[0] = 0.0f, g_yaw_q[1] = std::sin(0.5f * yaw), g_yaw_q[2] = 0.0f, g_yaw_q[3] = std::cos(0.5f * yaw);
    std::memcpy(g_start, p, sizeof(p));
    RdrvrActorState st{};
    const bool have = api::actor_state(&st);
    build(have ? st : RdrvrActorState{});
    g_in_hand = have ? st.weapon : -1;
    g_ctrl = c;
    g_open_ms = now;
    g_sel = -1;
    g_hand_xy[0] = g_hand_xy[1] = 0.0f;
    g_state[c] = 2;
    g_shown.store(true, std::memory_order_relaxed);
    g_opens.fetch_add(1, std::memory_order_relaxed);
    controllers::pulse(c, 0.1f, 12);
    log::info("[slotmenu] the %s hand's %s held %d ms: the weapon menu (%d columns, %d boxes%s), the weapon in hand %d", c ? "right" : "left",
              c ? "B" : "Y", g_hold.load(std::memory_order_relaxed), g_lay.ncols, g_lay.n, g_known ? "" : "; the owned weapons not known yet", g_in_hand);
}

void steer(double now) {
    float p[3];
    if (g_ctrl < 0 || !hand_pos(g_ctrl, p)) return;
    float d[3];
    for (int k = 0; k < 3; ++k) d[k] = p[k] - g_start[k];
    const float x = d[0] * g_right[0] + d[1] * g_right[1] + d[2] * g_right[2];
    const float y = d[1];  // (level: the world's up)
    g_hand_xy[0] = x, g_hand_xy[1] = y;
    int sel = -1;
    if (g_sel >= 0 && g_sel < g_lay.n) {  // kept while near it
        const Box& b = g_lay.box[g_sel];
        if (x >= b.x0 - kHyst && x <= b.x1 + kHyst && y >= b.y0 - kHyst && y <= b.y1 + kHyst) sel = g_sel;
    }
    if (sel < 0)
        for (int i = 0; i < g_lay.n; ++i) {
            const Box& b = g_lay.box[i];
            if (x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1) {
                sel = i;
                break;
            }
        }
    if (sel != g_sel) {
        g_sel = sel;
        g_sel_ms = now;
        if (sel >= 0) controllers::pulse(g_ctrl, 0.1f, 10);  // a light tick at each new box
    }
}

void close_menu(const char* why, bool pick) {
    const int c = g_ctrl;
    if (c < 0) return;
    if (pick && g_sel >= 0 && g_sel < g_lay.n) {
        const int w = g_lay.box[g_sel].weapon;
        holster::menu_draw(c, w == kFists ? -1 : w);
        g_picks.fetch_add(1, std::memory_order_relaxed);
        controllers::pulse(c, 0.2f, 15);
        log::info("[slotmenu] %s: the %s into the %s hand", why, w == kFists ? "fists" : holster::weapon_label(w), c ? "right" : "left");
    } else {
        g_cancels.fetch_add(1, std::memory_order_relaxed);
        log::info("[slotmenu] %s: nothing picked", why);
    }
    g_ctrl = -1;
    g_sel = -1;
    g_shown.store(false, std::memory_order_relaxed);
}

}  // namespace

void init() {
    g_enabled = config::get_bool("SlotMenu", "Enabled", true);
    int ms = config::get_int("SlotMenu", "HoldMs", 300);
    g_hold = ms < 150 ? 150 : ms > 1000 ? 1000 : ms;
    log::info("[slotmenu] the slot weapon menu %d: the upper button (B / Y) held %d ms on a hand opens it there", g_enabled.load() ? 1 : 0,
              g_hold.load());
}

bool enabled() { return g_enabled.load(std::memory_order_relaxed); }
void set_enabled(bool on, bool save) {
    g_enabled = on;
    if (save) config::set("SlotMenu", "Enabled", on ? "1" : "0");
    if (!on) cancel();
}
int hold_ms() { return g_hold.load(std::memory_order_relaxed); }
void set_hold_ms(int ms, bool save) {
    g_hold = ms < 150 ? 150 : ms > 1000 ? 1000 : ms;
    if (save) config::set("SlotMenu", "HoldMs", std::to_string(g_hold.load()));
}

void poll(double now, const bool up[2], const bool wrist[2], bool allowed, bool taken[2], bool tap[2]) {
    std::lock_guard lock(g_mx);
    const bool on = g_enabled.load(std::memory_order_relaxed);
    for (int c = 0; c < 2; ++c) {
        taken[c] = false;
        const bool d = up[c];
        if (d && !g_was[c]) {  // a press: the menu's to time, unless it cannot open now (the game's, untouched)
            g_down_ms[c] = now;
            g_state[c] = on && allowed && !wrist[c] && g_ctrl < 0 ? 1 : 4;
        } else if (!d && g_was[c]) {  // a release
            if (g_state[c] == 2 && g_ctrl == c) close_menu("let go", true);
            else if (g_state[c] == 1) {  // a short press: a tap of the button for the game
                g_tap_until[c] = now + kTapMs;
                g_taps.fetch_add(1, std::memory_order_relaxed);
            }
            g_state[c] = 0;
        }
        g_was[c] = d;
        if (d && g_state[c] == 1 && now - g_down_ms[c] >= g_hold.load(std::memory_order_relaxed)) {
            if (on && allowed && g_ctrl < 0) begin(c, now);
            if (g_state[c] != 2) g_state[c] = 3;  // (the hand untracked, or the menu not allowed by now: swallowed, no tap)
        }
        taken[c] = d && (g_state[c] == 1 || g_state[c] == 2 || g_state[c] == 3);
        tap[c] = !d && now < g_tap_until[c];
    }
    if (g_ctrl >= 0) {
        if (!on || !allowed) {
            const int c = g_ctrl;
            close_menu(!on ? "turned off" : "no longer allowed (a menu, a cutscene)", false);
            if (g_state[c] == 2) g_state[c] = 3;
        } else {
            steer(now);
        }
    }
}

void cancel() {
    std::lock_guard lock(g_mx);
    if (g_ctrl >= 0) {
        const int c = g_ctrl;
        close_menu("cancelled (the controllers stopped)", false);
        if (g_state[c] == 2) g_state[c] = 3;
    }
}

bool shown() { return g_shown.load(std::memory_order_relaxed); }

bool quad(float pos[3], float orient[4], float size[2]) {
    std::lock_guard lock(g_mx);
    if (g_ctrl < 0) return false;
    for (int k = 0; k < 3; ++k) pos[k] = g_start[k] + kAhead * g_fwd[k] + (k == 1 ? kLift : 0.0f);
    std::memcpy(orient, g_yaw_q, sizeof(g_yaw_q));
    size[0] = kPanelW;
    size[1] = kPanelH;
    return true;
}

void draw(float w, float h) {
    Layout L;
    int sel, in_hand;
    double open_ms, sel_ms;
    bool known;
    float hx, hy;
    {
        std::lock_guard lock(g_mx);
        if (g_ctrl < 0) return;
        L = g_lay;
        sel = g_sel;
        in_hand = g_in_hand;
        open_ms = g_open_ms;
        sel_ms = g_sel_ms;
        known = g_known;
        hx = g_hand_xy[0];
        hy = g_hand_xy[1];
    }
    const double now = log::now_ms();
    float a = static_cast<float>((now - open_ms) / kFadeInMs);
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    // metres (from the hand at the press) to the image's pixels: the panel's centre is kLift above the hand
    auto px = [&](float x) { return (x / kPanelW + 0.5f) * w; };
    auto py = [&](float y) { return (0.5f - (y - kLift) / kPanelH) * h; };
    auto col = [&](int r, int g, int b, int al) { return IM_COL32(r, g, b, static_cast<int>(al * a)); };
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();
    auto text_in = [&](float x0, float y0, float x1, float y1, const char* s, ImU32 c, float size) {
        float sz = size;
        ImVec2 t = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, s);
        const float room = (x1 - x0) - 8.0f;
        if (t.x > room && t.x > 0.0f) {
            sz = sz * room / t.x;
            t = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, s);
        }
        dl->AddText(font, sz, ImVec2(0.5f * (x0 + x1 - t.x), 0.5f * (y0 + y1 - t.y)), c, s);
    };
    // the backing behind the columns
    if (L.ncols > 0) {
        const float x0 = L.col_x0[0] - 0.01f, x1 = L.col_x0[L.ncols - 1] + kColW + 0.01f;
        float top = kRow0 + kHeadH;
        for (int i = 0; i < L.n; ++i) top = L.box[i].y1 > top ? L.box[i].y1 : top;
        dl->AddRectFilled(ImVec2(px(x0), py(top + 0.01f)), ImVec2(px(x1), py(kRow0 - 0.006f)), col(10, 8, 6, 120), 10.0f);
    }
    // each column's name, under its first box
    for (int i = 0; i < L.ncols; ++i)
        text_in(px(L.col_x0[i]), py(kRow0 + kHeadH), px(L.col_x0[i] + kColW), py(kRow0), kCatName[L.col_cat[i]], col(235, 220, 190, 230),
                fs * 1.1f);
    // the boxes: the highlighted one grows (over kGrowMs) and is lit; the weapon in hand outlined
    for (int i = 0; i < L.n; ++i) {
        const Box& b = L.box[i];
        float g = 0.0f;
        if (i == sel) {
            g = static_cast<float>((now - sel_ms) / kGrowMs);
            g = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
        }
        const float gx = 0.10f * kColW * g, gy = 0.15f * kBoxH * g;
        const ImVec2 p0(px(b.x0 - gx), py(b.y1 + gy)), p1(px(b.x1 + gx), py(b.y0 - gy));
        const bool lit = i == sel;
        dl->AddRectFilled(p0, p1, lit ? col(215, 150, 40, 235) : col(25, 20, 15, 200), 6.0f);
        const bool held = b.weapon == in_hand || (b.weapon == kFists && in_hand < 0);
        dl->AddRect(p0, p1, held ? col(255, 235, 170, 255) : col(150, 130, 100, 200), 6.0f, 0, held ? 4.0f : 2.0f);
        text_in(p0.x, p0.y, p1.x, p1.y, b.weapon == kFists ? "Fists" : b.weapon >= 0 && b.weapon < kWeaponCount ? kShort[b.weapon] : "?",
                lit ? col(20, 12, 4, 255) : col(240, 232, 215, 255), fs * (1.15f + 0.15f * g));
    }
    // where the hand started (letting go there picks nothing), and the hand now
    const ImVec2 s(px(0.0f), py(0.0f));
    dl->AddCircle(s, 18.0f, col(200, 190, 170, 160), 32, 3.0f);
    text_in(s.x - 160.0f, s.y + 22.0f, s.x + 160.0f, s.y + 22.0f + fs * 1.3f, known ? "let go here: nothing" : "weapons not known yet",
            col(220, 210, 190, 200), fs);
    dl->AddCircleFilled(ImVec2(px(hx), py(hy)), sel >= 0 ? 7.0f : 10.0f, col(255, 255, 255, 220), 20);
}

void status_text(char* out, size_t len) {
    std::snprintf(out, len, "slot menu %s, hold %d ms, %s, opens %llu, picks %llu, cancels %llu, taps %llu", g_enabled.load() ? "on" : "off",
                  g_hold.load(), g_shown.load() ? "open" : "closed", static_cast<unsigned long long>(g_opens.load()),
                  static_cast<unsigned long long>(g_picks.load()), static_cast<unsigned long long>(g_cancels.load()),
                  static_cast<unsigned long long>(g_taps.load()));
}

}  // namespace rdrvr::slot_menu
