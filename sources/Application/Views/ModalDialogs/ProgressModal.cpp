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

#include "ProgressModal.h"
#include "Application/AppWindow.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include <nanoprintf.h>

ProgressModal::ProgressModal(View &view, const char *title, Readout readout)
    : ModalView(view), title_(title), readout_(readout) {
}

ProgressModal::~ProgressModal() {
}

void ProgressModal::SetProgress(uint8_t percent) {
  percent_ = percent > 100 ? 100 : percent;
}

void ProgressModal::SetElapsedSeconds(uint32_t seconds) {
  elapsedSeconds_ = seconds;
}

void ProgressModal::SetStatus(const char *text) {
  status_ = text;
}

void ProgressModal::SetDone() {
  done_ = true;
  percent_ = 100;
}

void ProgressModal::SetCancelable(bool cancelable) {
  cancelable_ = cancelable;
}

void ProgressModal::SetCancelHandler(CancelHandler handler) {
  cancelHandler_ = handler;
}

void ProgressModal::DrawView() {
  const int x = (SCREEN_WIDTH - dialogWidth_) / 2;
  const int y = (SCREEN_HEIGHT - dialogHeight_) / 2;

  DrawWindow(x, y, dialogWidth_, dialogHeight_, title_.c_str());

  // progress frame
  DrawFilledBorder(x + 1, y + 6, dialogWidth_ - 2, 3, Theme::Dialog::Panel::bg, true);
}

void ProgressModal::OnPlayerUpdate(PlayerEventType, unsigned int) {
}

void ProgressModal::OnFocus() {
}

void ProgressModal::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  (void)mask;
  if (newButton == BM_ENTER) {
    // the cancel happens on release, pressing alone only shows the button pressed
    if (!done_ && !cancelable_) {
      return;
    }
    enterDown_ = true;
  }

  // Only set dirty if we didn't handle the button press
  isDirty_ = true;
}

void ProgressModal::ButtonUp(ButtonMask button, ButtonMask mask) {
  (void)mask;
  // only a press that happened inside the dialog acts on it, not the release of the ENTER that opened it
  if ((button == BM_ENTER) && enterDown_) {
    enterDown_ = false;
    if (!done_ && cancelable_ && cancelHandler_.is_valid()) {
      cancelHandler_();
    }
    // dismiss on release, so the ENTER release does not reach the view below
    EndModal(0);
  }
}

void ProgressModal::AnimationUpdate() {
  OnTick();

  const int x = (SCREEN_WIDTH - dialogWidth_) / 2;
  const int y = (SCREEN_HEIGHT - dialogHeight_) / 2;

  drawProgress(x + 2, y + 7);

  SetColor(Theme::Dialog::fg);
  SetBackgroundColor(Theme::Dialog::bg);

  // action button, blanked while the work can not be stopped
  if (done_ || cancelable_) {
    DrawButton(x + 6, y + 10, done_ ? "  OK  " : "Cancel", true, enterDown_, Theme::Dialog::bg);
    focusRect_ = GUIRect(x + 6, y + 10, 8, 1);
  } else {
    DrawString(x + 6, y + 10, "        ");
  }

  // status line
  char buf[17];
  npf_snprintf(buf, sizeof(buf), "%-16.16s", status_.c_str());
  SetBackgroundColor(Theme::Dialog::bg);
  SetColor(Theme::Dialog::fg);
  DrawString(x + 2, y + 4, buf);
}

void ProgressModal::drawProgress(int x, int y) {
  char buf[16];
  SetColor(WHITE);
  SetBackgroundColor(BLACK);
  horizontal_bar_graph_10(buf, percent_);
  DrawString(x, y, buf, fGraphic);

  if (readout_ == Readout::Percent) {
    npf_snprintf(buf, sizeof(buf), "  %3d%%", percent_);
  } else {
    npf_snprintf(buf, sizeof(buf), " %02u:%02u", static_cast<unsigned int>((elapsedSeconds_ / 60) % 100),
                 static_cast<unsigned int>(elapsedSeconds_ % 60));
  }
  DrawString(x + 10, y, buf);
}
