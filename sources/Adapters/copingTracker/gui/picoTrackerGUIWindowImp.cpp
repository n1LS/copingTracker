/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "picoTrackerGUIWindowImp.h"
#include "Application/Commands/EventDispatcher.h"
#include "Application/Model/Config.h"
#include "Application/Utils/char.h"
#include "System/Console/Trace.h"
#include "UIFramework/BasicDatas/GUIEvent.h"
#include "UIFramework/BasicDatas/GUIPoint.h"
#include "UIFramework/Framework/GUIColor.h"
#include "UIFramework/Interfaces/I_GUIWindowFactory.h"
#include "mirrorUI.h"
#include "mirrorUIProtocol.h"
#include "pico/stdlib.h"
#include "picoTrackerEventManager.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <string>

// Keep track of the last RGB values set for each palette index
static uint16_t lastPaletteRGB[16] = {0};

static GUIEventPadButtonType *eventMapping = eventMappingPico;

// Initialize static members
picoTrackerGUIWindowImp *picoTrackerGUIWindowImp::instance_ = NULL;

picoTrackerGUIWindowImp::picoTrackerGUIWindowImp(GUICreateWindowParams &p) {
  chargfx_init();
  instance_ = this;

  Config *config = Config::GetInstance();

  auto mirrorUIVar = (WatchedVariable *)config->FindVariable(Token::VarMirrorUI);

  // register to receive updates to mirrorUI setting
  mirrorUIVar->AddObserver(*this);
  auto mirrorUI = mirrorUIVar->GetInt();
  mirrorUIEnabled_ = mirrorUI != 0;

  chargfx_set_font(fRegular);

  if (mirrorUIEnabled_) {
    SendPalette();
  }
};

picoTrackerGUIWindowImp::~picoTrackerGUIWindowImp() {
}

void picoTrackerGUIWindowImp::mirrorUIConnectionChanged(bool connected) {
  if (connected && mirrorUIEnabled_) {
    mirrorUI_connected();
  }
}

void picoTrackerGUIWindowImp::SendPalette() {
  if (mirrorUIEnabled_) {
    mirrorUI_sendPalette(chargfx_get_palette());
  }
}

void picoTrackerGUIWindowImp::SetPalette(const GUIColor *palette, int colorCount) {
  if (!palette) {
    return;
  }

  bool paletteChanged = false;

  for (int i = 0; i < colorCount; ++i) {
    int paletteIndex = palette[i].paletteIndex_;
    if (paletteIndex < 0 || paletteIndex >= 16) {
      continue;
    }

    uint16_t rgb565 = GUIColorToRGB565(palette[i]);
    if (lastPaletteRGB[paletteIndex] != rgb565) {
      chargfx_set_palette_color(paletteIndex, rgb565);
      lastPaletteRGB[paletteIndex] = rgb565;
      paletteChanged = true;
    }
  }

  SendPalette();

  if (paletteChanged) {
    chargfx_draw_screen();
  }
}

void picoTrackerGUIWindowImp::DrawChar(int x, int y, char c, Font font, bool transparent) {
  chargfx_set_cursor(x, y);
  chargfx_set_font(font);
  chargfx_putc(c, transparent);
}

void picoTrackerGUIWindowImp::DrawString(int x, int y, const char *string, Font font) {
  if (!string) {
    return;
  }

  for (const char *current = string; *current; ++current, ++x) {
    DrawChar(x, y, *current, font);
  }
}

void picoTrackerGUIWindowImp::DrawRect(const GUIRect r) {
  // This is the local drawing command for the device's own screen.
  chargfx_fill_rect(r.Left(), r.Top(), r.Width(), r.Height());

  if (mirrorUIEnabled_) {
    mirrorUI_sendRect(r.Left(), r.Top(), r.Width(), r.Height(), chargfx_get_foreground());
  }
};

void picoTrackerGUIWindowImp::Clear() {
  chargfx_clear();
};

void picoTrackerGUIWindowImp::ClearTextRect(GUIRect r) {
  Trace::Debug("GUI ClearTextRect call");
};

void picoTrackerGUIWindowImp::ForgetTextRect(GUIRect r, Color fg, Color bg) {
  ScreenCharacter *screen;
  uint8_t *colors;
  bool *changed;
  chargfx_get_screen_storage(&screen, &colors, &changed);
  if (!screen || !colors || !changed) {
    return;
  }

  // blank cells like the ones a cleared screen has, nothing to draw now or later
  const uint8_t blank = static_cast<uint8_t>((fg << 4) | bg);
  for (int y = std::max(r.Top(), 0); y < r.Bottom() && y < TEXT_HEIGHT; ++y) {
    for (int x = std::max(r.Left(), 0); x < r.Right() && x < TEXT_WIDTH; ++x) {
      const int idx = y * TEXT_WIDTH + x;
      screen[idx].word = 0;
      colors[idx] = blank;
      changed[idx] = false;
    }
  }
}

void picoTrackerGUIWindowImp::SetColor(Color color) {
  chargfx_set_foreground(color);
};

void picoTrackerGUIWindowImp::SetBackgroundColor(Color color) {
  chargfx_set_background(color);
};

void picoTrackerGUIWindowImp::Lock() {
}

void picoTrackerGUIWindowImp::Unlock() {
}

void picoTrackerGUIWindowImp::Flush() {
  if (mirrorUIEnabled_) {
    ScreenCharacter *scr;
    uint8_t *col;
    bool *chg;
    chargfx_get_screen_storage(&scr, &col, &chg);
    mirrorUI_flush(scr, col, chg);
  }

  // Animated focus highlight: advance it before the regular text pass (which
  // leaves the focus rect cells to it) and draw it as a 2nd render pass after.
  // The pulse glow (chargfx_draw_focus_rect) is disabled for now.
  const GUIRect rect = _window->GetFocusRect();
  if (_window->ConsumeFocusRectSnap()) {
    chargfx_snap_focus_highlight();
  }

  chargfx_begin_focus_highlight(rect.Left(), rect.Top(), rect.Width(), rect.Height());
  chargfx_draw_changed();
  chargfx_draw_focus_highlight();
}

void picoTrackerGUIWindowImp::Invalidate() {
  picoTrackerEventQueue::GetInstance()->push(picoTrackerEvent(etFlush));
};

void picoTrackerGUIWindowImp::PushEvent(GUIEvent &event) {
  Trace::Debug("GUI PushEvent");
};

GUIRect picoTrackerGUIWindowImp::GetRect() {
  Trace::Debug("GUI GetRect");
  return GUIRect(0, 0, 320, 240);
}

const GUIRect picoTrackerGUIWindowImp::GetFocusRect() const {
  return _window->GetFocusRect();
}

void picoTrackerGUIWindowImp::ProcessEvent(picoTrackerEvent &event) {
  switch (event.type_) {
    case etRedraw:
      instance_->_window->Update(true);
      break;
    case etFlush:
      instance_->_window->Update(false);
      break;
    case etClock:
      instance_->_window->ClockTick();
      break;
    case count:
      break;
  }
}

void picoTrackerGUIWindowImp::ProcessButtonChange(uint16_t changeMask, ButtonMask buttonMask) {
  int e = 1;
  System *system = System::GetInstance();

  for (int i = 0; i < 10; i++) {
    if (changeMask & e) {
      bool down = buttonMask & e;
      GUIEventType type = down ? ET_PADBUTTONDOWN : ET_PADBUTTONUP;

      GUIEvent event(eventMapping[i], type);
      instance_->_window->DispatchEvent(event);

      if (instance_->mirrorUIEnabled_) {
        mirrorUI_sendInput((mirrorUIKey)i, down ? muiksDown : muiksUp);
      }
    }
    e <<= 1;
  }
}

void picoTrackerGUIWindowImp::Update(Observable &o, I_ObservableData *d) {
  WatchedVariable &v = (WatchedVariable &)o;
  switch (v.GetToken()) {
    case Token::VarMirrorUI:
      {
        auto mirrorUI = v.GetInt();
        mirrorUIEnabled_ = mirrorUI != 0;
        break;
      }
  }
}