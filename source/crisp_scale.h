// SPDX-License-Identifier: MIT - AI1 Emu contributors, 2026.
#pragma once
// The "Crisp" look: the game picture is first enlarged with hard edges to the smallest whole
// multiple that covers the screen area, then smoothed down to it, so pixels stay sharp and all
// the same size at any screen size. Costs one extra full-screen pass per frame (noticeable on
// Switch, which is why its menu warns about speed). Returns false when the renderer cannot
// draw to a texture; the caller then draws the picture normally.
#include <SDL.h>
#include <algorithm>
#include <cmath>

struct CrispScaler {
 SDL_Texture* target = nullptr;
 int w = 0, h = 0;
 // No destructor: the scaler lives as long as the renderer, which frees its textures itself.
 bool draw(SDL_Renderer* renderer, SDL_Texture* picture, int pictureW, int pictureH, const SDL_Rect& dst) {
  if (!picture || pictureW <= 0 || pictureH <= 0) return false;
  float sx = 1, sy = 1;
  SDL_RenderGetScale(renderer, &sx, &sy);
  int k = std::clamp(int(std::ceil(dst.h * sy / pictureH)), 1, 8);
  int cw = pictureW * k, ch = pictureH * k;
  if (!target || cw != w || ch != h) {
   if (target) SDL_DestroyTexture(target);
   target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, cw, ch);
   w = cw; h = ch;
   if (target) SDL_SetTextureScaleMode(target, SDL_ScaleModeLinear);
  }
  if (!target || SDL_SetRenderTarget(renderer, target) != 0) return false;
  SDL_SetTextureScaleMode(picture, SDL_ScaleModeNearest);
  SDL_RenderCopy(renderer, picture, nullptr, nullptr);
  SDL_SetRenderTarget(renderer, nullptr);
  SDL_RenderCopy(renderer, target, nullptr, &dst);
  return true;
 }
};
