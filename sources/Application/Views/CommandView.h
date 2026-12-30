/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "Application/Utils/HelpContext.h"
#include "ModalView.h"

#ifndef COMMAND_VIEW_H
#define COMMAND_VIEW_H

class I_Instrument;

class CommandView : public ModalView {

public:
  // instrument: the instrument of the step. Commands it does not support are drawn as inactive (nullptr: all active)
  // context: where the command is edited, for its help
  static CommandView *Create(View &view, Token command, I_Instrument *instrument,
                             HelpContext context = HelpContext::Phrase);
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
  CommandView(View &view, Token command, I_Instrument *instrument, HelpContext context);

private:
  void ProcessSelection(ButtonMask mask);
  bool supported(Token command) const;

  int index_ = 0;
  I_Instrument *instrument_ = nullptr;
  HelpContext context_ = HelpContext::Phrase;
};

#endif