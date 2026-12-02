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

#ifndef _SCREEN_VIEW_H_
#define _SCREEN_VIEW_H_

#include "BaseClasses/View.h"
#include "ViewData.h"

class ScreenView : public View {
public:
  ScreenView(GUIWindow &w, ViewData *viewData);
  ~ScreenView();
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask) override {};
  virtual void DrawView() {};
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int tick = 0) {};
  virtual void OnFocus() {};
  virtual void AnimationUpdate() override;

  void Navigate(ViewType target, ViewTransition transition);
  // The phrase view and the piano roll share one place in the navigation map. This opens the one that was used last.
  void NavigateToPhrase(ViewTransition transition);

protected:
  virtual const char *emptyStateMessage() const;
  void drawEmptyState();
};
#endif
