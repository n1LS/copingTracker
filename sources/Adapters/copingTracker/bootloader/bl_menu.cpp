/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the PatchBay Boot Manager
 */

#include "bl_menu.h"
#include "bl_gfx.h"
#include "bl_path_utils.h"
#include <cstdint>
#include <cstring>

// Layout of the main screen, in character cells.
constexpr uint8_t kInstalledRow = 2;
constexpr uint8_t kInstalledNameCol = 12;
constexpr uint8_t kListBoxTop = 4;
constexpr uint8_t kListBoxBottom = 23;
constexpr uint8_t kListFirstRow = 6;
constexpr int kListRows = 16;
constexpr uint8_t kListCol = 3;
constexpr uint8_t kListWidth = TEXT_WIDTH - 6;
constexpr uint8_t kLegendFirstRow = 25;

static void render_text(uint8_t x, uint8_t y, const char *s) {
  gfx_set_cursor(x, y);
  while (*s && x < TEXT_WIDTH) {
    x++;
    gfx_putc(*s++);
  }
}

// Render `s` starting at (x, y), then pad with spaces out to (x + width) so
// any previous longer content at that row is overwritten.
static void render_text_padded(uint8_t x, uint8_t y, const char *s, uint8_t width) {
  uint8_t col = x;
  const uint8_t end = (x + width < TEXT_WIDTH) ? (x + width) : TEXT_WIDTH;
  gfx_set_cursor(col, y);
  while (*s && col < end) {
    col++;
    gfx_putc(*s++);
  }
  while (col < end) {
    col++;
    gfx_putc(' ');
  }
}

// ── Shared border-drawing helpers ───────────────────────────────────────────

// Draw a horizontal line from col_left to col_right (inclusive) at row y.
static void draw_h_line(uint8_t y, uint8_t col_left, uint8_t col_right, char ch) {
  for (uint8_t x = col_left; x <= col_right; ++x) {
    gfx_set_cursor(x, y);
    gfx_putc(ch);
  }
}

// Draw the full single-line border rectangle spanning top_y..bot_y.  The
// border occupies columns 1..TEXT_WIDTH-2 (TEXT_WIDTH-2 columns wide).
// Vertical sides are drawn on all interior rows.
static void draw_border_rect(uint8_t top_y, uint8_t bot_y, Color color) {
  gfx_set_foreground(color);

  // Top border: ┌───...──┐
  gfx_set_cursor(1, top_y);
  gfx_putc(CHAR(char_border_single_topLeft_s));
  draw_h_line(top_y, 2, TEXT_WIDTH - 2, CHAR(char_border_single_horizontal_s));
  gfx_set_cursor(TEXT_WIDTH - 2, top_y);
  gfx_putc(CHAR(char_border_single_topRight_s));

  // Vertical sides on every row between top and bottom.
  for (uint8_t y = top_y + 1; y < bot_y; ++y) {
    gfx_set_cursor(1, y);
    gfx_putc(CHAR(char_border_single_vertical_s));
    gfx_set_cursor(TEXT_WIDTH - 2, y);
    gfx_putc(CHAR(char_border_single_vertical_s));
  }

  // Bottom border: └───...──┘
  gfx_set_cursor(1, bot_y);
  gfx_putc(CHAR(char_border_single_bottomLeft_s));
  draw_h_line(bot_y, 2, TEXT_WIDTH - 2, CHAR(char_border_single_horizontal_s));
  gfx_set_cursor(TEXT_WIDTH - 2, bot_y);
  gfx_putc(CHAR(char_border_single_bottomRight_s));
}

// Render one text row inside a bordered box with vertical edges and padding.
static void render_box_row(uint8_t y, const char *text) {
  gfx_set_cursor(1, y);
  gfx_putc(CHAR(char_border_single_vertical_s));
  uint8_t col = 2;
  const uint8_t end = TEXT_WIDTH - 2;
  auto put = [&](char c) {
    if (col < end) {
      col++;
      gfx_putc(c);
    }
  };
  put(' ');
  while (text && *text) {
    put(*text++);
  }
  while (col < end) {
    put(' ');
  }
  gfx_set_cursor(TEXT_WIDTH - 2, y);
  gfx_putc(CHAR(char_border_single_vertical_s));
}

void menu_render_static(void) {
  gfx_clear(BLACK);
  gfx_set_background(BLUE);
  gfx_set_foreground(WHITE);

  // Title bar — full-width inverted.
  char title[TEXT_WIDTH + 1];
  std::memset(title, ' ', TEXT_WIDTH);
  title[TEXT_WIDTH] = 0;
  const char *t = "PatchBay - Boot Manager - b13";
  std::memcpy(title + 1, t, std::strlen(t));
  render_text(0, 0, title);

  // Static labels.
  gfx_set_background(BLACK);
  gfx_set_foreground(LIGHT_GRAY);
  render_text(1, kInstalledRow, "Installed:");

  // box around the firmware list, the dynamic list lives inside it.
  draw_border_rect(kListBoxTop, kListBoxBottom, LIGHT_GRAY);

  // Key legend at the bottom
  gfx_set_foreground(LIGHT_GRAY);
  // max length      "KEYNAME " |                             "                             "
  render_text(1, kLegendFirstRow, "  ENTER " char_border_single_vertical_s " flash & boot selection      ");
  render_text(1, kLegendFirstRow + 1, "   PLAY " char_border_single_vertical_s " boot installed firmware     ");
  render_text(1, kLegendFirstRow + 2, "DOWN,UP " char_border_single_vertical_s " change selection            ");
  render_text(1, kLegendFirstRow + 3, "   EDIT " char_border_single_vertical_s " run bootloader & upload .uf2");

  gfx_draw_changed();
}

// Display name of a firmware: no directory and no .bin/.uf2 extension.
static void firmware_display_name(const char *path, char *out, size_t out_size) {
  bl_copy_str(out, out_size, bl_path_basename(path));
  if (!bl_strip_extension_ci(out, ".bin")) {
    (void)bl_strip_extension_ci(out, ".uf2");
  }
}

void menu_render_main(const Uf2FileEntry *uf2_files, int uf2_count, int selected_index, const char *installed_bin,
                      bool sd_ready) {
  const bool has_installed = installed_bin && installed_bin[0];

  // Installed firmware name
  char fw_buf[TEXT_WIDTH];
  firmware_display_name(has_installed ? installed_bin : "(none)", fw_buf, sizeof(fw_buf));
  gfx_set_background(BLACK);
  gfx_set_foreground(WHITE);
  render_text_padded(kInstalledNameCol, kInstalledRow, fw_buf, TEXT_WIDTH - 4);

  if (!sd_ready || uf2_count == 0) {
    menu_show_message_box("No firmware files found.", "Add .uf2 to SD card root, then reboot.");
    gfx_draw_changed();
    return;
  }

  // Every row is repainted (with padding) so transitions between different
  // file counts clean themselves up.
  const int shown = uf2_count < kListRows ? uf2_count : kListRows;
  for (int i = 0; i < shown; ++i) {
    gfx_set_background(i == selected_index ? BLUE : BLACK);
    gfx_set_foreground(WHITE);

    char name[64];
    firmware_display_name(uf2_files[i].path, name, sizeof(name));

    // Prefix the installed entry with "* "; align all others with "  ".
    char row[40];
    row[0] = (has_installed && bl_str_equals_ci(uf2_files[i].path, installed_bin)) ? '*' : ' ';
    row[1] = ' ';
    bl_copy_str(row + 2, sizeof(row) - 2, name);

    render_text_padded(kListCol, static_cast<uint8_t>(kListFirstRow + i), row, kListWidth);
  }

  gfx_draw_changed();
}

void menu_show_message_box(const char *line1, const char *line2, Color color) {
  // 4-row info box with two text lines.
  const uint8_t y_top = 13;

  gfx_set_background(BLACK);
  draw_border_rect(y_top, y_top + 3, color);
  render_box_row(y_top + 1, line1);
  render_box_row(y_top + 2, line2);

  gfx_draw_changed();
}

void menu_show_sd_warning() {
  menu_show_message_box("SD card cannot be read.", "Insert a card & press any button to reboot", LIGHT_RED);
}

void menu_show_message(const char *message, const char *message2, Color color) {
  // Single-line modal box spanning the full width, vertically centered in
  // the list area. The next menu_render_main() will fully overwrite it.
  const uint8_t y_top = 14;

  // Combine message and optional message2 into one row.
  char text[TEXT_WIDTH];
  bl_copy_str(text, sizeof(text), message);
  if (message2) {
    bl_append_str(text, sizeof(text), " ");
    bl_append_str(text, sizeof(text), message2);
  }

  draw_border_rect(y_top, y_top + 2, color);
  render_box_row(y_top + 1, text);

  gfx_draw_changed();
}
