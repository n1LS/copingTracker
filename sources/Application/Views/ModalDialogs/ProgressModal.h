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

#ifndef _PROGRESS_MODAL_H_
#define _PROGRESS_MODAL_H_

#include "Application/Views/BaseClasses/ModalView.h"
#include <cstdint>
#include <etl/delegate.h>
#include <etl/string.h>

// Generic progress dialog: window, progress bar, readout, status line and a Cancel / OK button.
// It knows nothing about what is being done. Subclasses feed it through SetProgress() / SetStatus() / SetDone()
// from OnTick(), which runs once per UI animation update before the dialog is drawn.
class ProgressModal : public ModalView {
public:
  enum class Readout { Percent, ElapsedTime };
  using CancelHandler = etl::delegate<void()>;

  ProgressModal(View &view, const char *title, Readout readout);
  virtual ~ProgressModal();

  void SetProgress(uint8_t percent);
  void SetElapsedSeconds(uint32_t seconds);
  void SetStatus(const char *text);
  // Finished: the bar is full and the button turns into OK. The modal stays open until it is pressed.
  void SetDone();
  // While false the button is hidden and ENTER does nothing (the work can no longer be safely stopped).
  void SetCancelable(bool cancelable);
  void SetCancelHandler(CancelHandler handler);

  bool IsDone() const {
    return done_;
  }

  // ModalView overrides
  void DrawView() override;
  void OnPlayerUpdate(PlayerEventType, unsigned int currentTick) override;
  void OnFocus() override;
  void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  void AnimationUpdate() override;

protected:
  // Called once per AnimationUpdate, before drawing
  virtual void OnTick() {
  }

private:
  ProgressModal(const ProgressModal &) = delete;
  ProgressModal &operator=(const ProgressModal &) = delete;

  void drawProgress(int x, int y);

  etl::string<16> title_;
  etl::string<16> status_;
  Readout readout_;
  CancelHandler cancelHandler_;
  uint8_t percent_ = 0;
  uint32_t elapsedSeconds_ = 0;
  bool done_ = false;
  bool enterDown_ = false;
  bool cancelable_ = true;

  static constexpr uint32_t dialogWidth_ = 20;
  static constexpr uint32_t dialogHeight_ = 13;
};

#endif // _PROGRESS_MODAL_H_
