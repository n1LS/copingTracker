/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "ModalView.h"

#ifndef COMMAND_VIEW_H
#define COMMAND_VIEW_H

class CommandView : public ModalView {

public:
  static CommandView *Create(View &view, Token command);
  virtual void Destroy() override;
  virtual ~CommandView();

  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  virtual void ButtonUp(ButtonMask button, ButtonMask mask);
  virtual void DrawView();
  virtual void OnFocus();

  virtual void AnimationUpdate() {};
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int currentTick);

  void SetCommand(Token command);
  Token GetCommmand();

  void Reset();

protected:
  CommandView(View &view, Token command);

private:
  void ProcessSelection(ButtonMask mask);

  static bool inUse_;
  static void *storage_;

  int index_ = 0;
};

#endif