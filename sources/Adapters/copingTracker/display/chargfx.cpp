/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "chargfx.h"
#include "Foundation/Types/FocusHighlightAnimator.h"
#include "font.generated.h"
#include "gpio.h"
#include "hardware/dma.h"
#include "hardware/spi.h"
#include "ili9341.h"
#include "pico/time.h"
#include <stdio.h>
#include <string.h>

#include "System/Profiler/Profiler.h"

/* Character graphics mode */

#define SWAP_BYTES(color) ((uint16_t)(color >> 8) | (uint16_t)(color << 8))

static Color screen_bg_color = BLACK;
static Color screen_fg_color = WHITE;

static int cursor_x = 0;
static int cursor_y = 0;

static ScreenCharacter screen[TEXT_HEIGHT * TEXT_WIDTH] = {0};
static uint8_t colors[TEXT_HEIGHT * TEXT_WIDTH] = {0};
static uint16_t buffer1[CHAR_HEIGHT * CHAR_WIDTH * BUFFER_CHARS] = {0};
static uint16_t buffer2[CHAR_HEIGHT * CHAR_WIDTH * BUFFER_CHARS] = {0};

uint16_t *buffer = buffer1;
uint16_t *buffer_dma = buffer2;

static Font ui_font = fRegular;

// Using a bit array in order to save memory, there is a slight performance
// hit in doing so vs a bool array
static bool changed[TEXT_HEIGHT * TEXT_WIDTH] = {0};

// What the regular draw pass last put on the LCD for each cell. The focus
// highlight overlays the *current* text, but everything outside of it (and
// everything it leaves behind) shows this, since held cells are not redrawn by
// the regular pass while the highlight is on them.
static ScreenCharacter shown_screen[TEXT_HEIGHT * TEXT_WIDTH] = {0};
static uint8_t shown_colors[TEXT_HEIGHT * TEXT_WIDTH] = {0};

static FocusHighlightAnimator highlight(CHAR_WIDTH, CHAR_HEIGHT, TEXT_WIDTH, TEXT_HEIGHT);
static bool cap_suppressed[TEXT_HEIGHT * TEXT_WIDTH] = {false};
// set when the regular pass drew over cells the highlight is on
static bool highlight_overdrawn = false;
static FocusHighlightAnimator::CellRect highlight_cells = {0, 0, -1, -1};

// this is the ready to use rgb565 palette with swapped bytes
static uint16_t palette[16];

uint16_t *chargfx_get_palette() {
  return palette;
}

void chargfx_clear() {
  int size = TEXT_WIDTH * TEXT_HEIGHT;
  memset(screen, 0, size);
  memset(colors, screen_bg_color, size);
  chargfx_set_cursor(0, 0);
  chargfx_draw_screen();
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
  cursor_x = x;
  cursor_y = y;
}

void chargfx_set_font(Font idx) {
  ui_font = idx;
}

Font chargfx_get_font() {
  return ui_font;
}

uint8_t chargfx_get_cursor_x() {
  return cursor_x;
}

uint8_t chargfx_get_cursor_y() {
  return cursor_y;
}

void chargfx_putc(char c, bool transparent) {
  int idx = cursor_y * TEXT_WIDTH + cursor_x;
  // todo: use a color_t
  uint8_t color;

  if (transparent) {
    // use already printed bg color instead of the currently set color
    color = (screen_fg_color << 4) | (colors[idx] & 0x0f);
  } else {
    color = (screen_fg_color << 4) | screen_bg_color;
  }

  if (screen[idx].character != c || screen[idx].font != ui_font || colors[idx] != color) {
    screen[idx].font = ui_font;
    screen[idx].character = c;
    colors[idx] = color;
    changed[idx] = true;
  }
}

// NOTE: we make life easier for ourselves by using the LCD controllers
// orientation command to let us treat the x,y coords passed into this function
// as the visual x & y instead of trying to transform them to the LCDs physical
// x,y coords to compensate for the fact that on the picoTracker the screen is
// mounted rotated 90deg clockwise, ie. the "bottom" of the LCD with the flex
// pcb connector is actually on the left instead of its normal orientation of
// being mounted on the bottom of the LCD
void chargfx_fill_rect(uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
  // Get the RGB565 color from the current foreground palette index
  uint16_t color = palette[screen_fg_color];

  // Clip the rectangle to the screen dimensions
  if (x >= ILI9341_TFTHEIGHT || y >= ILI9341_TFTWIDTH) {
    return;
  }
  if (x + width > ILI9341_TFTHEIGHT) {
    width = ILI9341_TFTHEIGHT - x;
  }
  if (y + height > ILI9341_TFTWIDTH) {
    height = ILI9341_TFTWIDTH - y;
  }

  // display_x is from right hand edge and since the picoTracker LCD is mounted
  // rotated 90deg clockwise, the LCDs "physical height" is actually visually
  // speaking the width
  uint16_t display_x = ILI9341_TFTHEIGHT - x - width;
#ifdef LCD_ST7789
  uint16_t display_y = y;
#else
  uint16_t display_y = ILI9341_TFTWIDTH - y - height;
#endif
  uint16_t display_w = width;
  uint16_t display_h = height;

  // Set rotation for rectangle drawing
  ili9341_set_command(ILI9341_MADCTL);
  ili9341_command_param(0x28); // 90-degree clockwise rotation

  // Set display window
  ili9341_transmit32(ILI9341_CASET, display_x, display_x + display_w - 1);
  ili9341_transmit32(ILI9341_PASET, display_y, display_y + display_h - 1);

  ili9341_set_command(ILI9341_RAMWR);
  ili9341_start_writing();

  // The char cell buffer is the line buffer. It holds only CHAR_WIDTH * CHAR_HEIGHT * BUFFER_CHARS pixels, much
  // less than a wide rect has in a row, so a row is written in pieces of what fits
  constexpr uint16_t bufferPixels = CHAR_HEIGHT * CHAR_WIDTH * BUFFER_CHARS;
  const uint16_t chunk = display_w < bufferPixels ? display_w : bufferPixels;
  for (uint16_t i = 0; i < chunk; i++) {
    buffer[i] = color;
  }

  // Write the buffer for each row
  for (uint16_t i = 0; i < display_h; i++) {
    uint16_t remaining = display_w;
    while (remaining > 0) {
      const uint16_t n = remaining < chunk ? remaining : chunk;
      ili9341_write_data_continuous((uint8_t *)buffer, n * sizeof(uint16_t));
      remaining -= n;
    }
  }

  ili9341_stop_writing();

  // Restore original rotation
  ili9341_set_command(ILI9341_MADCTL);
  ili9341_command_param(LCD_MADCTL_DEFAULT);
}

inline void chargfx_draw_region(uint8_t x, uint8_t y, uint8_t width) {
  if (y >= highlight_cells.y0 && y <= highlight_cells.y1 && x <= highlight_cells.x1 &&
      x + width - 1 >= highlight_cells.x0) {
    highlight_overdrawn = true;
  }

  uint16_t screen_x = x * CHAR_WIDTH;
  uint16_t screen_y = (TEXT_HEIGHT - 1 - y) * CHAR_HEIGHT;
  uint16_t screen_width = width * CHAR_WIDTH;

  ili9341_transmit32(ILI9341_CASET, screen_y, screen_y + CHAR_HEIGHT - 1);
  ili9341_transmit32(ILI9341_PASET, screen_x, screen_x + screen_width - 1);

  ili9341_set_command(ILI9341_RAMWR);
  ili9341_start_writing();

  bool haveDmaInFlight = false;

  for (int page = x; page < x + width; page++) {
    uint16_t *buffer_idx = buffer;

    for (int col = y; col >= y; col--) {
      int idx = col * TEXT_WIDTH + page;

      ScreenCharacter ch = screen[idx];
      if (highlight.SuppressCap(page, col, ch)) {
        // focus cap before the highlight arrived: plain background, drawn for real once it's there
        cap_suppressed[idx] = true;
        ch.word = ' ';
      }
      shown_screen[idx] = ch;
      shown_colors[idx] = colors[idx];

      uint16_t character = ch.word;
      uint16_t fg = palette[colors[idx] >> 4];
      uint16_t bg = palette[colors[idx] & 0x0f];

      const uint16_t *glyph = font_bitmaps[character];

      for (int glyphY = 0; glyphY < CHAR_HEIGHT; glyphY++) {
        uint16_t pixels = glyph[glyphY];

        for (int glyphX = CHAR_WIDTH - 1; glyphX >= 0; glyphX--) {
          uint16_t mask = 1u << glyphX;
          *buffer_idx++ = (pixels & mask) ? fg : bg;
        }
      }
    }

    if (haveDmaInFlight) {
      while (dma_channel_is_busy(DISPLAY_DMA_CH)) {
      }
      while (spi_is_busy(DISPLAY_SPI)) {
      }
    }

    dma_channel_set_read_addr(DISPLAY_DMA_CH, buffer, false);
    dma_channel_set_trans_count(DISPLAY_DMA_CH, CHAR_WIDTH * CHAR_HEIGHT * sizeof(uint16_t), true);

    haveDmaInFlight = true;

    uint16_t *tmp = buffer;
    buffer = buffer_dma;
    buffer_dma = tmp;
  }

  if (haveDmaInFlight) {
    while (dma_channel_is_busy(DISPLAY_DMA_CH)) {
    }
    while (spi_is_busy(DISPLAY_SPI)) {
    }
  }

  ili9341_stop_writing();
}

static uint16_t rgb565_brightness(uint16_t color, uint8_t brightness) {
  static const int8_t sine_brightness[32] = {0, 1,  2,  3,  4,  5,  5,  6,  6,  5,  5,  4,  4,  3,  2,  1,
                                             0, -1, -2, -3, -4, -5, -5, -6, -6, -5, -5, -4, -4, -3, -2, -1};

  // Convert byte-swapped RGB565 to normal packed RGB565.
  color = SWAP_BYTES(color);

  const int32_t level = sine_brightness[brightness & 0x1f];

  int32_t red = (color >> 11) & 0x1F;  // 0..31
  int32_t green = (color >> 5) & 0x3F; // 0..63
  int32_t blue = color & 0x1F;         // 0..31

  // Additive brightness adjustment.
  red += level;
  green += level * 2;
  blue += level;

  // Clamp components.
  if (red < 0) {
    red = 0;
  } else if (red > 31) {
    red = 31;
  }
  if (green < 0) {
    green = 0;
  } else if (green > 63) {
    green = 63;
  }
  if (blue < 0) {
    blue = 0;
  } else if (blue > 31) {
    blue = 31;
  }
  // Repack normal RGB565.
  const uint16_t adjusted = (uint16_t)((red << 11) | (green << 5) | blue);

  // Return in the palette's byte-swapped format.
  return SWAP_BYTES(adjusted);
}

// `pulse` is passed in rather than kept static here: this is called once per
// row, so owning the counter would make a multi-row focus rect pulse N times
// faster and shade each row differently.
inline void chargfx_draw_highlight_region(uint8_t x, uint8_t y, uint8_t width, uint8_t pulse) {
  uint16_t screen_x = x * CHAR_WIDTH;
  uint16_t screen_y = (TEXT_HEIGHT - 1 - y) * CHAR_HEIGHT;
  uint16_t screen_width = width * CHAR_WIDTH;
  uint16_t screen_height = CHAR_HEIGHT;

  uint16_t currentPalette[16];

  for (size_t i = 0; i < 16; ++i) {
    currentPalette[i] = rgb565_brightness(palette[i], pulse);
  }

  ili9341_transmit32(ILI9341_CASET, screen_y, screen_y + screen_height - 1);
  ili9341_transmit32(ILI9341_PASET, screen_x, screen_x + screen_width - 1);

  ili9341_set_command(ILI9341_RAMWR);
  ili9341_start_writing();

  bool haveDmaInFlight = false;

  const uint16_t empty_mask[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  for (int page = x; page < x + width; page++) {
    uint16_t *buffer_idx = buffer;

    int col = y;
    int idx = col * TEXT_WIDTH + page;

    uint16_t character = screen[idx].word;

    int fg_idx = (colors[idx] >> 4) & 0x0F;
    int bg_idx = colors[idx] & 0x0F;

    uint16_t fg_highlight = currentPalette[fg_idx];
    uint16_t bg_highlight = currentPalette[bg_idx];
    uint16_t fg = palette[fg_idx];
    uint16_t bg = palette[bg_idx];

    // get the glyph
    const uint16_t *glyph = font_bitmaps[character];

    // get character mask
    int mask_index = font_mask_indices[character];
    const uint16_t *mask = (mask_index == -1) ? empty_mask : font_masks_all[mask_index];

    for (int glyphY = 0; glyphY < CHAR_HEIGHT; glyphY++) {
      uint16_t pixels = glyph[glyphY];
      uint16_t mask_bits = mask[glyphY];

      for (int glyphX = CHAR_WIDTH - 1; glyphX >= 0; glyphX--) {
        uint16_t bit_mask = 1u << glyphX;

        if (mask_bits & bit_mask) {
          *buffer_idx++ = (pixels & bit_mask) ? fg : bg;
        } else {
          *buffer_idx++ = (pixels & bit_mask) ? fg_highlight : bg_highlight;
        }
      }
    }

    if (haveDmaInFlight) {
      while (dma_channel_is_busy(DISPLAY_DMA_CH)) {
      }
      while (spi_is_busy(DISPLAY_SPI)) {
      }
    }

    dma_channel_set_read_addr(DISPLAY_DMA_CH, buffer, false);
    dma_channel_set_trans_count(DISPLAY_DMA_CH, CHAR_WIDTH * screen_height * sizeof(uint16_t), true);

    haveDmaInFlight = true;

    uint16_t *tmp = buffer;
    buffer = buffer_dma;
    buffer_dma = tmp;
  }

  if (haveDmaInFlight) {
    while (dma_channel_is_busy(DISPLAY_DMA_CH)) {
    }
    while (spi_is_busy(DISPLAY_SPI)) {
    }
  }

  ili9341_stop_writing();
}

void chargfx_draw_changed() {
  // PROFILE_FUNCTION();

  for (uint8_t y = 0; y < TEXT_HEIGHT; y++) {
    int start = -1;

    for (uint8_t x = 0; x < TEXT_WIDTH; x++) {
      int idx = y * TEXT_WIDTH + x;

      // held cells (see FocusHighlightAnimator) keep their flag and are left to the
      // highlight pass, they end a run just like unchanged ones
      if (changed[idx] && !highlight.IsHeld(x, y)) {
        if (start < 0) {
          start = x;
        }

        changed[idx] = false;
      } else if (start >= 0) {
        chargfx_draw_region(start, y, x - start);

        start = -1;
      }
    }

    if (start >= 0) {
      chargfx_draw_region(start, y, TEXT_WIDTH - start);
    }
  }
}

void chargfx_draw_screen() {
  // draw the whole screen
  for (int y = 0; y < TEXT_HEIGHT; y++) {
    chargfx_draw_region(0, y, TEXT_WIDTH);
  }
}

void chargfx_set_palette_color(int idx, uint16_t rgb565_color) {
  palette[idx] = SWAP_BYTES(rgb565_color);
}

void chargfx_init() {
  ili9341_init();
}

void chargfx_get_screen_storage(ScreenCharacter **outScreen, uint8_t **outColors, bool **outChanged) {
  *outScreen = screen;
  *outColors = colors;
  *outChanged = changed;
}

void chargfx_draw_focus_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
  width = (x + width > TEXT_WIDTH) ? TEXT_WIDTH - x : width;

  // One pulse step per frame, shared by every row of the rect.
  static uint8_t pulse = 0;
  pulse++;

  for (int dy = 0; dy < height; dy++) {
    chargfx_draw_highlight_region(x, y + dy, width, pulse);
  }
}

// ---- animated focus highlight ---------------------------------------------
//
// There is no framebuffer on the device, so instead of drawing over the screen
// and restoring a backup (like the host does) every cell the highlight touches
// now or touched last frame is composed from scratch and sent to the LCD: with
// the highlight overlay for the pixels inside it, as it was last drawn by the
// regular pass (shown_screen/shown_colors) everywhere else.

static uint16_t rgb888_to_palette565(uint32_t rgb) {
  const uint16_t r = (rgb >> 16) & 0xFF;
  const uint16_t g = (rgb >> 8) & 0xFF;
  const uint16_t b = rgb & 0xFF;
  return SWAP_BYTES((uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)));
}

static uint32_t palette_to_rgb888(uint16_t swapped) {
  const uint32_t c = SWAP_BYTES(swapped);
  const uint32_t r = ((c >> 11) & 0x1F) << 3;
  const uint32_t g = ((c >> 5) & 0x3F) << 2;
  const uint32_t b = (c & 0x1F) << 3;
  return (r << 16) | (g << 8) | b;
}

void chargfx_set_focus_highlight_duration_ms(uint32_t ms) {
  highlight.SetDurationMs(ms);
}

// Cancel the animation, the next begin places the highlight on its target at once.
void chargfx_snap_focus_highlight() {
  highlight.Snap();
}

void chargfx_begin_focus_highlight(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
  // fill color: background color of the first character cell in the focus rect
  const int fx = x < TEXT_WIDTH ? x : TEXT_WIDTH - 1;
  const int fy = y < TEXT_HEIGHT ? y : TEXT_HEIGHT - 1;
  const uint32_t fill = palette_to_rgb888(palette[colors[fy * TEXT_WIDTH + fx] & 0x0F]);

  highlight.Update(x, y, width, height, fill, to_ms_since_boot(get_absolute_time()));

  if (!highlight.Running()) {
    // the highlight has arrived: draw the caps that were held back
    for (int i = 0; i < TEXT_HEIGHT * TEXT_WIDTH; ++i) {
      if (cap_suppressed[i]) {
        cap_suppressed[i] = false;
        changed[i] = true;
      }
    }
  }
}

// Sends one composed cell (CHAR_WIDTH * CHAR_HEIGHT pixels in `buffer`) to the LCD.
static void chargfx_send_cell(int cx, int cy) {
  const uint16_t screen_x = cx * CHAR_WIDTH;
  const uint16_t screen_y = (TEXT_HEIGHT - 1 - cy) * CHAR_HEIGHT;

  ili9341_transmit32(ILI9341_CASET, screen_y, screen_y + CHAR_HEIGHT - 1);
  ili9341_transmit32(ILI9341_PASET, screen_x, screen_x + CHAR_WIDTH - 1);

  ili9341_set_command(ILI9341_RAMWR);
  ili9341_start_writing();

  dma_channel_set_read_addr(DISPLAY_DMA_CH, buffer, false);
  dma_channel_set_trans_count(DISPLAY_DMA_CH, CHAR_WIDTH * CHAR_HEIGHT * sizeof(uint16_t), true);
  while (dma_channel_is_busy(DISPLAY_DMA_CH)) {
  }
  while (spi_is_busy(DISPLAY_SPI)) {
  }

  ili9341_stop_writing();
}

// Pixel (glyphY, glyphX) of cell (cx, cy) sits at visual (cx * CHAR_WIDTH + glyphY,
// cy * CHAR_HEIGHT + glyphX), same as in chargfx_draw_region.
static void chargfx_draw_highlight_cell(int cx, int cy, const FocusHighlightAnimator::PixelRect *r, uint16_t fill565) {
  const int idx = cy * TEXT_WIDTH + cx;
  // outside of the highlight: what the regular pass last drew
  const uint16_t shown_fg = palette[shown_colors[idx] >> 4];
  const uint16_t shown_bg = palette[shown_colors[idx] & 0x0f];
  const uint16_t *shown_glyph = font_bitmaps[shown_screen[idx].word];
  // inside of it: the current text
  const uint16_t cur_fg = palette[colors[idx] >> 4];
  ScreenCharacter cur = screen[idx];
  if (highlight.IsTargetCap(cx, cy, cur)) {
    cur.word = ' '; // fill, not the cap glyph
  }
  const uint16_t *cur_glyph = font_bitmaps[cur.word];

  uint16_t *out = buffer;
  for (int glyphY = 0; glyphY < CHAR_HEIGHT; glyphY++) {
    const int vx = cx * CHAR_WIDTH + glyphY;
    for (int glyphX = CHAR_WIDTH - 1; glyphX >= 0; glyphX--) {
      const uint16_t bit = 1u << glyphX;
      const int vy = cy * CHAR_HEIGHT + glyphX;
      if (r && vx >= r->x0 && vx < r->x1 && vy >= r->y0 && vy < r->y1) {
        // glyphs show in the moving rect's core, and always inside the target focus rect
        const bool in_core = (vx >= r->coreX0 && vx < r->coreX1) ||
                             (vx >= r->targetX0 && vx < r->targetX1 && vy >= r->targetY0 && vy < r->targetY1);
        *out++ = (in_core && (cur_glyph[glyphY] & bit)) ? cur_fg : fill565;
      } else {
        *out++ = (shown_glyph[glyphY] & bit) ? shown_fg : shown_bg;
      }
    }
  }

  chargfx_send_cell(cx, cy);
}

static bool pixel_rect_hits_cell(const FocusHighlightAnimator::PixelRect &r, int cx, int cy) {
  return cx * CHAR_WIDTH < r.x1 && (cx + 1) * CHAR_WIDTH > r.x0 && cy * CHAR_HEIGHT < r.y1 &&
         (cy + 1) * CHAR_HEIGHT > r.y0;
}

// Last frame's highlight, what each cell under it showed, and whether it is valid.
static bool have_prev = false;
static FocusHighlightAnimator::PixelRect prev_rect;
static ScreenCharacter prev_screen[TEXT_HEIGHT * TEXT_WIDTH] = {0};
static uint8_t prev_colors[TEXT_HEIGHT * TEXT_WIDTH] = {0};

void chargfx_draw_focus_highlight() {
  FocusHighlightAnimator::PixelRect cur;
  const bool have_cur = highlight.GetPixelRect(cur);

  if (!have_cur && !have_prev) {
    return;
  }

  const bool steady = have_cur && have_prev && cur == prev_rect && !highlight_overdrawn;

  // bounding box of the cells touched now or last frame
  FocusHighlightAnimator::CellRect box = {TEXT_WIDTH, TEXT_HEIGHT, -1, -1};
  for (const auto *r : {have_cur ? &cur : nullptr, have_prev ? &prev_rect : nullptr}) {
    if (!r)
      continue;
    const auto c = highlight.CellsOf(*r);
    box.x0 = c.x0 < box.x0 ? c.x0 : box.x0;
    box.y0 = c.y0 < box.y0 ? c.y0 : box.y0;
    box.x1 = c.x1 > box.x1 ? c.x1 : box.x1;
    box.y1 = c.y1 > box.y1 ? c.y1 : box.y1;
  }

  const uint16_t fill565 = have_cur ? rgb888_to_palette565(cur.fill) : 0;

  for (int cy = box.y0; cy <= box.y1; ++cy) {
    for (int cx = box.x0; cx <= box.x1; ++cx) {
      const int idx = cy * TEXT_WIDTH + cx;
      const bool in_cur = have_cur && pixel_rect_hits_cell(cur, cx, cy);
      const bool in_prev = have_prev && pixel_rect_hits_cell(prev_rect, cx, cy);
      if (!in_cur && !in_prev) {
        continue;
      }
      if (in_cur) {
        // nothing moved and the text under it is the same: still on the LCD
        if (steady && screen[idx].word == prev_screen[idx].word && colors[idx] == prev_colors[idx]) {
          continue;
        }
        chargfx_draw_highlight_cell(cx, cy, &cur, fill565);
        prev_screen[idx] = screen[idx];
        prev_colors[idx] = colors[idx];
      } else {
        // left behind by the highlight: back to what the regular pass drew
        chargfx_draw_highlight_cell(cx, cy, nullptr, 0);
      }
    }
  }

  have_prev = have_cur;
  if (have_cur) {
    prev_rect = cur;
    highlight_cells = highlight.CellsOf(cur);
  } else {
    highlight_cells = {0, 0, -1, -1};
  }
  highlight_overdrawn = false;
}
