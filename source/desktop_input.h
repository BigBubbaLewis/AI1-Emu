// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
// Desktop (Windows/Linux) keyboard and game-controller input as pad:: bits, shared
// by the desktop library and the desktop emulator runners so both use one mapping.
// Keys: arrows, A/B/X/Y (Enter = A, Esc = B), Q/E = L/R, 1/2 = ZL/ZR,
// = and - = Plus/Minus, 3/4 = stick clicks. In a game, Esc (or Tab) and a controller's Home
// button open the game menu without pressing any game button; in the menu Esc is Back.
// Controllers use SDL's standard layout, mapped by button label.
// Using the keyboard switches on-screen hints to key names; using a controller
// switches them back to button names (ui::keyboardHints).
#pragma once
#include <SDL.h>
#include "ui_kit.h"
#include <utility>
#include <vector>

namespace desktop {

inline std::vector<SDL_GameController*>& controllers() { static std::vector<SDL_GameController*> list; return list; }

// Call after SDL_Init and whenever a controller is added or removed.
inline void openControllers() {
 auto& list = controllers();
 for (auto* c : list) SDL_GameControllerClose(c);
 list.clear();
 if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER) && SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return;
 for (int i = 0; i < SDL_NumJoysticks(); ++i)
  if (SDL_IsGameController(i))
   if (auto* c = SDL_GameControllerOpen(i)) list.push_back(c);
 ui::controllerConnected = !list.empty();
 if (list.empty()) ui::keyboardHints = true; // no controller: key names only
}
inline void closeControllers() {
 for (auto* c : controllers()) SDL_GameControllerClose(c);
 controllers().clear();
 ui::controllerConnected = false;
}

inline uint32_t keyboardBits(bool inGame = false) {
 const Uint8* k = SDL_GetKeyboardState(nullptr);
 uint32_t bits = 0;
 static const std::pair<SDL_Scancode, uint32_t> keys[] = {
  {SDL_SCANCODE_A, pad::A}, {SDL_SCANCODE_RETURN, pad::A}, {SDL_SCANCODE_B, pad::B}, {SDL_SCANCODE_X, pad::X}, {SDL_SCANCODE_Y, pad::Y},
  {SDL_SCANCODE_Q, pad::L}, {SDL_SCANCODE_E, pad::R}, {SDL_SCANCODE_1, pad::ZL}, {SDL_SCANCODE_2, pad::ZR}, {SDL_SCANCODE_EQUALS, pad::Plus}, {SDL_SCANCODE_MINUS, pad::Minus},
  {SDL_SCANCODE_UP, pad::Up}, {SDL_SCANCODE_DOWN, pad::Down}, {SDL_SCANCODE_LEFT, pad::Left}, {SDL_SCANCODE_RIGHT, pad::Right}, {SDL_SCANCODE_3, pad::LStick}, {SDL_SCANCODE_4, pad::RStick}};
 for (auto& key : keys) if (k[key.first]) bits |= key.second;
 if (!inGame) { if (k[SDL_SCANCODE_ESCAPE]) bits |= pad::B; }
 else {
  // Decided when the key goes down and kept until it is let go, so the press that opens
  // the menu doesn't also count as Back once the menu is open.
  static uint32_t escBit = 0;
  if (!k[SDL_SCANCODE_ESCAPE]) escBit = 0;
  else { if (!escBit) escBit = ui::gameMenuOpen ? uint32_t(pad::B) : uint32_t(pad::Menu); bits |= escBit; }
  if (k[SDL_SCANCODE_TAB]) bits |= pad::Menu;
 }
 if (bits) ui::keyboardHints = true;
 return bits;
}

constexpr int stickDeadzone = 16000;
// The left stick also works as the D-pad, except where a game reads the stick itself (N64).
inline bool& stickAsDpad() { static bool on = true; return on; }

inline uint32_t controllerBits() {
 uint32_t bits = 0;
 static const std::pair<SDL_GameControllerButton, uint32_t> buttons[] = {
  {SDL_CONTROLLER_BUTTON_A, pad::A}, {SDL_CONTROLLER_BUTTON_B, pad::B}, {SDL_CONTROLLER_BUTTON_X, pad::X}, {SDL_CONTROLLER_BUTTON_Y, pad::Y},
  {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, pad::L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, pad::R}, {SDL_CONTROLLER_BUTTON_START, pad::Plus}, {SDL_CONTROLLER_BUTTON_BACK, pad::Minus},
  {SDL_CONTROLLER_BUTTON_DPAD_UP, pad::Up}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, pad::Down}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, pad::Left}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, pad::Right},
  {SDL_CONTROLLER_BUTTON_LEFTSTICK, pad::LStick}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, pad::RStick},
  {SDL_CONTROLLER_BUTTON_GUIDE, pad::Menu}};
 for (auto* c : controllers()) {
  for (auto& b : buttons) if (SDL_GameControllerGetButton(c, b.first)) bits |= b.second;
  if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > stickDeadzone) bits |= pad::ZL;
  if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > stickDeadzone) bits |= pad::ZR;
  int x = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
  if (!stickAsDpad()) continue;
  if (x < -stickDeadzone) bits |= pad::Left;
  if (x > stickDeadzone) bits |= pad::Right;
  if (y < -stickDeadzone) bits |= pad::Up;
  if (y > stickDeadzone) bits |= pad::Down;
 }
 if (bits) ui::keyboardHints = false;
 return bits;
}

// Stick position of the first controller, -32768..32767, y up positive (as on Switch).
inline void stick(int index, int& x, int& y) {
 x = y = 0;
 if (controllers().empty()) return;
 auto* c = controllers().front();
 x = SDL_GameControllerGetAxis(c, index ? SDL_CONTROLLER_AXIS_RIGHTX : SDL_CONTROLLER_AXIS_LEFTX);
 y = -SDL_GameControllerGetAxis(c, index ? SDL_CONTROLLER_AXIS_RIGHTY : SDL_CONTROLLER_AXIS_LEFTY);
}

} // namespace desktop
