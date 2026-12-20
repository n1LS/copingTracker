/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RomplerCloneModal.h"
#include "Application/AppWindow.h"
#include "Application/Instruments/RomplerInstrument/RomplerInstrument.h"
#include "Application/Views/BaseClasses/ModalStorage.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "System/Console/nanoprintf.h"
#include <algorithm>
#include <new>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kWidth = 30;
constexpr int kHeight = 19;
constexpr int kTop = 1; // screen row of the window, the 4 bottom rows stay free

// slot columns: 3 characters per cell, the digit in the middle
constexpr int kSlotCount = RomplerInstrument::SlotCount;
constexpr int kSlotX0 = 3;
constexpr int kSlotW = 3;
constexpr int kSourceRow = 4;
constexpr int kTreeRow = 5;
constexpr int kSlotRow = 6;
constexpr int kMarkRow = 7;
constexpr int kButtonRow = kHeight - 3;
// the two buttons are centred as a pair, each is its label plus the two button ends
constexpr char kCancelLabel[] = " Cancel ";
constexpr char kCopyLabel[] = " Copy ";
constexpr int kCancelW = sizeof(kCancelLabel) - 1 + 2;
constexpr int kCopyW = sizeof(kCopyLabel) - 1 + 2;
constexpr int kButtonGap = 2;
constexpr int kCancelX = (kWidth - kCancelW - kButtonGap - kCopyW) / 2;
constexpr int kCopyX = kCancelX + kCancelW + kButtonGap;

constexpr uint8_t kFirstField = kSlotCount;
constexpr uint8_t kCancelCell = kFirstField + 8;
constexpr uint8_t kCopyCell = kCancelCell + 1;
constexpr uint8_t kCellCount = kCopyCell + 1;

struct Box {
  uint8_t field;
  const char *label;
  int8_t x;
  int8_t y;
};

// the checkboxes, in focus order
const Box kBoxes[] = {
    {RomplerCloneModal::F_ROOT, "Root", 2, 10},         {RomplerCloneModal::F_FINETUNE, "Finetune", 2, 11},
    {RomplerCloneModal::F_SETTINGS, "Settings", 2, 13}, {RomplerCloneModal::F_ATTACK, "Attack", 16, 10},
    {RomplerCloneModal::F_DECAY, "Decay", 16, 11},      {RomplerCloneModal::F_SUSTAIN, "Sustain", 16, 12},
    {RomplerCloneModal::F_RELEASE, "Release", 16, 13},  {RomplerCloneModal::F_VOLUME, "Volume", 16, 14},
};
constexpr uint8_t kBoxCount = sizeof(kBoxes) / sizeof(kBoxes[0]);

struct Cell {
  int x;
  int y;
};

// screen position of a focusable cell, see RomplerCloneModal::focus_
Cell cellAt(uint8_t cell) {
  if (cell < kFirstField) {
    return {kSlotX0 + cell * kSlotW, kSlotRow};
  }
  if (cell < kCancelCell) {
    return {kBoxes[cell - kFirstField].x, kBoxes[cell - kFirstField].y};
  }
  return {cell == kCancelCell ? kCancelX : kCopyX, kButtonRow};
}

// junction of the tree line at a slot column: up to the source, down to a target, left / right along the line
const char *junction(bool up, bool down, bool left, bool right) {
  if (up) {
    if (left && right) {
      return char_border_single_horizontalUp_s;
    }
    return left ? char_border_single_bottomRight_s : char_border_single_bottomLeft_s;
  }
  if (left && right) {
    return char_border_single_horizontalDown_s;
  }
  if (down && right) {
    return char_border_single_topLeft_s;
  }
  return char_border_single_topRight_s;
}

} // namespace

RomplerCloneModal *RomplerCloneModal::Create(View &view, RomplerInstrument *instrument, uint8_t sourceSlot) {
  return new (ModalStorage::Acquire<RomplerCloneModal>()) RomplerCloneModal(view, instrument, sourceSlot);
}

RomplerCloneModal::RomplerCloneModal(View &view, RomplerInstrument *instrument, uint8_t sourceSlot)
    : ModalView(view), instrument_(instrument), sourceSlot_(std::min<uint8_t>(sourceSlot, kSlotCount - 1)) {
  // start on the first slot that can be a target
  focus_ = kCancelCell;
  for (uint8_t s = 0; s < kSlotCount; s++) {
    if (slotSelectable(s)) {
      focus_ = s;
      break;
    }
  }
}

RomplerCloneModal::~RomplerCloneModal() {
}

void RomplerCloneModal::Destroy() {
  ModalStorage::Destroy(this);
}

// --- data --------------------------------------------------------------------

bool RomplerCloneModal::used(uint8_t slot) const {
  return instrument_ && instrument_->IsSlotUsed(slot);
}

// every slot but the source can be a target, an empty one too (it is only drawn dimmed)
bool RomplerCloneModal::slotSelectable(uint8_t slot) const {
  return slot != sourceSlot_;
}

bool RomplerCloneModal::selectable(uint8_t cell) const {
  // the slot columns depend on the instrument, Copy on what is selected, every other cell can be focused
  if (cell < kFirstField) {
    return slotSelectable(cell);
  }
  return cell != kCopyCell || canCopy();
}

bool RomplerCloneModal::canCopy() const {
  return targetMask_ != 0 && fieldMask_ != 0;
}

// --- navigation --------------------------------------------------------------

// Moves to the nearest selectable cell in a direction. LEFT/RIGHT stay on the same line, UP/DOWN prefer the same
// column. Stays put when there is none.
void RomplerCloneModal::moveFocus(int dx, int dy) {
  const Cell from = cellAt(focus_);

  int best = -1;
  int bestCost = 0;
  for (uint8_t i = 0; i < kCellCount; i++) {
    if (i == focus_ || !selectable(i)) {
      continue;
    }
    const Cell to = cellAt(i);
    const int ddx = to.x - from.x;
    const int ddy = to.y - from.y;
    int cost;
    if (dx != 0) {
      if (ddy != 0 || ddx * dx <= 0) {
        continue;
      }
      cost = abs(ddx);
    } else {
      if (ddy * dy <= 0) {
        continue;
      }
      cost = abs(ddy) * 8 + abs(ddx);
    }
    if (best < 0 || cost < bestCost) {
      best = i;
      bestCost = cost;
    }
  }
  if (best >= 0) {
    focus_ = static_cast<uint8_t>(best);
  }
}

// ENTER was released on the focused cell
void RomplerCloneModal::activate() {
  if (focus_ < kFirstField) {
    if (slotSelectable(focus_)) {
      targetMask_ ^= static_cast<uint8_t>(1 << focus_);
    }
  } else if (focus_ < kCancelCell) {
    fieldMask_ ^= kBoxes[focus_ - kFirstField].field;
  } else if (focus_ == kCancelCell) {
    EndModal(RCM_CANCEL);
  } else if (canCopy()) {
    EndModal(RCM_COPY);
  }
}

void RomplerCloneModal::ButtonUp(ButtonMask button, ButtonMask mask) {
  // actions fire on ENTER release
  if (button == BM_ENTER && enterDown_) {
    enterDown_ = false;
    isDirty_ = true;
    activate();
  }
}

void RomplerCloneModal::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  if (IsChord(newButton, mask, BM_LEFT, BM_NAV)) {
    EndModal(RCM_CANCEL);
    return;
  }

  if (IsChord(newButton, mask, BM_ENTER)) {
    enterDown_ = true;
    isDirty_ = true;
    return;
  }

  if (mask != 0) {
    return;
  }

  switch (newButton) {
    case BM_LEFT:
      moveFocus(-1, 0);
      break;
    case BM_RIGHT:
      moveFocus(1, 0);
      break;
    case BM_UP:
      moveFocus(0, -1);
      break;
    case BM_DOWN:
      moveFocus(0, 1);
      break;
    default:
      return;
  }
  isDirty_ = true;
}

// --- drawing -----------------------------------------------------------------

void RomplerCloneModal::DrawView() {
  SetBackgroundColor(Theme::Dialog::bg);

  left_ = (SCREEN_WIDTH - kWidth) / 2;
  top_ = kTop;

  DrawWindow(0, 0, kWidth, kHeight, "Clone from...");
  DrawFilledBorder(1, 8, kWidth - 2, 8, Theme::Dialog::Panel::bg, true);

  drawSlots();
  drawTree();
  drawFields();
  drawButtons();
}

void RomplerCloneModal::drawSlots() {
  for (uint8_t s = 0; s < kSlotCount; s++) {
    const int x = kSlotX0 + s * kSlotW;
    const bool isSource = s == sourceSlot_;
    const bool focused = focus_ == s;
    const int y = isSource ? kSourceRow : kSlotRow;

    Color fg;
    Color pill;
    if (isSource) {
      fg = Theme::View::Tab::fg(true);
      pill = Theme::View::Tab::bg(true);
    } else if (focused) {
      fg = Theme::Dialog::Panel::Input::fg(true);
      pill = Theme::Dialog::Panel::Input::bg(true);
    } else {
      fg = used(s) ? Theme::Dialog::Panel::Input::fg(false) : Theme::Dialog::inactive;
      pill = Theme::Dialog::Panel::Input::bg(false);
    }

    char digit[2] = {static_cast<char>('1' + s), 0};

    // button ends in the colour of the pill, the digit on the pill
    SetBackgroundColor(Theme::Dialog::bg);
    SetColor(pill);
    DrawChar(x, y, char_button_left(false));
    DrawChar(x + 2, y, char_button_right(false));
    SetBackgroundColor(pill);
    SetColor(fg);
    DrawString(x + 1, y, digit);

    if (isSource) {
      continue;
    }
    if (focused) {
      focusRect_ = GUIRect(x + left_, kSlotRow + top_, kSlotW, 1);
    }

    if (targetMask_ & (1 << s)) {
      SetColor(Theme::Dialog::fg);
      SetBackgroundColor(Theme::Dialog::bg);
      DrawString(x + 1, kMarkRow, char_indicator_up_s);
    }
  }
}

// Lines from the source down to the slots, joined at the centre of each cell.
void RomplerCloneModal::drawTree() {
  SetColor(Theme::Dialog::fg);
  SetBackgroundColor(Theme::Dialog::bg);

  const int first = kSlotX0 + 1;
  const int last = kSlotX0 + (kSlotCount - 1) * kSlotW + 1;
  for (int x = first; x <= last; x++) {
    DrawString(x, kTreeRow, char_border_single_horizontal_s);
  }

  for (uint8_t s = 0; s < kSlotCount; s++) {
    const bool up = s == sourceSlot_;
    const bool left = s > 0;
    const bool right = s < kSlotCount - 1;
    DrawString(kSlotX0 + s * kSlotW + 1, kTreeRow, junction(up, !up, left, right));
  }
}

void RomplerCloneModal::drawFields() {
  SetBackgroundColor(Theme::Dialog::Panel::bg);

  SetColor(Theme::Dialog::Panel::sub);
  DrawString(2, 9, "Pitch");
  DrawString(2, 12, "Sample");
  DrawString(16, 9, "Volume");

  for (uint8_t b = 0; b < kBoxCount; b++) {
    const Box &box = kBoxes[b];
    const bool focused = focus_ == kFirstField + b;
    const bool on = (fieldMask_ & box.field) != 0;

    char text[SCREEN_WIDTH + 1];
    npf_snprintf(text, sizeof(text), "%s %s", char_symbol_indicator_s(on), box.label);

    SetColor(focused ? Theme::Dialog::Panel::Input::fg(true) : Theme::Dialog::Panel::Input::fg(false));
    SetBackgroundColor(focused ? Theme::Dialog::Panel::Input::bg(true) : Theme::Dialog::Panel::bg);
    DrawString(box.x, box.y, text);
    if (focused) {
      focusRect_ = GUIRect(box.x + left_, box.y + top_, (int)strlen(text), 1);
    }
  }
}

void RomplerCloneModal::drawButtons() {
  const bool cancelSel = focus_ == kCancelCell;
  const bool copySel = focus_ == kCopyCell;

  auto draw = [&](int x, const char *label, bool selected) {
    const int width = DrawDialogButton(x, kButtonRow, label, selected, selected && enterDown_);
    if (selected) {
      focusRect_ = GUIRect(x + left_, kButtonRow + top_, width, 1);
    }
  };

  draw(kCancelX, kCancelLabel, cancelSel);

  if (canCopy()) {
    draw(kCopyX, kCopyLabel, copySel);
  } else {
    // disabled: just the dimmed text, no button ends, and ENTER does nothing
    SetBackgroundColor(Theme::Dialog::bg);
    SetColor(Theme::Dialog::inactive);
    DrawChar(kCopyX, kButtonRow, ' ');
    DrawString(kCopyX + 1, kButtonRow, kCopyLabel);
    DrawChar(kCopyX + kCopyW - 1, kButtonRow, ' ');
  }
}
