// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Android: on-screen controls drawn over the game for phones without a controller. Every
// finger is tracked, so a direction and a button can be held together and a thumb can slide
// from one button to the next. The controls hide while a controller is connected and come
// back on the next touch. The phone's Back button opens the in-game menu (as + and - do).
// Layouts: Classic (D-pad, A B X Y, L R, Select and Start), N64 (analog stick, A B, the four
// C buttons, L Z R and Start) and PSP (D-pad and analog stick). A row of shortcut buttons at
// the top does what the stick clicks and ZL / ZR do on a controller: rewind, fast forward,
// quick save and quick load.
#pragma once
#if defined(__ANDROID__)
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <map>
#include "ui_kit.h"

namespace touchpad {
enum Layout { Classic, N64, PSP };
// Bits above the controller's (ui_kit.h pad::): N64 C buttons and the shortcut row.
enum : uint32_t {
 CUp = 1u << 20, CDown = 1u << 21, CLeft = 1u << 22, CRight = 1u << 23,
 Rewind = 1u << 24, FastForward = 1u << 25, QuickSave = 1u << 26, QuickLoad = 1u << 27
};
const uint32_t cBits = CUp | CDown | CLeft | CRight;
const uint32_t shortcutBits = Rewind | FastForward | QuickSave | QuickLoad;

struct Key { int x, y, w, h; uint32_t bit; const char* label; ui::Icon icon; };
const ui::Icon noIcon = ui::Icon::Play; // keys with a label use it; icon only when label is null
// Positions in the game's 1280x720 picture.
inline const Key* keys(Layout layout, int& count) {
 static const Key classic[] = {
  {1185, 480, 92, 92, pad::A, "A", noIcon}, {1105, 560, 92, 92, pad::B, "B", noIcon}, {1105, 400, 92, 92, pad::X, "X", noIcon}, {1025, 480, 92, 92, pad::Y, "Y", noIcon},
  {110, 250, 150, 60, pad::L, "L", noIcon}, {1170, 250, 150, 60, pad::R, "R", noIcon},
  {560, 686, 120, 44, pad::Minus, "SELECT", noIcon}, {720, 686, 120, 44, pad::Plus, "START", noIcon}};
 // N64: ZL is the Z trigger and the right stick the C buttons (as on a Switch controller).
 static const Key n64[] = {
  {1190, 520, 100, 100, pad::A, "A", noIcon}, {1075, 600, 92, 92, pad::B, "B", noIcon},
  {1090, 300, 64, 64, CUp, nullptr, ui::Icon::Up}, {1090, 420, 64, 64, CDown, nullptr, ui::Icon::Down},
  {1030, 360, 64, 64, CLeft, nullptr, ui::Icon::Left}, {1150, 360, 64, 64, CRight, nullptr, ui::Icon::Right},
  {90, 190, 150, 60, pad::L, "L", noIcon}, {250, 190, 130, 60, pad::ZL, "Z", noIcon}, {1190, 190, 150, 60, pad::R, "R", noIcon},
  {640, 686, 120, 44, pad::Plus, "START", noIcon}};
 static const Key psp[] = {
  {1185, 480, 92, 92, pad::A, "A", noIcon}, {1105, 560, 92, 92, pad::B, "B", noIcon}, {1105, 400, 92, 92, pad::X, "X", noIcon}, {1025, 480, 92, 92, pad::Y, "Y", noIcon},
  {110, 250, 150, 60, pad::L, "L", noIcon}, {1170, 250, 150, 60, pad::R, "R", noIcon},
  {600, 686, 120, 44, pad::Minus, "SELECT", noIcon}, {760, 686, 120, 44, pad::Plus, "START", noIcon}};
 if (layout == N64) { count = int(sizeof n64 / sizeof n64[0]); return n64; }
 if (layout == PSP) { count = int(sizeof psp / sizeof psp[0]); return psp; }
 count = int(sizeof classic / sizeof classic[0]);
 return classic;
}
// The shortcut row, top centre (the menu button is in the top-right corner).
inline const Key* shortcuts(int& count) {
 static const Key k[] = {
  {470, 54, 64, 64, Rewind, nullptr, ui::Icon::Rewind}, {566, 54, 64, 64, FastForward, nullptr, ui::Icon::FastForward},
  {714, 54, 64, 64, QuickSave, nullptr, ui::Icon::Save}, {810, 54, 64, 64, QuickLoad, nullptr, ui::Icon::Load}};
 count = int(sizeof k / sizeof k[0]);
 return k;
}

struct Finger { uint32_t bits = 0; bool stick = false; float x = 0, y = 0; };
struct State {
 SDL_Renderer* renderer = nullptr;
 Layout layout = Classic;
 bool rewind = true; // the game can rewind (else the rewind shortcut is hidden)
 std::map<SDL_FingerID, Finger> fingers;
 bool back = false;
 Uint64 lastTouch = 0;
};
inline State& state() { static State s; return s; }

// D-pad (Classic and PSP) and analog stick (N64 and PSP) positions.
inline bool hasDpad() { return state().layout != N64; }
inline bool hasStick() { return state().layout != Classic; }
const int padX = 175, padY = 480, padReach = 150;
inline int stickX() { return state().layout == N64 ? 175 : 400; }
inline int stickY() { return state().layout == N64 ? 480 : 600; }
inline int stickReach() { return state().layout == N64 ? 120 : 90; }

// What one finger at (x, y) in game coordinates presses (not the stick).
inline uint32_t hit(float x, float y) {
 if (hasDpad()) {
  float dx = x - padX, dy = y - padY;
  if (dx * dx + dy * dy < float(padReach * padReach)) {
   if (dx * dx + dy * dy < 22 * 22) return 0; // dead centre
   static const uint32_t dirs[8] = {pad::Right, pad::Right | pad::Down, pad::Down, pad::Down | pad::Left, pad::Left, pad::Left | pad::Up, pad::Up, pad::Up | pad::Right};
   int sector = int(std::lround(std::atan2(dy, dx) / (3.14159265f / 4))) & 7;
   return dirs[sector];
  }
 }
 int count = 0;
 const Key* k = keys(state().layout, count);
 for (int i = 0; i < count; ++i)
  if (std::fabs(x - k[i].x) < k[i].w * .68f && std::fabs(y - k[i].y) < k[i].h * .68f) return k[i].bit;
 k = shortcuts(count);
 for (int i = 0; i < count; ++i) {
  if (k[i].bit == Rewind && !state().rewind) continue;
  if (std::fabs(x - k[i].x) < k[i].w * .6f && std::fabs(y - k[i].y) < k[i].h * .6f) return k[i].bit;
 }
 return 0;
}

inline int watch(void*, SDL_Event* e) {
 auto& s = state();
 if (e->type == SDL_KEYDOWN && e->key.keysym.scancode == SDL_SCANCODE_AC_BACK) s.back = true;
 if (e->type == SDL_KEYUP && e->key.keysym.scancode == SDL_SCANCODE_AC_BACK) s.back = false;
 if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERMOTION && e->type != SDL_FINGERUP) return 1;
 if (e->type == SDL_FINGERUP) { s.fingers.erase(e->tfinger.fingerId); return 1; }
 s.lastTouch = SDL_GetTicks64();
 // SDL reports fingers as 0..1 of the screen; the game picture is 1280x720 on it.
 float x = e->tfinger.x * 1280.f, y = e->tfinger.y * 720.f;
 Finger& f = s.fingers[e->tfinger.fingerId];
 if (e->type == SDL_FINGERDOWN && hasStick()) {
  float dx = x - stickX(), dy = y - stickY(), reach = stickReach() * 1.15f;
  f.stick = dx * dx + dy * dy < reach * reach; // a thumb that starts on the stick keeps it
 }
 f.x = x; f.y = y;
 f.bits = f.stick ? 0 : hit(x, y);
 return 1;
}

inline void start(SDL_Renderer* r, Layout layout = Classic, bool canRewind = true) {
 auto& s = state();
 s.layout = layout;
 s.rewind = canRewind;
 if (s.renderer) return;
 s.renderer = r;
 s.lastTouch = SDL_GetTicks64();
 SDL_AddEventWatch(watch, nullptr);
}

inline uint32_t allBits() {
 auto& s = state();
 uint32_t b = 0;
 for (auto& f : s.fingers) b |= f.second.bits;
 return b;
}
// Controller buttons held on screen (and Back as + and -).
inline uint32_t bits() { return (allBits() & 0xFFFFu) | (state().back ? (pad::Plus | pad::Minus) : 0u); }
// Shortcut row buttons held (Rewind, FastForward, QuickSave, QuickLoad).
inline uint32_t shortcutsHeld() { return allBits() & shortcutBits; }

// Analog stick from the on-screen stick: false when no thumb is on it. y is up-positive.
inline bool stick(int& x, int& y) {
 for (auto& entry : state().fingers) {
  const Finger& f = entry.second;
  if (!f.stick) continue;
  float dx = (f.x - stickX()) / stickReach(), dy = (f.y - stickY()) / stickReach();
  float length = std::sqrt(dx * dx + dy * dy);
  if (length > 1) { dx /= length; dy /= length; }
  x = int(dx * 32767); y = int(-dy * 32767);
  return true;
 }
 return false;
}
// N64 C buttons as the right stick, pushed fully.
inline bool cStick(int& x, int& y) {
 uint32_t c = allBits() & cBits;
 if (!c) return false;
 x = ((c & CRight) ? 32767 : 0) - ((c & CLeft) ? 32767 : 0);
 y = ((c & CUp) ? 32767 : 0) - ((c & CDown) ? 32767 : 0);
 return true;
}

// Shown unless a controller is in use (and nobody has touched the screen since).
inline bool visible() {
 auto& s = state();
 // Only a real controller hides the buttons (not the phone's motion sensor).
 for (int i = 0; i < SDL_NumJoysticks(); ++i)
  if (SDL_IsGameController(i)) return SDL_GetTicks64() - s.lastTouch < 15000;
 return true;
}

// A number that changes whenever the drawing would (for runners that redraw only on change).
inline uint64_t look() {
 uint64_t v = visible() ? 1 : 0;
 v = v * 31 + allBits() + (state().back ? 7 : 0);
 int x = 0, y = 0;
 if (stick(x, y)) v = v * 131 + uint64_t((x / 2048 + 32) * 64 + (y / 2048 + 32));
 return v;
}

inline void drawKey(ui::Painter& p, const Key& k, bool held, SDL_Color face, SDL_Color down, SDL_Color ink) {
 SDL_Color fill = held ? down : face;
 bool round = k.w == k.h;
 if (round) p.circle(k.x, k.y, k.w / 2, fill);
 else p.round(k.x - k.w / 2, k.y - k.h / 2, k.w, k.h, k.h / 2, fill);
 if (!k.label) { p.icon(k.icon, k.x, k.y, k.w * 7 / 16, ink); return; }
 int size = round ? (k.w > 80 ? 30 : 22) : (k.label[1] ? 15 : 24);
 p.text(k.label, k.x - k.w / 2, k.y - size * 6 / 10, size, ink, ui::Heavy, k.w, ui::AlignCenter);
}

inline void draw(ui::Painter& p) {
 if (!visible()) return;
 auto& s = state();
 SDL_SetRenderDrawBlendMode(p.r, SDL_BLENDMODE_BLEND);
 uint32_t held = allBits();
 const SDL_Color face{255, 255, 255, 60}, down{255, 255, 255, 140}, ink{255, 255, 255, 190};
 if (hasDpad()) { // a ring with four arrows
  p.circle(padX, padY, 118, {0, 0, 0, 70});
  p.circle(padX, padY, 112, face);
  const struct { int dx, dy; uint32_t bit; ui::Icon icon; } arms[4] = {{0, -64, pad::Up, ui::Icon::Up}, {0, 64, pad::Down, ui::Icon::Down}, {-64, 0, pad::Left, ui::Icon::Left}, {64, 0, pad::Right, ui::Icon::Right}};
  for (auto& a : arms) {
   if (held & a.bit) p.circle(padX + a.dx, padY + a.dy, 36, down);
   p.icon(a.icon, padX + a.dx, padY + a.dy, 34, ink);
  }
 }
 if (hasStick()) { // a base and a knob that follows the thumb
  int cx = stickX(), cy = stickY(), reach = stickReach(), x = 0, y = 0;
  bool on = stick(x, y);
  p.circle(cx, cy, reach + 6, {0, 0, 0, 70});
  p.circle(cx, cy, reach, face);
  int kx = cx + (on ? x * reach / 32767 : 0), ky = cy - (on ? y * reach / 32767 : 0);
  p.circle(kx, ky, reach * 45 / 100, on ? down : SDL_Color{255, 255, 255, 110});
 }
 int count = 0;
 const Key* k = keys(s.layout, count);
 for (int i = 0; i < count; ++i) {
  SDL_Color f = face;
  if (k[i].bit & cBits) f = {255, 214, 60, 80}; // N64 C buttons are yellow
  drawKey(p, k[i], (held & k[i].bit) != 0, f, down, ink);
 }
 k = shortcuts(count);
 for (int i = 0; i < count; ++i) if (k[i].bit != Rewind || s.rewind) drawKey(p, k[i], (held & k[i].bit) != 0, {255, 255, 255, 45}, down, ink);
 // Menu: a tap on the top-right corner opens the in-game menu.
 p.circle(1226, 54, 30, face);
 for (int i = -1; i <= 1; ++i) p.round(1212, 54 + i * 9 - 2, 28, 4, 2, ink);
}
} // namespace touchpad
#endif
