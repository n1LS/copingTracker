/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "chargfx_host.h"
#include "Foundation/Types/FocusHighlightAnimator.h"
#include "Foundation/Types/GraphicTypes.h"
#include "font.generated.h"
#include <algorithm>
#include <chrono>
#include <cstring>

static Color screen_bg_color = BLACK;
static Color screen_fg_color = WHITE;
static int cursor_x = 0;
static int cursor_y = 0;
static Font ui_font = fRegular;

static ScreenCharacter screen[CHARGFX_TEXT_HEIGHT * CHARGFX_TEXT_WIDTH] = {0};
static uint8_t colors[CHARGFX_TEXT_HEIGHT * CHARGFX_TEXT_WIDTH] = {0};
static bool changed[CHARGFX_TEXT_HEIGHT * CHARGFX_TEXT_WIDTH] = {0};
static uint32_t pixel_buffer[CHARGFX_SCREEN_HEIGHT * CHARGFX_SCREEN_WIDTH] = {0};

static uint16_t palette[16];

static uint32_t RGB565toRGB888(uint16_t rgb565) {
  uint8_t r = (rgb565 >> 11) << 3;
  uint8_t g = ((rgb565 >> 5) & 0x3F) << 2;
  uint8_t b = (rgb565 & 0x1F) << 3;
  return (r << 16) | (g << 8) | b;
}

void chargfx_init() {
  chargfx_clear();
}

void chargfx_clear() {
  memset(screen, 0, sizeof(screen));
  memset(colors, 0, sizeof(colors));
  memset(changed, true, sizeof(changed));
  chargfx_set_cursor(0, 0);
}

void chargfx_set_foreground(Color color) {
  screen_fg_color = color;
}

void chargfx_set_background(Color color) {
  screen_bg_color = color;
}

Color chargfx_get_foreground() {
  return screen_fg_color;
}

Color chargfx_get_background() {
  return screen_bg_color;
}

void chargfx_set_cursor(uint8_t x, uint8_t y) {
  cursor_x = std::min((int)x, (int)(CHARGFX_TEXT_WIDTH - 1));
  cursor_y = std::min((int)y, (int)(CHARGFX_TEXT_HEIGHT - 1));
}

uint8_t chargfx_get_cursor_x() {
  return cursor_x;
}

uint8_t chargfx_get_cursor_y() {
  return cursor_y;
}

void chargfx_set_font(Font idx) {
  ui_font = idx;
}

Font chargfx_get_font() {
  return ui_font;
}

void chargfx_putc(char c, bool transparent) {
  int idx = cursor_y * CHARGFX_TEXT_WIDTH + cursor_x;
  uint8_t color;

  if (transparent) {
    color = (screen_fg_color << 4) | (colors[idx] & 0x0f);
  } else {
    color = (screen_fg_color << 4) | screen_bg_color;
  }

  if (screen[idx].character != (uint8_t)c || screen[idx].font != ui_font || colors[idx] != color) {
    screen[idx].character = c;
    screen[idx].font = ui_font;
    colors[idx] = color;
    changed[idx] = true;
  }
}

void chargfx_set_palette_color(int idx, uint16_t rgb565_color) {
  if (idx >= 0 && idx < 16) {
    palette[idx] = rgb565_color;
  }
}

uint16_t *chargfx_get_palette() {
  return palette;
}

uint32_t *chargfx_get_pixel_buffer() {
  return pixel_buffer;
}

void chargfx_get_screen_storage(ScreenCharacter **outScreen, uint8_t **outColors, bool **outChanged) {
  if (outScreen)
    *outScreen = screen;
  if (outColors)
    *outColors = colors;
  if (outChanged)
    *outChanged = changed;
}

static void RasterizeChar(ScreenCharacter ch, uint8_t fg, uint8_t bg, int screen_x, int screen_y) {
  const uint16_t *glyph = font_bitmaps[ch.word];

  uint32_t fg_color = RGB565toRGB888(palette[fg]);
  uint32_t bg_color = RGB565toRGB888(palette[bg]);

  for (int py = 0; py < CHARGFX_CHAR_HEIGHT; ++py) {
    uint16_t row = glyph[py];

    for (int px = 0; px < CHARGFX_CHAR_WIDTH; ++px) {
      int pixel_x = screen_x + px;
      int pixel_y = screen_y + py;

      if (pixel_x >= 0 && pixel_x < CHARGFX_SCREEN_WIDTH && pixel_y >= 0 && pixel_y < CHARGFX_SCREEN_HEIGHT) {
        uint32_t color = (row & (0x200 >> px)) ? fg_color : bg_color;
        pixel_buffer[(screen_y + CHARGFX_CHAR_WIDTH - px - 1) * CHARGFX_SCREEN_WIDTH + screen_x + py] = color;
      }
    }
  }
}

static uint16_t rgb565_brightness(uint16_t color, uint8_t brightness) {
  static const int8_t sine_brightness[32] = {0, 1,  2,  3,  4,  5,  5,  6,  6,  5,  5,  4,  4,  3,  2,  1,
                                             0, -1, -2, -3, -4, -5, -5, -6, -6, -5, -5, -4, -4, -3, -2, -1};

  const int32_t level = sine_brightness[brightness & 0x1f];

  int32_t red = (color >> 11) & 0x1F;
  int32_t green = (color >> 5) & 0x3F;
  int32_t blue = color & 0x1F;

  red += level;
  green += level * 2;
  blue += level;

  if (red < 0)
    red = 0;
  else if (red > 31)
    red = 31;
  if (green < 0)
    green = 0;
  else if (green > 63)
    green = 63;
  if (blue < 0)
    blue = 0;
  else if (blue > 31)
    blue = 31;

  return (uint16_t)((red << 11) | (green << 5) | blue);
}

static void RasterizeCharWithPulse(ScreenCharacter ch, uint8_t fg, uint8_t bg, int screen_x, int screen_y, int pulse) {
  uint16_t fg_normal = palette[fg];
  uint16_t bg_normal = palette[bg];
  uint16_t fg_pulse = rgb565_brightness(fg_normal, pulse);
  uint16_t bg_pulse = rgb565_brightness(bg_normal, pulse);

  uint32_t fg_rgb = RGB565toRGB888(fg_normal);
  uint32_t bg_rgb = RGB565toRGB888(bg_normal);
  uint32_t fg_pulse_rgb = RGB565toRGB888(fg_pulse);
  uint32_t bg_pulse_rgb = RGB565toRGB888(bg_pulse);

  const uint16_t *glyph = font_bitmaps[ch.word];
  const uint16_t empty_mask[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  int8_t mask_index = font_mask_indices[ch.word];
  const uint16_t *mask = (mask_index == -1) ? empty_mask : font_masks_all[mask_index];

  for (int py = 0; py < CHARGFX_CHAR_HEIGHT; ++py) {
    uint16_t pixels = glyph[py];
    uint16_t mask_bits = mask[py];

    for (int px = CHARGFX_CHAR_WIDTH - 1; px >= 0; --px) {
      uint16_t bit_mask = 1u << px;
      int pixel_x = screen_x + (CHARGFX_CHAR_WIDTH - 1 - px);
      int pixel_y = screen_y + py;

      if (pixel_x >= 0 && pixel_x < CHARGFX_SCREEN_WIDTH && pixel_y >= 0 && pixel_y < CHARGFX_SCREEN_HEIGHT) {
        uint32_t color;
        if (mask_bits & bit_mask) {
          color = (pixels & bit_mask) ? fg_rgb : bg_rgb;
        } else {
          color = (pixels & bit_mask) ? fg_pulse_rgb : bg_pulse_rgb;
        }
        pixel_buffer[(screen_y + px) * CHARGFX_SCREEN_WIDTH + screen_x + py] = color;
      }
    }
  }
}

void chargfx_draw_screen() {
  for (int y = 0; y < CHARGFX_TEXT_HEIGHT; ++y) {
    for (int x = 0; x < CHARGFX_TEXT_WIDTH; ++x) {
      int idx = y * CHARGFX_TEXT_WIDTH + x;
      ScreenCharacter ch = screen[idx];
      uint8_t color_byte = colors[idx];
      uint8_t fg = (color_byte >> 4) & 0x0F;
      uint8_t bg = color_byte & 0x0F;
      int pixel_x = x * CHARGFX_CHAR_WIDTH;
      int pixel_y = y * CHARGFX_CHAR_HEIGHT;
      RasterizeChar(ch, fg, bg, pixel_x, pixel_y);
    }
  }
  memset(changed, false, sizeof(changed));
}

static bool cap_suppressed[CHARGFX_TEXT_HEIGHT * CHARGFX_TEXT_WIDTH] = {false};
static FocusHighlightAnimator highlight(CHARGFX_CHAR_WIDTH, CHARGFX_CHAR_HEIGHT, CHARGFX_TEXT_WIDTH,
                                        CHARGFX_TEXT_HEIGHT);

void chargfx_draw_changed() {
  for (int y = 0; y < CHARGFX_TEXT_HEIGHT; ++y) {
    for (int x = 0; x < CHARGFX_TEXT_WIDTH; ++x) {
      int idx = y * CHARGFX_TEXT_WIDTH + x;

      if (!changed[idx])
        continue;

      if (highlight.IsHeld(x, y))
        continue; // the highlight draws these, flag stays for when they're released

      ScreenCharacter ch = screen[idx];
      uint8_t color_byte = colors[idx];
      uint8_t fg = (color_byte >> 4) & 0x0F;
      uint8_t bg = color_byte & 0x0F;
      int pixel_x = x * CHARGFX_CHAR_WIDTH;
      int pixel_y = y * CHARGFX_CHAR_HEIGHT;
      if (highlight.SuppressCap(x, y, ch)) {
        // focus cap before the highlight arrived: plain background, drawn for real once it's there
        cap_suppressed[idx] = true;
        ch.word = ' ';
      }
      RasterizeChar(ch, fg, bg, pixel_x, pixel_y);
      changed[idx] = false;
    }
  }
}

void chargfx_draw_focus_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
  if (x >= CHARGFX_TEXT_WIDTH) {
    return;
  }
  if (y >= CHARGFX_TEXT_HEIGHT) {
    return;
  }
  if (x + width >= CHARGFX_TEXT_WIDTH) {
    width -= x + width - CHARGFX_TEXT_WIDTH;
  }

  // One pulse step per frame, not per row: keeping this inside the dy loop
  // made multi-row focus rects pulse N times faster and shaded each row
  // differently.
  static uint8_t pulse = 0;
  pulse++;

  for (int dy = 0; dy < height; dy++) {
    for (int i = 0; i < width; ++i) {
      int idx = (y + dy) * CHARGFX_TEXT_WIDTH + (x + i);
      changed[idx] = true;
    }

    for (int i = 0; i < width; ++i) {
      int idx = (y + dy) * CHARGFX_TEXT_WIDTH + (x + i);
      ScreenCharacter ch = screen[idx];
      uint8_t color_byte = colors[idx];
      uint8_t fg = (color_byte >> 4) & 0x0F;
      uint8_t bg = color_byte & 0x0F;
      int pixel_x = (x + i) * CHARGFX_CHAR_WIDTH;
      int pixel_y = (y + dy) * CHARGFX_CHAR_HEIGHT;
      RasterizeCharWithPulse(ch, fg, bg, pixel_x, pixel_y, pulse);
    }
  }
}

// ---- animated focus highlight ---------------------------------------------

static uint32_t now_ms() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static bool highlight_drawn = false;
static int drawn_x0, drawn_y0, drawn_x1, drawn_y1;

// Pixels that were under the highlight last frame, saved at the same buffer
// coordinates, so erasing restores exactly what the highlight overdrew (including
// held cells, which the regular pass deliberately doesn't repaint).
static uint32_t highlight_backup[CHARGFX_SCREEN_HEIGHT * CHARGFX_SCREEN_WIDTH];

void chargfx_set_focus_highlight_duration_ms(uint32_t ms) {
  highlight.SetDurationMs(ms);
}

void chargfx_erase_focus_highlight() {
  if (!highlight_drawn) {
    return;
  }
  for (int py = drawn_y0; py < drawn_y1; ++py) {
    memcpy(&pixel_buffer[py * CHARGFX_SCREEN_WIDTH + drawn_x0], &highlight_backup[py * CHARGFX_SCREEN_WIDTH + drawn_x0],
           (drawn_x1 - drawn_x0) * sizeof(uint32_t));
  }
  highlight_drawn = false;
}

// Draws ONLY the pixels inside the highlight rect: glyph pixels in the cell's
// foreground color, the rest in the fill color. Pixels outside the core (the
// half-character extension) are solid fill so they fully overdraw the text beneath.
static void RasterizeCharHighlighted(ScreenCharacter ch, uint8_t fg, int screen_x, int screen_y,
                                     const FocusHighlightAnimator::PixelRect &r) {
  const uint16_t *glyph = font_bitmaps[ch.word];
  const uint32_t fg_color = RGB565toRGB888(palette[fg]);

  for (int py = 0; py < CHARGFX_CHAR_HEIGHT; ++py) {
    const uint16_t row = glyph[py];
    for (int px = 0; px < CHARGFX_CHAR_WIDTH; ++px) {
      const int bx = screen_x + py;
      const int by = screen_y + CHARGFX_CHAR_WIDTH - px - 1;
      if (bx < r.x0 || bx >= r.x1 || by < r.y0 || by >= r.y1) {
        continue;
      }
      // glyphs show in the moving rect's core, and always inside the target focus rect
      const bool in_core = (bx >= r.coreX0 && bx < r.coreX1) ||
                           (bx >= r.targetX0 && bx < r.targetX1 && by >= r.targetY0 && by < r.targetY1);
      pixel_buffer[by * CHARGFX_SCREEN_WIDTH + bx] = (in_core && (row & (0x200 >> px))) ? fg_color : r.fill;
    }
  }
}

// Cancel the animation, the next begin places the highlight on its target at once.
void chargfx_snap_focus_highlight() {
  highlight.Snap();
}

void chargfx_begin_focus_highlight(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
  // fill color: background color of the first character cell in the focus rect
  const int fx = std::min((int)x, CHARGFX_TEXT_WIDTH - 1);
  const int fy = std::min((int)y, CHARGFX_TEXT_HEIGHT - 1);
  const uint32_t fill = RGB565toRGB888(palette[colors[fy * CHARGFX_TEXT_WIDTH + fx] & 0x0F]);

  highlight.Update(x, y, width, height, fill, now_ms());

  if (!highlight.Running()) {
    // the highlight has arrived: draw the caps that were held back
    for (int i = 0; i < CHARGFX_TEXT_HEIGHT * CHARGFX_TEXT_WIDTH; ++i) {
      if (cap_suppressed[i]) {
        cap_suppressed[i] = false;
        changed[i] = true;
      }
    }
  }
}

void chargfx_draw_focus_highlight() {
  FocusHighlightAnimator::PixelRect r;
  if (!highlight.GetPixelRect(r)) {
    return;
  }

  // save what is underneath so the next frame can restore it exactly
  for (int py = r.y0; py < r.y1; ++py) {
    memcpy(&highlight_backup[py * CHARGFX_SCREEN_WIDTH + r.x0], &pixel_buffer[py * CHARGFX_SCREEN_WIDTH + r.x0],
           (r.x1 - r.x0) * sizeof(uint32_t));
  }

  // render every character cell intersecting the animated rect (clipped to it)
  const auto cells = highlight.CellsOf(r);
  for (int cy = cells.y0; cy <= cells.y1; ++cy) {
    for (int cx = cells.x0; cx <= cells.x1; ++cx) {
      const int idx = cy * CHARGFX_TEXT_WIDTH + cx;
      ScreenCharacter ch = screen[idx];
      if (highlight.IsTargetCap(cx, cy, ch)) {
        ch.word = ' '; // fill, not the cap glyph
      }
      RasterizeCharHighlighted(ch, (colors[idx] >> 4) & 0x0F, cx * CHARGFX_CHAR_WIDTH,
                               cy * CHARGFX_CHAR_HEIGHT, r);
    }
  }

  drawn_x0 = r.x0;
  drawn_y0 = r.y0;
  drawn_x1 = r.x1;
  drawn_y1 = r.y1;
  highlight_drawn = true;
}

void chargfx_draw_region(uint8_t x, uint8_t y, uint8_t width) {
  for (int cx = 0; cx < width; ++cx) {
    int idx = y * CHARGFX_TEXT_WIDTH + (x + cx);
    changed[idx] = true;
  }
  chargfx_draw_changed();
}

void chargfx_draw_highlight_region(uint8_t x, uint8_t y, uint8_t width) {
  chargfx_draw_region(x, y, width);
}

void chargfx_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
  uint32_t color = RGB565toRGB888(palette[screen_fg_color]);
  uint16_t x_end = std::min((uint16_t)(x + width), (uint16_t)CHARGFX_SCREEN_WIDTH);
  uint16_t y_end = std::min((uint16_t)(y + height), (uint16_t)CHARGFX_SCREEN_HEIGHT);

  for (uint16_t py = y; py < y_end; ++py) {
    for (uint16_t px = x; px < x_end; ++px) {
      pixel_buffer[py * CHARGFX_SCREEN_WIDTH + px] = color;
    }
  }
}
