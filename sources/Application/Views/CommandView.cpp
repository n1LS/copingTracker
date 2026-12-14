/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "CommandView.h"
#include "Application/Views/BaseClasses/ModalStorage.h"

#include "Application/AppWindow.h"
#include "Application/Instruments/CommandList.h"
#include "Application/Instruments/I_Instrument.h"

const int commandsPerRow = 6;

CommandView *CommandView::Create(View &view, Token command, I_Instrument *instrument) {
  return new (ModalStorage::Acquire<CommandView>()) CommandView(view, command, instrument);
}

CommandView::~CommandView() {
}

void CommandView::Destroy() {
  ModalStorage::Destroy(this);
}

void CommandView::OnFocus() {
}

CommandView::CommandView(View &view, Token command, I_Instrument *instrument)
    : ModalView(view), instrument_(instrument) {
  SetCommand(command);
}

bool CommandView::supported(Token command) const {
  // the player handles its commands for every instrument
  if (instrument_ == nullptr || CommandList::IsPlayerCommand(command)) {
    return true;
  }
  return instrument_->SupportsCommand(command);
}

void CommandView::DrawView() {
  int top = 2;
  DrawWindow(1, top, 30, 18, "Command Selector");

  DrawFilledBorder(2, top + 3, 28, 8, Theme::Dialog::Panel::sub, true);

  for (int cmd = 0; cmd < CommandList::CommandCount; cmd++) {
    bool active = cmd == index_;
    Token command = CommandList::AllCommands[cmd];
    const bool inactive = !supported(command);

    int x = 4 + (cmd % commandsPerRow) * 4;
    int y = top + 4 + (cmd / commandsPerRow);

    if (active) {
      SetColor(Theme::Dialog::Button::bg(true));
      SetBackgroundColor(Theme::Dialog::Panel::sub);
      DrawChar(x - 1, y, CHAR(char_button_border_left_s));
      DrawChar(x + 3, y, CHAR(char_button_border_right_s));

      SetColor(Theme::Dialog::Button::fg(active));
      SetBackgroundColor(Theme::Dialog::Button::bg(true));
    } else {
      SetColor(inactive ? Theme::View::legend : Theme::View::fg);
      SetBackgroundColor(Theme::Dialog::Panel::sub);
    }

    DrawString(x, y, command.c_str());
  }

  DrawFilledBorder(2, top + 11, 28, 6, Theme::Dialog::Panel::bg, true);
  drawCommandLegend(3, top + 12, CommandList::AllCommands[index_]);
}

void CommandView::ProcessSelection(ButtonMask mask) {
  if (mask & BM_RIGHT) {
    index_ = (index_ + 1) % CommandList::CommandCount;
  } else if (mask & BM_LEFT) {
    index_ = (index_ + CommandList::CommandCount - 1) % CommandList::CommandCount;
  } else if (mask & BM_DOWN) {
    index_ = (index_ + commandsPerRow) % CommandList::CommandCount;
  } else if (mask & BM_UP) {
    index_ = (index_ + CommandList::CommandCount - commandsPerRow) % CommandList::CommandCount;
  }

  SetDirty(true);
}

void CommandView::ButtonUp(ButtonMask button, ButtonMask mask) {
  if (mask == 0) {
    // all keys up, return
    EndModal(GetCommmand().raw());
  }
}

void CommandView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  // directional navigation through the commands. The picker is opened while
  // ENTER is held, so other held buttons are deliberately ignored here.
  if (newButton & BM_DIRECTIONAL) {
    ProcessSelection(newButton);
  } else if (newButton == BM_EDIT) { // ENTER shows the modal -> + EDIT means delete
    EndModal(Token::InstrumentCommandNone);
  }
}

void CommandView::SetCommand(Token command) {
  for (int c = 0; c < CommandList::CommandCount; c++) {
    if (CommandList::AllCommands[c] == command) {
      index_ = c;
      break;
    }
  }
}

Token CommandView::GetCommmand() {
  return CommandList::AllCommands[index_];
}

void CommandView::OnPlayerUpdate(PlayerEventType, unsigned int currentTick) {
}