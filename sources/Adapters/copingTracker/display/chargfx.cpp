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
#include "font.generated.h"
#include "gpio.h"
#include "hardware/dma.h"
#include "hardware/spi.h"
#include "ili9341.h"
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

      uint16_t character = screen[idx].word;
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

      if (changed[idx]) {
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