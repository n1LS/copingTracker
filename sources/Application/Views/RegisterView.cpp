/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RegisterView.h"
#include "Application/AppWindow.h"
#include "Application/Player/Player.h"
#include "Application/Utils/ContextLegend.generated.h"
#include "Application/Utils/char.h"
#include <algorithm>
#include <cstring>

// Screen columns of the grid, the same as in the song view: the register numbers and the columns (3 characters each)
static constexpr int ROW_NUMBER_X = 3;
static constexpr int CHANNEL_X = 5;

// the bank that a column of the grid shows
static int bankOf(int column) {
  return column < SONG_CHANNEL_COUNT ? column + 1 : REGISTER_BANK_FLOW;
}

static uint8_t getValue(int column, int row) {
  return Registers::Get(bankOf(column), row);
}

static void setValue(int column, int row, uint8_t value) {
  Registers::Set(bankOf(column), row, value);
}

RegisterView::RegisterView(GUIWindow &w, ViewData *viewData) : ScreenView(w, viewData) {
}

RegisterView::~RegisterView() {
}

void RegisterView::OnFocus() {
  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
}

/******************************************************************************
 Editing
 ******************************************************************************/

void RegisterView::updateCursor(int dx, int dy) {
  column_ = std::clamp(column_ + dx, 0, COLUMNS - 1);
  row_ = std::clamp(row_ + dy, 0, ROWS - 1);
  isDirty_ = true;
}

void RegisterView::updateValue(int offset) {
  const uint8_t value = static_cast<uint8_t>(std::clamp(getValue(column_, row_) + offset, 0, 0xFF));
  setValue(column_, row_, value);
  // 00 counts as empty, it does not become the last value
  if (value != 0) {
    lastValue_ = value;
  }
  isDirty_ = true;
}

void RegisterView::pasteLast() {
  const uint8_t value = getValue(column_, row_);
  if (value == 0) {
    setValue(column_, row_, lastValue_);
    isDirty_ = true;
  } else {
    lastValue_ = value;
  }
}

void RegisterView::cutPosition() {
  beginSelection();
  cutSelection();
}

// overwrites the values from the cursor on, what does not fit the grid is dropped
void RegisterView::pasteClipboard() {
  const int width = std::min(clipboard_.width_, COLUMNS - column_);
  const int height = std::min(clipboard_.height_, ROWS - row_);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      setValue(column_ + x, row_ + y, clipboard_.data_[y * clipboard_.width_ + x]);
    }
  }
  isDirty_ = true;
}

/******************************************************************************
 Selection
 ******************************************************************************/

void RegisterView::beginSelection() {
  if (clipboard_.active_) {
    return;
  }
  clipboard_.active_ = true;
  clipboard_.x_ = column_;
  clipboard_.y_ = row_;
  saveColumn_ = column_;
  saveRow_ = row_;
}

void RegisterView::endSelection() {
  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  column_ = saveColumn_;
  row_ = saveRow_;
  isDirty_ = true;
}

GUIRect RegisterView::getSelectionRect() const {
  const int left = std::min(clipboard_.x_, column_);
  const int top = std::min(clipboard_.y_, row_);
  return GUIRect(left, top, std::max(clipboard_.x_, column_) - left + 1, std::max(clipboard_.y_, row_) - top + 1);
}

void RegisterView::copySelectionData() {
  const GUIRect r = getSelectionRect();
  clipboard_.width_ = r.Width();
  clipboard_.height_ = r.Height();

  uint8_t *dst = clipboard_.data_;
  for (int row = r.Top(); row < r.Bottom(); row++) {
    for (int column = r.Left(); column < r.Right(); column++) {
      *dst++ = getValue(column, row);
    }
  }
}

// the values go to the clipboard and become 00, nothing moves
void RegisterView::cutSelection() {
  const GUIRect r = getSelectionRect();
  copySelectionData();
  for (int row = r.Top(); row < r.Bottom(); row++) {
    for (int column = r.Left(); column < r.Right(); column++) {
      setValue(column, row, 0);
    }
  }
  endSelection();
}

void RegisterView::extendSelection() {
  const GUIRect r = getSelectionRect();
  if (r.Width() < COLUMNS) {
    if (column_ < clipboard_.x_) {
      column_ = 0;
      clipboard_.x_ = COLUMNS - 1;
    } else {
      column_ = COLUMNS - 1;
      clipboard_.x_ = 0;
    }
  } else if (row_ < clipboard_.y_) {
    row_ = 0;
    clipboard_.y_ = ROWS - 1;
  } else {
    row_ = ROWS - 1;
    clipboard_.y_ = 0;
  }
  isDirty_ = true;
}

void RegisterView::nudgeSelection(int dx, int dy) {
  const GUIRect r = getSelectionRect();
  const int left = r.Left();
  const int top = r.Top();
  const int right = r.Right(); // exclusive, as is bottom
  const int bottom = r.Bottom();
  if (left + dx < 0 || right + dx > COLUMNS || top + dy < 0 || bottom + dy > ROWS) {
    return;
  }

  if (dy != 0) {
    for (int column = left; column < right; column++) {
      const uint8_t jumped = getValue(column, dy > 0 ? bottom : top - 1);
      if (dy > 0) {
        for (int row = bottom - 1; row >= top; row--) {
          setValue(column, row + 1, getValue(column, row));
        }
        setValue(column, top, jumped);
      } else {
        for (int row = top; row < bottom; row++) {
          setValue(column, row - 1, getValue(column, row));
        }
        setValue(column, bottom - 1, jumped);
      }
    }
  }

  if (dx != 0) {
    for (int row = top; row < bottom; row++) {
      const uint8_t jumped = getValue(dx > 0 ? right : left - 1, row);
      if (dx > 0) {
        for (int column = right - 1; column >= left; column--) {
          setValue(column + 1, row, getValue(column, row));
        }
        setValue(left, row, jumped);
      } else {
        for (int column = left; column < right; column++) {
          setValue(column - 1, row, getValue(column, row));
        }
        setValue(right - 1, row, jumped);
      }
    }
  }

  // the selection, the position it started at and the cursor move
  clipboard_.x_ += dx;
  clipboard_.y_ += dy;
  saveColumn_ += dx;
  saveRow_ += dy;
  column_ += dx;
  row_ += dy;
  isDirty_ = true;
}

/******************************************************************************
 Playback, the columns are the channels as in the song view
 ******************************************************************************/

bool RegisterView::cursorChannels(int &from, int &to) const {
  from = column_;
  to = column_;
  if (clipboard_.active_) {
    const GUIRect r = getSelectionRect();
    from = r.Left();
    to = r.Right() - 1;
  }
  to = std::min(to, SONG_CHANNEL_COUNT - 1);
  return from <= to;
}

void RegisterView::start(bool requestStop) {
  Player *player = Player::GetInstance();
  int from;
  int to;
  if (!cursorChannels(from, to)) {
    if (player->GetSequencerMode() == SM_LIVE) {
      return;
    }
    to = from;
  }
  player->OnSongStartButton(from, to, requestStop, false);
}

void RegisterView::startImmediate() {
  if (column_ == FLOW_COLUMN) {
    return;
  }
  Player::GetInstance()->OnSongStartButton(column_, column_, false, true);
}

void RegisterView::startCurrentRow() {
  Player *player = Player::GetInstance();
  player->SetSequencerMode(SM_LIVE);
  isDirty_ = true;
  player->OnSongStartButton(0, SONG_CHANNEL_COUNT - 1, false, false);
}

/******************************************************************************
 Buttons
 ******************************************************************************/

bool RegisterView::NavigationDown(ButtonMask direction) {
  switch (direction) {
    case BM_UP:
      Navigate(VT_TABLE_FLOW, vtRevealFromTop);
      break;
    case BM_LEFT:
      Navigate(VT_MIXER, vtRevealFromLeft);
      break;
    default:
      break;
  }
  return true;
}

void RegisterView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  // the menu that ALT + EDIT opened: any other button starts the selection
  if (viewMode_ == VM_CLONE) {
    viewMode_ = VM_SELECTION;
  }

  if (viewMode_ == VM_SELECTION) {
    beginSelection();
    processSelectionButtonMask(newButton, mask);
  } else {
    processNormalButtonMask(newButton, mask);
  }
}

void RegisterView::ButtonUp(ButtonMask button, ButtonMask mask) {
  // there is nothing to do in the menu without ALT: the selection starts here
  if (viewMode_ == VM_CLONE && button == BM_ALT) {
    viewMode_ = VM_SELECTION;
    beginSelection();
    isDirty_ = true;
  }
}

void RegisterView::processNormalButtonMask(ButtonMask newButton, ButtonMask mask) {
  if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    viewMode_ = VM_CLONE;
  } else if (mask == BM_EDIT) {
    if (newButton == BM_PLAY && Player::GetInstance()->GetSequencerMode() == SM_LIVE) {
      startImmediate();
    }
  } else if (mask == BM_ENTER) {
    switch (newButton) {
      case BM_EDIT:
        cutPosition();
        break;
      case BM_DOWN:
        updateValue(-0x10);
        break;
      case BM_UP:
        updateValue(0x10);
        break;
      case BM_LEFT:
        updateValue(-0x01);
        break;
      case BM_RIGHT:
        updateValue(0x01);
        break;
      default:
        break;
    }
  } else if (newButton == BM_ENTER) {
    if (mask == BM_ALT) {
      pasteClipboard();
    } else if (mask == 0) {
      pasteLast();
    }
  } else if (mask == BM_NAV) {
    if (newButton == BM_PLAY) {
      start(true);
    }
  } else if (mask == BM_ALT) {
    if (newButton == BM_PLAY) {
      startCurrentRow();
    }
  } else if (mask == 0) {
    switch (newButton) {
      case BM_DOWN:
        updateCursor(0, 1);
        break;
      case BM_UP:
        updateCursor(0, -1);
        break;
      case BM_LEFT:
        updateCursor(-1, 0);
        break;
      case BM_RIGHT:
        updateCursor(1, 0);
        break;
      case BM_PLAY:
        start(false);
        break;
      default:
        break;
    }
  }
}

void RegisterView::processSelectionButtonMask(ButtonMask newButton, ButtonMask mask) {
  if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    extendSelection();
  } else if ((newButton & BM_DIRECTIONAL) && mask == (BM_ENTER | BM_EDIT)) {
    nudgeSelection(newButton == BM_RIGHT  ? +1
                   : newButton == BM_LEFT ? -1
                                          : 0,
                   newButton == BM_DOWN ? +1
                   : newButton == BM_UP ? -1
                                        : 0);
  } else if (IsChord(newButton, mask, BM_EDIT)) {
    copySelectionData();
    endSelection();
  } else if (IsChord(newButton, mask, BM_ENTER, BM_ALT)) {
    cutSelection();
  } else if (mask == BM_NAV) {
    if (newButton == BM_PLAY) {
      start(true);
    }
  } else if (mask == 0) {
    switch (newButton) {
      case BM_DOWN:
        updateCursor(0, 1);
        break;
      case BM_UP:
        updateCursor(0, -1);
        break;
      case BM_LEFT:
        updateCursor(-1, 0);
        break;
      case BM_RIGHT:
        updateCursor(1, 0);
        break;
      case BM_PLAY:
        start(false);
        break;
      default:
        break;
    }
  }
}

ContextLegend RegisterView::currentContextLegend() const {
  if (viewMode_ == VM_CLONE) {
    return ContextLegend::RegisterMenu;
  }
  if (viewMode_ == VM_SELECTION || clipboard_.active_) {
    // the same combos as in the song view
    return ContextLegend::SongSelection;
  }
  // a single button that is down (not an arrow): the chords that can follow
  switch (chordHintButtons()) {
    case BM_ALT:
      return ContextLegend::RegisterChordsAlt;
    case BM_NAV:
      return ContextLegend::RegisterChordsNav;
    case BM_EDIT:
      return ContextLegend::RegisterChordsEdit;
    case BM_ENTER:
      return ContextLegend::RegisterChordsEnter;
    default:
      break;
  }
  return ContextLegend::None;
}

/******************************************************************************
 Drawing
 ******************************************************************************/

void RegisterView::drawCell(int column, int row) {
  const GUIPoint anchor = GetAnchor();
  const int x = CHANNEL_X + 3 * column;
  const int y = anchor.y_ + row;

  bool highlighted;
  bool nextHighlighted = false;
  if (clipboard_.active_) {
    GUIRect selRect = getSelectionRect();
    highlighted = selRect.Contains({column, row});
    nextHighlighted = highlighted && selRect.Contains({column + 1, row});
  } else {
    highlighted = column == column_ && row == row_;
  }

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::Song::fg(row % ALT_ROW_NUMBER == 0));
  if (highlighted) {
    SwapColors();
  }

  // the focus follows the cursor, also while selecting
  if (column == column_ && row == row_) {
    focusRect_ = GUIRect(x, y, 2, 1);
  }

  const uint8_t value = getValue(column, row);
  drawn_[column][row] = value;
  char buffer[3];
  byteToHexString(value, buffer);
  DrawString(x, y, buffer);

  // the space to the next column is part of a selection that spans it
  if (!nextHighlighted) {
    SetBackgroundColor(Theme::View::bg);
  }
  DrawChar(x + 2, y, ' ');
}

// the notes of the channels under their columns, the one of the cursor is highlighted (none on the flow track)
void RegisterView::drawRegisterNotes() {
  drawNotes(CHANNEL_X, column_);
}

void RegisterView::DrawView() {
  Clear();

  DrawTitle("Register Viewer");

  const GUIPoint anchor = GetAnchor();

  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::bg);
  DrawString(CHANNEL_X, anchor.y_ - 1, "T1 T2 T3 T4 T5 T6 T7 T8 Fl");

  // the register numbers are a single digit
  for (int row = 0; row < ROWS; row++) {
    char number[3];
    byteToHexString(row, number);
    SetColor(Theme::View::index(row % ALT_ROW_NUMBER == 0));
    DrawString(ROW_NUMBER_X, anchor.y_ + row, number + 1);

    for (int column = 0; column < COLUMNS; column++) {
      drawCell(column, row);
    }
  }

  SetColor(Theme::View::fg);
  drawMap();

  if (!drawContextLegendInfoArea()) {
    infoAreaMode_ = InfoAreaDrawMode::Notes;
    drawRegisterNotes();
  }

  if (Player::GetInstance()->IsRunning()) {
    OnPlayerUpdate(PET_UPDATE);
  }
}

void RegisterView::OnPlayerUpdate(PlayerEventType eventType, unsigned int tick) {
  // called from core1, AnimationUpdate does the drawing
  if (eventType != PET_STOP) {
    needsPlayTimeUpdate_ = true;
  }
  needsNotesUpdate_ = true;
}

void RegisterView::AnimationUpdate() {
  ScreenView::AnimationUpdate();

  if (HasModalView()) {
    return;
  }

  Player *player = Player::GetInstance();

  // the player changes the registers, only the cells that changed are drawn again
  for (int column = 0; column < COLUMNS; column++) {
    for (int row = 0; row < ROWS; row++) {
      if (getValue(column, row) != drawn_[column][row]) {
        drawCell(column, row);
      }
    }
  }

  if (needsNotesUpdate_) {
    if (infoAreaMode_ == InfoAreaDrawMode::Notes) {
      drawRegisterNotes();
    }
    needsNotesUpdate_ = false;
  }

  if (needsPlayTimeUpdate_) {
    SetColor(Theme::View::Title::fg);
    SetBackgroundColor(Theme::View::Title::bg);
    drawPlayTime(player, {INDICATOR_PLAY_TIME_X, 0});
    needsPlayTimeUpdate_ = false;
  }
}
