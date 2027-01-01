/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "HostGUIFactory.h"
#include "Adapters/Host/display/chargfx_host.h"
#include "Adapters/Host/system/input.h"
#include "Application/AppWindow.h"
#include "Application/Views/BaseClasses/View.h"
#include "Foundation/Types/ButtonTypes.h"
#include "Foundation/Types/GraphicTypes.h"
#include "Services/Midi/MidiService.h"
#include "System/System/System.h"
#include "UIFramework/Framework/GUIColor.h"
#include "UIFramework/Interfaces/I_GUIGraphics.h"
#include <SDL2/SDL.h>
#include <algorithm>
#include <cstring>
#include <iostream>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static GUIEventPadButtonType eventMappingHost[11] = {
    EPBT_LEFT,   // Left
    EPBT_DOWN,   // Down
    EPBT_RIGHT,  // Right
    EPBT_UP,     // Up
    EPBT_L,      // ALT
    EPBT_B,      // EDIT
    EPBT_A,      // ENTER
    EPBT_R,      // NAV
    EPBT_START,  // PLAY
    EPBT_SELECT, // unused
    EPBT_POWER   // unused
};

class HostGUIWindowImp : public I_GUIWindowImp, public I_Observer {
public:
  HostGUIWindowImp(GUICreateWindowParams &p);
  virtual ~HostGUIWindowImp();

  virtual void Clear() override;
  virtual void SetColor(Color color) override;
  virtual void SetBackgroundColor(Color color) override;
  virtual void ClearTextRect(GUIRect rect) override;
  virtual void ForgetTextRect(GUIRect rect, Color fg, Color bg) override;
  virtual void DrawString(int x, int y, const char *string, Font font = fRegular) override;
  virtual void DrawChar(int x, int y, char c, Font font = fRegular, bool transparent = false) override;
  virtual GUIRect GetRect() override;
  virtual const GUIRect GetFocusRect() const override;
  virtual void Invalidate() override;
  virtual void Lock() override;
  virtual void Unlock() override;
  virtual void Flush() override;
  virtual void PushEvent(GUIEvent &event) override;
  virtual void DrawRect(const GUIRect r) override;
  virtual void SendPalette() override;
  virtual void SetPalette(const GUIColor *palette, int colorCount) override;
  virtual void mirrorUIConnectionChanged(bool connected) override;

  static void ProcessButtonChange(ButtonMask changeMask, ButtonMask buttonMask);
  virtual void Update(Observable &o, I_ObservableData *d);

private:
  SDL_Window *window_;
  SDL_Renderer *renderer_;
  SDL_Texture *texture_;
  GUIRect focus_rect_;
};

HostGUIWindowImp::HostGUIWindowImp(GUICreateWindowParams &p) : window_(nullptr), renderer_(nullptr), texture_(nullptr) {
  chargfx_init();

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");

  window_ = SDL_CreateWindow(p.title ? p.title : "copingTracker", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             320 * 2, 240 * 2, SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI);

  if (window_) {
    renderer_ = SDL_CreateRenderer(window_, -1, 0);
    if (renderer_) {
      texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, 320, 240);
      SDL_SetTextureScaleMode(texture_, SDL_ScaleModeNearest);
    }
  }
}

HostGUIWindowImp::~HostGUIWindowImp() {
  if (texture_)
    SDL_DestroyTexture(texture_);
  if (renderer_)
    SDL_DestroyRenderer(renderer_);
  if (window_)
    SDL_DestroyWindow(window_);
}

void HostGUIWindowImp::Clear() {
  chargfx_clear();
}

void HostGUIWindowImp::SetColor(Color color) {
  chargfx_set_foreground(color);
}

void HostGUIWindowImp::SetBackgroundColor(Color color) {
  chargfx_set_background(color);
}

void HostGUIWindowImp::ClearTextRect(GUIRect rect) {
  chargfx_set_background(BLACK);

  int x_end = rect.Right();
  int y_end = rect.Bottom();
  for (int y = rect.Top(); y < y_end && y < 24; ++y) {
    for (int x = rect.Left(); x < x_end && x < 32; ++x) {
      chargfx_set_cursor(x, y);
      chargfx_putc(' ', false);
    }
  }
}

void HostGUIWindowImp::DrawString(int x, int y, const char *string, Font font) {
  if (!string)
    return;
  chargfx_set_cursor(x, y);

  for (const char *p = string; *p; ++p) {
    chargfx_putc(*p, false);
    if (chargfx_get_cursor_x() < 31) {
      chargfx_set_cursor(chargfx_get_cursor_x() + 1, y);
    }
  }
}

void HostGUIWindowImp::DrawChar(int x, int y, char c, Font font, bool transparent) {
  chargfx_set_cursor(x, y);
  chargfx_set_font(font);
  chargfx_putc(c, transparent);
}

GUIRect HostGUIWindowImp::GetRect() {
  return GUIRect(0, 0, 320, 240);
}

const GUIRect HostGUIWindowImp::GetFocusRect() const {
  return focus_rect_;
}

void HostGUIWindowImp::Invalidate() {
  chargfx_draw_changed();
}

void HostGUIWindowImp::Lock() {
}

void HostGUIWindowImp::Unlock() {
}

void HostGUIWindowImp::Flush() {
  if (!renderer_ || !texture_)
    return;

  // Animated focus highlight, in 3 steps around the regular text rasterization:
  // begin/erase before it, draw after it. The pulse glow
  // (chargfx_draw_focus_rect) is disabled for now.
  if (_window) {
    const GUIRect r = _window->GetFocusRect();
    if (_window->ConsumeFocusRectSnap()) {
      chargfx_snap_focus_highlight();
    }
    chargfx_begin_focus_highlight(r.Left(), r.Top(), r.Width(), r.Height());
  }
  chargfx_erase_focus_highlight();

  // Rasterize the changed text cells from the text screen into the pixel
  // buffer. RasterizeChar() only runs through these draw helpers, so without
  // this call text would never make it to the SDL texture.
  chargfx_draw_changed();

  if (_window) {
    chargfx_draw_focus_highlight();
  }

  uint32_t *pixels = chargfx_get_pixel_buffer();
  SDL_UpdateTexture(texture_, nullptr, pixels, 320 * 4);

  SDL_RenderClear(renderer_);
  SDL_RenderCopy(renderer_, texture_, 0, 0);
  SDL_RenderPresent(renderer_);
}

void HostGUIWindowImp::PushEvent(GUIEvent &event) {
}

void HostGUIWindowImp::DrawRect(const GUIRect r) {
  chargfx_fill_rect(r.Left(), r.Top(), r.Right() - r.Left(), r.Bottom() - r.Top());
}

void HostGUIWindowImp::ForgetTextRect(GUIRect r, Color fg, Color bg) {
  ScreenCharacter *screen;
  uint8_t *colors;
  bool *changed;
  chargfx_get_screen_storage(&screen, &colors, &changed);
  if (!screen || !colors || !changed) {
    return;
  }

  // blank cells like the ones a cleared screen has, nothing to draw now or later
  const uint8_t blank = static_cast<uint8_t>((fg << 4) | bg);
  for (int y = std::max(r.Top(), 0); y < r.Bottom() && y < CHARGFX_TEXT_HEIGHT; ++y) {
    for (int x = std::max(r.Left(), 0); x < r.Right() && x < CHARGFX_TEXT_WIDTH; ++x) {
      const int idx = y * CHARGFX_TEXT_WIDTH + x;
      screen[idx].word = 0;
      colors[idx] = blank;
      changed[idx] = false;
    }
  }
}

void HostGUIWindowImp::SendPalette() {
}

void HostGUIWindowImp::SetPalette(const GUIColor *palette, int colorCount) {
  if (!palette)
    return;

  for (int i = 0; i < colorCount && i < 16; ++i) {
    uint16_t rgb565 = ((palette[i].r_ >> 3) << 11) | ((palette[i].g_ >> 2) << 5) | (palette[i].b_ >> 3);
    chargfx_set_palette_color(i, rgb565);
  }

  // palette cxhanges are not reflected until the next draw call, so force a draw here
  chargfx_draw_screen();
}

void HostGUIWindowImp::mirrorUIConnectionChanged(bool connected) {
}

void HostGUIWindowImp::ProcessButtonChange(ButtonMask changeMask, ButtonMask buttonMask) {
  int e = 1;
  AppWindow *window = AppWindow::GetInstance();
  if (!window)
    return;

  for (int i = 0; i < 10; i++) {
    if (changeMask & e) {
      GUIEventType type = (buttonMask & e) ? ET_PADBUTTONDOWN : ET_PADBUTTONUP;
      GUIEvent event(eventMappingHost[i], type);
      window->DispatchEvent(event);
    }
    e = e << 1;
  }
}

void HostGUIWindowImp::Update(Observable &o, I_ObservableData *d) {
  WatchedVariable &v = (WatchedVariable &)o;
  switch (v.GetToken()) {
    case Token::VarMirrorUI:
      // the host application (currently) does not support mirrorUI
      break;
  }
}

static HostGUIWindowImp *s_window_imp = nullptr;

/******************************************************************************/

class HostEventManager : public EventManager {
public:
  virtual int MainLoop() override;
  // one frame of the main loop, false when the loop is to be left with result
  bool Step(int &result);
  virtual void SetVirtualButtonMask(ButtonMask buttonMask, bool pressed) override;

private:
  static constexpr int FRAME_MS = 33;

  unsigned long tick_ = 0;
  bool initialized_ = false;
  ButtonMask previous_mask_ = BM_EMPTY;
  unsigned long last_key_time_ = 0;
  bool is_repeating_ = false;
  // buttons held on screen (the button pad of the web build), merged with the keyboard
  ButtonMask virtual_mask_ = BM_EMPTY;
  static constexpr unsigned long KEY_DELAY = 500;
  static constexpr unsigned long KEY_REPEAT = 25;
};

bool HostEventManager::Step(int &result) {
  AppWindow *app_window = AppWindow::GetInstance();
  if (!app_window) {
    result = 1;
    return false;
  }

  tick_++;

  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT) {
      result = 0;
      return false;
    }
  }

  if (MidiService *midi = MidiService::GetInstance()) {
    midi->Poll();
  }

  ButtonMask new_mask = static_cast<ButtonMask>(scanKeys() | virtual_mask_);

  unsigned long now = tick_ * FRAME_MS;

  // A change event only reports the buttons that changed, so a held
  // direction is not re-sent when another button is pressed or released.
  // Repeat ticks (no change) re-send the held directions.
  ButtonMask send_mask =
      static_cast<ButtonMask>((new_mask != previous_mask_) ? (new_mask ^ previous_mask_) : (new_mask & BM_DIRECTIONAL));
  bool newly_pressed = (new_mask & ~previous_mask_) != 0;

  bool got_event = false;

  if (new_mask == previous_mask_) {
    if (is_repeating_ && (now - last_key_time_) > KEY_REPEAT) {
      got_event = (send_mask != 0);
    }
    if (!is_repeating_ && (now - last_key_time_) > KEY_DELAY) {
      got_event = (send_mask != 0);
      if (got_event)
        is_repeating_ = true;
    }
  } else {
    got_event = (send_mask != 0);
    // a release alone must not interrupt the repeat of a still held direction
    if (got_event && newly_pressed)
      is_repeating_ = false;
  }

  if (got_event && initialized_) {
    last_key_time_ = now;
    s_window_imp->ProcessButtonChange(send_mask, new_mask);
    previous_mask_ = new_mask;
  }

  if (tick_ > 5) {
    initialized_ = true;
  }

  if (initialized_) {
    try {
      app_window->ClockTick();
      app_window->Flush();
    } catch (const std::exception &e) {
      std::cerr << "Exception in MainLoop: " << e.what() << std::endl;
      result = 1;
      return false;
    } catch (...) {
      std::cerr << "Unknown exception in MainLoop" << std::endl;
      result = 1;
      return false;
    }
  }

  return true;
}

int HostEventManager::MainLoop() {
  if (!AppWindow::GetInstance())
    return 1;

#ifdef __EMSCRIPTEN__
  // the browser calls the frames, this does not return. A frame that fails ends the loop.
  emscripten_set_main_loop_arg(
      [](void *self) {
        int result = 0;
        if (!static_cast<HostEventManager *>(self)->Step(result)) {
          emscripten_cancel_main_loop();
        }
      },
      this, 1000 / FRAME_MS, 1);
  return 0;
#else
  int result = 0;
  while (Step(result)) {
    SDL_Delay(FRAME_MS);
  }
  return result;
#endif
}

void HostEventManager::SetVirtualButtonMask(ButtonMask buttonMask, bool pressed) {
  virtual_mask_ = static_cast<ButtonMask>(pressed ? (virtual_mask_ | buttonMask) : (virtual_mask_ & ~buttonMask));
}

static HostEventManager s_event_manager;

#ifdef __EMSCRIPTEN__
// called by the button pad of the web shell page (shell.html), mask is a ButtonMask
extern "C" EMSCRIPTEN_KEEPALIVE void coping_virtual_button(int mask, int pressed) {
  s_event_manager.SetVirtualButtonMask(static_cast<ButtonMask>(mask), pressed != 0);
}
#endif

HostGUIFactory::HostGUIFactory() {
}

HostGUIFactory::~HostGUIFactory() {
}

I_GUIWindowImp &HostGUIFactory::CreateWindowImp(GUICreateWindowParams &params) {
  alignas(HostGUIWindowImp) static char mem[sizeof(HostGUIWindowImp)];
  s_window_imp = new (mem) HostGUIWindowImp(params);
  return *s_window_imp;
}

EventManager *HostGUIFactory::GetEventManager() {
  return &s_event_manager;
}
