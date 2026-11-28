#pragma once
// [SlotMenu] (2026-11-27; a slot-style weapon menu in the manner of Half-Life 2 VR's, written from scratch
// for RDRVR: no code or assets of any other mod are used): a weapon menu at the hand. The upper button (B on the right
// controller, Y on the left) held [SlotMenu] HoldMs (300 ms) opens a panel just above and beyond that hand, facing the
// head: a column for each kind of weapon the player owns (sidearms, repeaters, rifles, shotguns, throwables, melee,
// lasso) and the fists, each column's weapons stacked upward from the hand. The hand moved over a box highlights it (it
// grows over 0.4 s, a light tick on the controller); the button let go takes that weapon into that hand
// (holster::menu_draw: drawn as the holsters draw, kept in the hand until another is picked or it is holstered), or puts
// the gun away for the fists; let go with nothing highlighted (the hand where it started), nothing changes. A shorter
// press reaches the game as a tap of that button at its release (120 ms), as the wrist HUD's Y does; a press that starts
// while the menu cannot open (the mod's menu, a game menu, no first person) is the game's, untouched. The panel is drawn
// by the mod's menu (menu.cpp) into its own quad, placed here; the two are never open together.

#include <cstddef>

namespace rdrvr::slot_menu {

void init();  // reads [SlotMenu] Enabled and HoldMs, logs them
bool enabled();
void set_enabled(bool on, bool save);
int hold_ms();
void set_hold_ms(int ms, bool save);  // clamped to 150..1000

// controls::pad, each poll, before the wrist HUD's Y: up[c] controller c's upper button down (wrist[c]: that press is the
// wrist HUD's, never the menu's); allowed: the menu may open now (no mod menu, no game menu, first person). Fills, per
// controller, taken[c] (that button held back from the game this poll) and tap[c] (that button to be pressed for the game
// this poll: a short press's tap).
void poll(double now_ms, const bool up[2], const bool wrist[2], bool allowed, bool taken[2], bool tap[2]);
void cancel();  // the pad's poll stopped (no controllers): closed, nothing picked

// menu.cpp, at the XR frame end: open now; the panel's quad (LOCAL: its centre, its turn, its size in metres)
bool shown();
bool quad(float pos[3], float orient[4], float size[2]);
// menu.cpp, between ImGui::NewFrame and ImGui::Render: the panel drawn over the whole w x h image
void draw(float w, float h);

void status_text(char* out, size_t len);

}  // namespace rdrvr::slot_menu
