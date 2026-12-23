/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _FOCUS_HIGHLIGHT_ANIMATOR_H
#define _FOCUS_HIGHLIGHT_ANIMATOR_H

#include <algorithm>
#include <cmath>
#include <stdint.h>

#include "Foundation/Constants/SpecialCharacters.h"
#include "Foundation/Types/GraphicTypes.h"

// Platform independent state of the animated focus highlight: a filled rectangle
// behind the text that is half a character wider than the focus rect on each
// side and animates position, size and fill color whenever the focus rect (or
// the fill color) changes. The display adapters own the drawing, this class owns
// the animation and which character cells the regular draw pass has to leave
// alone.
//
// Held cells: the focus rect cells are never drawn by the regular pass, only the
// highlight pass draws them. Neighbouring cells are drawn normally; the highlight
// overdraws the part of them its half character extension covers.
//
// Caps: focused fields draw half block caps (char_block_left_s/right_s) in the
// cells next to the focus rect, the static version of the highlight's extension.
// While the highlight is still on its way they must not show yet, so the regular
// pass draws them as plain background (see SuppressCap). The highlight itself never
// draws them as glyphs, its fill takes their place (see IsTargetCap).
class FocusHighlightAnimator {
public:
  struct CellRect {
    int x0, y0, x1, y1; // inclusive cell bounds
  };

  struct PixelRect {
    int x0, y0, x1, y1; // [x0,x1) x [y0,y1), clamped to the screen
    uint32_t fill;      // 0xRRGGBB
    bool operator==(const PixelRect &o) const {
      return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1 && fill == o.fill;
    }
  };

  FocusHighlightAnimator(int charW, int charH, int textW, int textH)
      : charW_(charW), charH_(charH), textW_(textW), textH_(textH), screenW_(charW * textW), screenH_(charH * textH) {
  }

  void SetDurationMs(uint32_t ms) {
    durationMs_ = ms;
  }

  // Advance the animation towards the given focus rect (in cells). `fillRgb` is
  // the color the highlight should end up with. Call once per frame.
  void Update(int x, int y, int width, int height, uint32_t fillRgb, uint32_t nowMs) {
    holdActive_ = false;
    valid_ = false;
    if (width <= 0 || height <= 0) {
      return;
    }

    // half a character wider than the focus rect on each side, same height
    const float half = charW_ / 2.0f;
    const Geom target = {x * charW_ - half,
                         (float)(y * charH_),
                         (x + width) * charW_ + half,
                         (float)((y + height) * charH_),
                         (float)((fillRgb >> 16) & 0xFF),
                         (float)((fillRgb >> 8) & 0xFF),
                         (float)(fillRgb & 0xFF)};

    Geom cur = target;
    if (active_) {
      float t = 1.0f;
      if (durationMs_ > 0) {
        t = std::min((float)(uint32_t)(nowMs - startMs_) / (float)durationMs_, 1.0f);
      }
      running_ = t < 1.0f;
      const float e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); // ease-out cubic
      cur = Lerp(from_, to_, e);

      if (!Same(target, to_)) {
        // retarget from wherever we are right now
        from_ = cur;
        to_ = target;
        startMs_ = nowMs;
        running_ = true;
      }
    } else {
      from_ = to_ = target; // first appearance snaps
      startMs_ = nowMs;
      active_ = true;
      running_ = false;
    }
    cur_ = cur;
    valid_ = true;

    focus_ = {std::min(x, textW_ - 1), std::min(y, textH_ - 1), std::min(x + width - 1, textW_ - 1),
              std::min(y + height - 1, textH_ - 1)};
    holdActive_ = true;
  }

  // Cancel any running animation: the next Update() places the highlight on its
  // target instantly.
  void Snap() {
    active_ = false;
  }

  bool Valid() const {
    return valid_;
  }
  bool Running() const {
    return running_;
  }
  const CellRect &FocusCells() const {
    return focus_;
  }
  // True if the regular pass should draw this cell as plain background: it holds
  // the target's focus cap and the highlight hasn't arrived yet.
  bool SuppressCap(int cx, int cy, ScreenCharacter ch) const {
    return running_ && IsTargetCap(cx, cy, ch);
  }

  // True for the block characters (0xDB-0xDF). The highlight draws fill over all of
  // their pixels instead of keeping their foreground, so it covers them completely.
  // Yes, this hardcodes CP437 mapping in here, but who's ever gonna change that, right? :-)
  static bool IsBlockChar(ScreenCharacter ch) {
    return ch.font != fGraphic && ch.character >= 0xDB && ch.character <= 0xDF;
  }

  // True if the highlight pass should draw this cell as plain background: a block
  // character, or one of the target focus rect's caps.
  bool CoveredByHighlight(int cx, int cy, ScreenCharacter ch) const {
    return IsBlockChar(ch) || IsTargetCap(cx, cy, ch);
  }

  // True if this cell holds one of the target focus rect's caps. The highlight
  // pass draws fill instead of its glyph: the cap's filled half counts as
  // foreground, so it would otherwise stay in the field color on top of the highlight.
  bool IsTargetCap(int cx, int cy, ScreenCharacter ch) const {
    if (!holdActive_ || cy < focus_.y0 || cy > focus_.y1 || ch.font == fGraphic) {
      return false;
    }
    return (cx == focus_.x0 - 1 && ch.character == (uint8_t)CHAR(char_block_left_s)) ||
           (cx == focus_.x1 + 1 && ch.character == (uint8_t)CHAR(char_block_right_s));
  }

  bool IsHeld(int cx, int cy) const {
    return holdActive_ && In(focus_, cx, cy);
  }

  // The current animated rectangle in pixels. False if there's nothing to draw.
  bool GetPixelRect(PixelRect &out) const {
    if (!valid_) {
      return false;
    }
    out.x0 = std::max((int)std::lround(cur_.x0), 0);
    out.y0 = std::max((int)std::lround(cur_.y0), 0);
    out.x1 = std::min((int)std::lround(cur_.x1), screenW_);
    out.y1 = std::min((int)std::lround(cur_.y1), screenH_);
    if (out.x1 <= out.x0 || out.y1 <= out.y0) {
      return false;
    }
    out.fill =
        ((uint32_t)std::lround(cur_.r) << 16) | ((uint32_t)std::lround(cur_.g) << 8) | (uint32_t)std::lround(cur_.b);
    return true;
  }

  // Character cells intersecting a pixel rect.
  CellRect CellsOf(const PixelRect &r) const {
    return {r.x0 / charW_, r.y0 / charH_, std::min((r.x1 - 1) / charW_, textW_ - 1),
            std::min((r.y1 - 1) / charH_, textH_ - 1)};
  }

private:
  struct Geom {
    float x0, y0, x1, y1; // pixel coords
    float r, g, b;        // fill color, 0..255
  };

  static bool In(const CellRect &r, int cx, int cy) {
    return cx >= r.x0 && cx <= r.x1 && cy >= r.y0 && cy <= r.y1;
  }

  static float Lerpf(float a, float b, float t) {
    return a + (b - a) * t;
  }
  static Geom Lerp(const Geom &a, const Geom &b, float t) {
    return {Lerpf(a.x0, b.x0, t), Lerpf(a.y0, b.y0, t), Lerpf(a.x1, b.x1, t), Lerpf(a.y1, b.y1, t),
            Lerpf(a.r, b.r, t),   Lerpf(a.g, b.g, t),   Lerpf(a.b, b.b, t)};
  }
  static bool Same(const Geom &a, const Geom &b) {
    return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1 && a.r == b.r && a.g == b.g && a.b == b.b;
  }

  const int charW_, charH_, textW_, textH_, screenW_, screenH_;
  uint32_t durationMs_ = 150;

  bool active_ = false;
  bool running_ = false;
  bool valid_ = false;
  bool holdActive_ = false;
  Geom from_{}, to_{}, cur_{};
  uint32_t startMs_ = 0;
  CellRect focus_{};
};

#endif
