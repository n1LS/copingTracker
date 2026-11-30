/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the PatchBay Boot Manager
 */

#include "bl_ui.h"
#include "Adapters/copingTracker/platform/platform.h"
#include "Adapters/copingTracker/system/input.h"
#include "Application/Views/BaseClasses/View.h"
#include "Foundation/Types/Colors.h"
#include "bl_config.h"
#include "bl_flash_logic.h"
#include "bl_keys.h"
#include "bl_log.h"
#include "bl_menu.h"
#include "bl_path_utils.h"
#include "bl_sd_ops.h"
#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"
#include "pico/time.h"

namespace {

constexpr uint32_t kDebounceMs = 25;
// Window after startup in which a held key cancels the auto boot.
constexpr uint32_t kQuickBootWindowMs = 50;
// Gives the display a moment to settle before the device resets.
constexpr uint32_t kResetDelayMs = 100;

// Everything the menu needs to know, in one place.
struct UiState {
  bool sd_ready = false;
  Uf2FileEntry files[kMaxUf2Files] = {};
  int count = 0;
  int selected = 0;
  char installed_firmware[64] = {0};
  char installed_bin[80] = {0};
  bool dirty = true; // the list needs to be redrawn

  bool hasInstalled() const {
    return installed_bin[0] != 0;
  }

  bool isInstalled(const char *path) const {
    return hasInstalled() && bl_str_equals_ci(path, installed_bin);
  }

  void moveSelection(int step) {
    if (count > 0) {
      selected = (selected + step + count) % count;
      dirty = true;
    }
  }

  const char *selectedPath() const {
    return files[selected].path;
  }
};

// ── Startup ─────────────────────────────────────────────────────────────────

void reportAppBootTrace() {
  bootlog("BOOTDBG: wd_caused=%d scratch2=0x%08x scratch3=0x%08x", watchdog_caused_reboot() ? 1 : 0,
          watchdog_hw->scratch[2], watchdog_hw->scratch[3]);

  if (watchdog_hw->scratch[2] != kAppBootTraceMagic) {
    return;
  }
  const uint32_t stage = watchdog_hw->scratch[3];
  bootlog("BOOTDBG: app-trace stage=0x%08x", stage);
}

// Mounts the card, imports new UF2 files and loads the firmware library. The
// installed firmware is preselected.
void loadLibrary(UiState &ui) {
  if (!bl_mount_sd()) {
    menu_show_sd_warning();
    return;
  }

  ui.sd_ready = true;
  bl_read_firmware_info(ui.installed_firmware, sizeof(ui.installed_firmware), ui.installed_bin,
                        sizeof(ui.installed_bin));

  const int inbox_count = bl_scan_uf2_inbox(ui.files, kMaxUf2Files);
  bl_import_uf2_to_firmwares(ui.files, inbox_count);

  ui.count = bl_scan_firmware_bins(ui.files, kMaxUf2Files);

  ui.selected = 0;
  if (ui.hasInstalled()) {
    for (int i = 0; i < ui.count; ++i) {
      if (ui.isInstalled(ui.files[i].path)) {
        ui.selected = i;
        break;
      }
    }
  }
}

// Boots the installed firmware right away, unless a key is held during the
// first moments. Returns when the boot was cancelled (or there is nothing to
// boot). Draws nothing before that, the auto boot path needs a blank screen.
void autoBootUnlessKeyHeld(const UiState &ui, KeyDebouncer &keys) {
  const uint32_t start_ms = millis();
  while ((millis() - start_ms) < kQuickBootWindowMs) {
    keys.update(scanKeys(), millis());
    if (keys.keys() != 0) {
      return;
    }
  }

  if (ui.hasInstalled()) {
    bl_boot_installed(true);
  }
}

// ── Actions ─────────────────────────────────────────────────────────────────

void showNoFirmwareMessage() {
  menu_show_message("No firmware in /firmwares. Add a UF2 to SD root, reboot.", nullptr, LIGHT_YELLOW);
}

// Reboots into the ROM USB mass storage mode for uploading a UF2.
void enterUsbMode() {
  sleep_ms(kResetDelayMs);
  platform_bootloader();
}

// Flashes the selected firmware and boots it. The installed firmware is booted
// directly, unless `always_flash` is set.
void activateSelection(UiState &ui, bool always_flash) {
  if (ui.count <= 0) {
    showNoFirmwareMessage();
    return;
  }

  const char *path = ui.selectedPath();
  if (!always_flash && ui.isInstalled(path)) {
    bl_boot_installed(false);
  } else {
    bl_handle_flash_and_boot(&g_sd, path);
  }
  ui.dirty = true;
}

// Polls whether the card is still there and warns when it got removed.
void pollSdHotplug(UiState &ui, uint32_t now_ms, uint32_t &last_check_ms) {
  if (!ui.sd_ready || (now_ms - last_check_ms) < kSdPollMs) {
    return;
  }
  last_check_ms = now_ms;
  if (!bl_probe_sd_alive()) {
    ui.sd_ready = false;
    menu_show_sd_warning();
  }
}

// `pressed` are the keys that went down just now, `held` all the keys that are down.
void handleKeys(UiState &ui, uint16_t pressed, uint16_t held) {
  const bool alt = held & BM_ALT;

  if (pressed & (BM_UP | BM_DOWN)) {
    ui.moveSelection((held & BM_UP) ? -1 : 1);
  }

  if (pressed & BM_ENTER) {
    activateSelection(ui, alt); // ALT+ENTER always flashes
  }

  if (pressed & BM_PLAY) {
    if (alt) {
      enterUsbMode(); // ALT+PLAY, like EDIT
    } else {
      bl_boot_installed(false); // PLAY: boot what is installed
    }
  }

  if (pressed == BM_EDIT) {
    enterUsbMode();
  }
}

} // namespace

// ── Main loop ───────────────────────────────────────────────────────────────

void bl_run_ui_loop() {
  UiState ui;
  KeyDebouncer keys(kDebounceMs);
  uint32_t sd_last_check_ms = 0;

  reportAppBootTrace();
  loadLibrary(ui);
  autoBootUnlessKeyHeld(ui, keys);

  // The quick boot was cancelled, so the screen is ours now: paint the static
  // title bar, labels and key legend once.
  menu_render_static();

  while (true) {
    const uint32_t now_ms = millis();
    const uint16_t pressed = keys.update(scanKeys(), now_ms);

    pollSdHotplug(ui, now_ms, sd_last_check_ms);
    handleKeys(ui, pressed, keys.keys());

    if (ui.dirty) {
      menu_render_main(ui.files, ui.count, ui.selected, ui.installed_bin, ui.sd_ready);
      ui.dirty = false;
    }

    tight_loop_contents();
  }
}
