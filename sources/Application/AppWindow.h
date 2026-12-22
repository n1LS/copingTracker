/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2018 Discodirt
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#ifndef _APP_WINDOW_H_
#define _APP_WINDOW_H_

#include "Application/Utility/ProjectLoader.h"
#include "Application/Views/BaseClasses/View.h"
#include "Application/Views/ViewData.h"
#include "Foundation/Observable.h"
#include "Foundation/Types/Colors.h"
#include "Foundation/Types/GraphicTypes.h"
#include "System/Process/SysMutex.h"
#include "System/io/Status.h"
#include "UIFramework/SimpleBaseClasses/GUIWindow.h"
#include <UIFramework/Framework/GUIColor.h>
#include <UIFramework/SimpleBaseClasses/EventManager.h>

#define PROP_INVERT 0x80
#define CHAR_WIDTH 10
#define CHAR_HEIGHT 10
#define SCREEN_WIDTH 32
#define SCREEN_HEIGHT 24
#define SCREEN_MAP_HEIGHT 4
#define SCREEN_MAP_WIDTH 4
#define BATTERY_GAUGE_WIDTH 4
#define SCREEN_CHARS SCREEN_WIDTH *SCREEN_HEIGHT
#define MAX_FIELD_WIDTH 32
#define SCREEN_REDRAW_RATE etClock_HZ

// number of frames a view transition (push, center reveal and collapse) takes, override with -DVIEW_TRANSITION_FRAMES=n
#ifndef VIEW_TRANSITION_FRAMES
#ifdef __PICO__
#define VIEW_TRANSITION_FRAMES 4
#else
// host build has longer animations
#define VIEW_TRANSITION_FRAMES 10
#endif
#endif
static_assert(VIEW_TRANSITION_FRAMES >= 1, "VIEW_TRANSITION_FRAMES must be at least 1");

#define INDICATOR_BATTERY_GAUGE_X (SCREEN_WIDTH - BATTERY_GAUGE_WIDTH)
#define INDICATOR_CPU_X (SCREEN_WIDTH - BATTERY_GAUGE_WIDTH - 1)
#define INDICATOR_TITLE_VU_X (INDICATOR_CPU_X - 3)
#define INDICATOR_PLAY_STATUS_X (INDICATOR_TITLE_VU_X - 2)
#define INDICATOR_PLAY_TIME_X (INDICATOR_PLAY_STATUS_X - 6)
#define INDICATOR_LOOP_MODE_X (INDICATOR_PLAY_TIME_X - 2)
#define INDICATOR_LEFT_MOST INDICATOR_LOOP_MODE_X

class View;
struct AppWindowViews;

class AppWindow : public GUIWindow, I_Observer, Status, public ProjectLoaderProtocol {
protected:
  AppWindow(I_GUIWindowImp &imp, const char *projectName);
  virtual ~AppWindow();

public:
  static AppWindow *Create(GUICreateWindowParams &, const char *projectName);

  static AppWindow *GetInstance();

  LoadProjectResult LoadProject(const char *name);

  // Public accessors for load progress (for BootView / loading UI)
  bool IsProjectLoadInProgress() const;
  void GetProjectLoadProgress(uint32_t *index, uint32_t *total, char *msgBuf, size_t bufSize) const;

  using GUIWindow::Clear;
  virtual void Clear();
  virtual void ClearTextRect(GUIRect rect);
  virtual void ForgetTextRect(GUIRect rect, Color fg, Color bg);
  virtual void DrawChar(int x, int y, char c, Font font = fRegular, bool transparent = false);
  virtual void DrawString(int x, int y, const char *string, Font font = fRegular);
  virtual void SwapColors();
  virtual void SetColor(Color color);
  virtual void SetBackgroundColor(Color color);

  void SetDirty();
  void UpdateColorsFromConfig();
  void SetSdCardPresent(bool present);

  // ProjectLoaderProtocol implementation
  virtual void onLoadPhaseAComplete() override;
  virtual void onLoadPhaseCComplete(bool success, const char *projectName) override;
  virtual void onLoadProgress(uint32_t index, uint32_t total, const char *message) override;

  void SetProjectName(const char *name);

  char projectName_[MAX_PROJECT_NAME_LENGTH + 1];

  // Accessor for callback to update instruments
  Project &GetProject() {
    return project_;
  }

  static GUIColor colorPalette_[16];

  bool buttonDown(ButtonMask button) {
    return mask_ & button;
  }

public:
  void Flush();
  void FlushTransition();
  // the screen is showing a view transition, pixels drawn over the text cells would be painted over by it
  bool IsTransitioning() const {
    return transitionType_ != vtNone;
  }
  void DelayedProjectLoad();

  View *GetCurrentView() {
    return currentView_;
  }
  void SetBootLoadTriggered(bool triggered) {
    bootLoadTriggered_ = triggered;
  }

protected: // GUIWindow implementation
  virtual bool onEvent(GUIEvent &event);
  virtual void onUpdate(bool redraw);
  virtual void LayoutChildren();
  virtual void Redraw() {};
  virtual void AnimationUpdate();

  // I_Observer implementation

  virtual void Update(Observable &o, I_ObservableData *d);

  // Status implementation

  virtual void Print(char *);

  void defineColor(Token colorCode, GUIColor &color, int paletteIndex);

private:
  bool AutoSave();

  void FlushPush();
  void FlushWindow();

  Project project_;
  ViewData viewData_;
  AppWindowViews *views_;
  View *currentView_;

  bool shouldQuit_;
  TextCase case_;
  ButtonMask mask_;

  bool lowBatteryState_;
  bool lowBatteryMessageShown_;
  bool sdCardMissing_;
  bool sdCardMessageShown_;

  static ScreenCharacter _screen[SCREEN_CHARS];
  static ScreenCharacter _preScreen[SCREEN_CHARS];
  static color_t _screenColor[SCREEN_CHARS];
  static color_t _preScreenColor[SCREEN_CHARS];

  color_t color_ = {.fg = Theme::View::fg, .bg = Theme::View::bg};

  static int charWidth_;
  static int charHeight_;

  int transitionFrame_ = -1;
  ViewTransition transitionType_ = vtNone;
  GUIRect originRect_;
  // the view is redrawn once after a transition, what it drew while the transition ran was painted over
  bool redrawAfterTransition_ = false;
  bool snapFocusAfterTransition_ = false;

  void SetTransition(ViewTransition type);

  // switch to a view, the pooled views that are not needed anymore are destroyed
  void SwitchToView(ViewType type, ViewTransition transition);
  void ShowBootView();
  void ApplyPendingSwitch();
  enum class PendingSwitch : uint8_t { None, View, Boot };
  PendingSwitch pendingSwitch_ = PendingSwitch::None;
  ViewEventData pendingView_ = {VT_SONG, vtNone};

  bool loadProject_ = false;
  ProjectLoader projectLoader_;

  bool awaitingProjectLoadAck_ = false;
  bool createProjectOnLoad_ = false;
  bool playerInitialized_ = false;
  bool bootLoadTriggered_ = false;

  uint32_t lastAutoSave = 0;

  // Counter for animation frames, updated once per frame at etClock_HZ
  static uint32_t animationFrameCounter_;

public:
  // Static accessor for the animation frame counter
  static uint32_t GetAnimationFrameCounter() {
    return animationFrameCounter_;
  }
};

// C interface for use from the hardware adapter layer
void appwindow_set_sdcard_present(bool present);

#endif
