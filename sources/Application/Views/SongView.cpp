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

#include "SongView.h"
#include "Application/AppWindow.h"
#include "Application/Mixer/MixerService.h"
#include "Application/Model/Table.h"
#include "Application/Player/Player.h"
#include "Application/Utils/ContextLegend.generated.h"
#include "Application/Utils/Core0Load.h"
#include "Application/Utils/char.h"
#include "Application/Views/BaseClasses/View.h"
#include "Application/Views/SampleEditorView.h"
#include "Application/Views/ToastView.h"
#include "System/Console/Trace.h"
#include "System/System/System.h"
#include "UIController.h"
#include "ViewData.h"
#include <algorithm>
#include <cstring>
#include <nanoprintf.h>
#include <string>

// Screen columns of the song grid: master loop marker, row numbers, the channels and the flow track right of them
// (3 characters each, the character left of a channel is for its play position)
static constexpr int LOOP_MARKER_X = 1;
static constexpr int ROW_NUMBER_X = 2;
static constexpr int CHANNEL_X = 5;

// The cell in a column of a song row, column SONG_FLOW_COLUMN is the flow track. Only the array of the columns that are
// accessed has to be there.
static uint8_t &songCell(SongRow *rows, uint8_t *flow, int column, int row) {
  return column >= SONG_FLOW_COLUMN ? flow[row] : rows[row].chains[column];
}

/******************************************************************************
 Constructor
 ******************************************************************************/

SongView::SongView(GUIWindow &w, ViewData *viewData) : ScreenView(w, viewData) {

  lastChain_ = 0;
  lastTable_ = FLOW_TABLE_START;

  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    this->lastPlayedPosition_[i] = 0;
    this->lastQueuedPosition_[i] = 0;
  }
  lastFlowPosition_ = -1;
  clipboard_.active_ = false;
  clipboard_.data_ = nullptr;
}

/******************************************************************************
 Destructor
******************************************************************************/

SongView::~SongView() {
}

/******************************************************************************
 Reset
******************************************************************************/

void SongView::Reset() {
  lastChain_ = 0;
  lastTable_ = FLOW_TABLE_START;

  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    lastPlayedPosition_[i] = 0;
    lastQueuedPosition_[i] = 0;
  }
  lastFlowPosition_ = -1;

  clipboard_.active_ = false;
  clipboard_.data_ = nullptr;
  clipboard_.x_ = 0;
  clipboard_.column_ = 0;
  clipboard_.y_ = 0;
  clipboard_.offset_ = 0;
  clipboard_.width_ = 0;
  clipboard_.height_ = 0;
  memset(clipboard_.storage_, 0xFF, sizeof(clipboard_.storage_));

  saveX_ = 0;
  saveY_ = 0;
  saveOffset_ = 0;
  invertBatt_ = false;
  needClear_ = false;
  needsUIUpdate_ = false;
  needsPlayTimeUpdate_ = false;
}

/*******************************************************************************
 updateChain:
        update current chain value by adding offset
        parameter
******************************************************************************/

void SongView::updateChain(int offset) {
  // the flow track holds table numbers
  if (viewData_->songFlow_) {
    unsigned char *table = viewData_->EditCurrentFlowPointer();
    updateDataValue(table, offset, TABLE_COUNT - 1, false);
    TableHolder::GetInstance()->SetUsed(*table);
    lastTable_ = *table;
    isDirty_ = true;
    return;
  }

  unsigned char chain = viewData_->UpdateSongChain(offset);
  if (chain != 0xFF) {
    viewData_->song_->chain_.SetUsed(chain);
    lastChain_ = chain;
  }
  isDirty_ = true;
}

/*******************************************************************************
 updateChain:
        set current chain value to value parameter
******************************************************************************/

void SongView::setChain(unsigned char value) {
  if (viewData_->songFlow_) {
    *viewData_->EditCurrentFlowPointer() = value;
    TableHolder::GetInstance()->SetUsed(value);
    lastTable_ = value;
  } else {
    viewData_->SetSongChain(value);
    lastChain_ = value;
  }
  isDirty_ = true;
}

/*******************************************************************************
 updateSongOffset:
        modify top of the page row in song view by
        adding offset parameter
******************************************************************************/

void SongView::updateSongOffset(int offset) {
  viewData_->UpdateSongOffset(offset);
  isDirty_ = true;
}

/*******************************************************************************
 updateCursor:
        modify location of cursor in view by
        adding dx & dy parameters
******************************************************************************/

void SongView::updateCursor(int dx, int dy) {
  viewData_->UpdateSongCursor(dx, dy);
  isDirty_ = true;
}

/*******************************************************************************
 cutPosition:
        copy current position content to clipboard &
        erase current position value
******************************************************************************/

void SongView::cutPosition() {

  // prepare selection data
  clipboard_.x_ = viewData_->SongColumn();
  clipboard_.y_ = viewData_->songY_;
  clipboard_.offset_ = viewData_->songOffset_;

  saveX_ = viewData_->SongColumn();
  saveY_ = viewData_->songY_;
  saveOffset_ = viewData_->songOffset_;

  // cut selection
  cutSelection();
}

/*******************************************************************************
 pastePosition:
        set current position to last chain value if
        current step is empty
******************************************************************************/

void SongView::pasteLast() {

  // a flow cell always has a table, it becomes the last one
  if (viewData_->songFlow_) {
    lastTable_ = *viewData_->GetCurrentFlowPointer();
    return;
  }

  // If we're on an empty spot, we past the last chain
  // otherwise we take the current chain as last

  const unsigned char *c = viewData_->GetCurrentSongPointer();
  if (*c == 0xFF) {
    unsigned char *edit = viewData_->EditCurrentSongPointer();
    *edit = lastChain_;
    viewData_->song_->chain_.SetUsed(*edit);
    isDirty_ = true;
  } else {
    lastChain_ = *c;
  }
}

/*******************************************************************************
 clonePosition:
        slim clone current position
******************************************************************************/

void SongView::clonePosition() {

  if (viewData_->songFlow_) {
    const unsigned char table = *viewData_->GetCurrentFlowPointer();
    const int copy = TableHolder::GetInstance()->Clone(table, FLOW_TABLE_START);
    if (copy != NO_MORE_TABLE) {
      setChain((unsigned char)copy);
    }
    return;
  }

  const unsigned char *pos = viewData_->GetCurrentSongPointer();
  unsigned char current = *pos;
  if (current == 255)
    return;

  uint16_t next = viewData_->song_->chain_.GetNext();
  if (next == NO_MORE_CHAIN)
    return;

  const ChainStep *src = viewData_->song_->chain_.Steps(current);
  ChainStep *dst = viewData_->song_->chain_.EditSteps(next);
  viewData_->song_->chain_.SetScaleAwareMask(next, viewData_->song_->chain_.ScaleAwareMask(current));

  for (int i = 0; i < 16; i++) {
    *dst++ = *src++;
  }
  setChain((unsigned char)next);
  isDirty_ = true;
}

// Moves a position (a row on the screen and the scroll offset of the screen) by rows. The screen only
// scrolls if the row would leave it, and the position stays valid.
static void shiftSongRow(int &y, int &offset, int delta) {
  const int row = y + offset + delta;
  const int rows = View::songRowCount_;

  if (row < offset) {
    offset = row;
  } else if (row > offset + rows - 1) {
    offset = row - (rows - 1);
  }
  offset = std::clamp(offset, 0, SONG_ROW_COUNT - rows);
  y = row - offset;
}

void SongView::nudgeSelection(int dx, int dy) {
  const GUIRect r = getSelectionRect();
  const int left = r.Left();
  const int top = r.Top();
  const int width = r.Width();
  const int height = r.Height();

  // the first / last row or channel. Chains and tables don't mix: the flow track can't be moved sideways and
  // nothing can be moved onto it
  const bool hasFlow = left + width > SONG_FLOW_COLUMN;
  if (dx != 0 && (hasFlow || left + dx < 0 || left + width - 1 + dx >= SONG_CHANNEL_COUNT)) {
    return;
  }
  if (top + dy < 0 || top + height - 1 + dy >= SONG_ROW_COUNT) {
    return;
  }

  // the rows of the selection and the one next to them that can jump in
  const int firstRow = std::max(0, top - 1);
  const int lastRow = std::min(SONG_ROW_COUNT - 1, top + height);
  Song *song = viewData_->song_;
  SongRow *rows = left < SONG_FLOW_COLUMN ? song->EditRows(firstRow, lastRow) : nullptr;
  uint8_t *flow = hasFlow ? song->EditFlowRows(firstRow, lastRow) : nullptr;

  if (dy != 0) {
    // the row in the way jumps to the row that was just emptied, in the columns of the selection
    for (int column = left; column < left + width; ++column) {
      const uint8_t jumped = songCell(rows, flow, column, dy > 0 ? top + height : top - 1);

      if (dy > 0) {
        for (int row = top + height - 1; row >= top; --row) {
          songCell(rows, flow, column, row + 1) = songCell(rows, flow, column, row);
        }
        songCell(rows, flow, column, top) = jumped;
      } else {
        for (int row = top; row < top + height; ++row) {
          songCell(rows, flow, column, row - 1) = songCell(rows, flow, column, row);
        }
        songCell(rows, flow, column, top + height - 1) = jumped;
      }
    }
  }

  if (dx != 0) {
    // the same for the channel in the way, in the rows of the selection
    for (int row = top; row < top + height; ++row) {
      unsigned char *chains = rows[row].chains;
      if (dx > 0) {
        const unsigned char jumped = chains[left + width];
        memmove(chains + left + 1, chains + left, width);
        chains[left] = jumped;
      } else {
        const unsigned char jumped = chains[left - 1];
        memmove(chains + left - 1, chains + left, width);
        chains[left + width - 1] = jumped;
      }
    }
  }

  // the selection, the position it started at (the cursor goes back there after a copy) and the cursor move
  clipboard_.x_ += dx;
  saveX_ += dx;
  if (dx != 0) {
    viewData_->SetSongColumn(viewData_->SongColumn() + dx);
  }
  if (dy != 0) {
    shiftSongRow(clipboard_.y_, clipboard_.offset_, dy);
    shiftSongRow(saveY_, saveOffset_, dy);
    shiftSongRow(viewData_->songY_, viewData_->songOffset_, dy);
  }
  isDirty_ = true;
}

void SongView::extendSelection() {
  GUIRect rect = getSelectionRect();
  // all the channels, the flow track stays in if the selection has it
  const int first = 0;
  const int last = rect.Right() > SONG_FLOW_COLUMN ? SONG_FLOW_COLUMN : SONG_CHANNEL_COUNT - 1;
  if (rect.Left() > first || rect.Right() - 1 < last) {
    if (viewData_->SongColumn() < clipboard_.x_) {
      viewData_->SetSongColumn(first);
      clipboard_.x_ = last;
    } else {
      viewData_->SetSongColumn(last);
      clipboard_.x_ = first;
    }
    isDirty_ = true;
  } else {
    if (viewData_->songY_ < clipboard_.y_) {
      viewData_->songY_ = 0;
      clipboard_.y_ = 0x17;
    } else {
      clipboard_.y_ = 0;
      viewData_->songY_ = 0x17;
    }
    isDirty_ = true;
  }
}

/*******************************************************************************
 OnFocus:
        called when current view is becoming active
******************************************************************************/

void SongView::OnFocus() {
  clipboard_.active_ = false;

  // another channel was picked elsewhere (mixer) while the cursor was on the flow track: the cursor follows
  if (viewData_->songX_ != SONG_CHANNEL_COUNT - 1) {
    viewData_->songFlow_ = false;
  }

  // eg. if the user was in master channel in mixerview and came to songview
  // we need to make sure we're not outside channel range
  if (viewData_->songX_ > SONG_CHANNEL_COUNT - 1) {
    viewData_->songX_ = 0; // default to channel 1
  }

  // the loop is part of the project (a loaded project brings its own, or none)
  const Song *song = viewData_->song_;
  if (song->HasLoop()) {
    loopA_ = song->LoopStart();
    loopB_ = song->LoopEnd();
    loopState_ = lsLooping;
    Player::GetInstance()->SetLoopPoints(loopA_, loopB_);
  } else if (loopState_ == lsLooping) {
    loopState_ = lsIdle;
    Player::GetInstance()->SetLoopPoints(NO_LOOP, NO_LOOP);
  }
}

void SongView::drawTitleText() {
  char buffer[SCREEN_WIDTH + 1];
  const char *title = Player::GetInstance()->GetSequencerMode() == SM_SONG ? "Song" : "Live";
  npf_snprintf(buffer, sizeof(buffer), "%.*s", SCREEN_WIDTH, title);
  DrawTitle(buffer);
}

GUIRect SongView::getSelectionRect() {
  // anchor and cursor in either order: the origin is the top left most point
  const int anchorY = clipboard_.y_ + clipboard_.offset_;
  const int cursorY = viewData_->songY_ + viewData_->songOffset_;
  const int left = std::min<int>(clipboard_.x_, viewData_->SongColumn());
  const int right = std::max<int>(clipboard_.x_, viewData_->SongColumn());
  const int top = std::min(anchorY, cursorY);
  const int bottom = std::max(anchorY, cursorY);
  return GUIRect(left, top, right - left + 1, bottom - top + 1);
}

/*******************************************************************************
 fillClipboard:
        fill clipboard with current selection value
******************************************************************************/

void SongView::fillClipboardData() {

  // Clear current selection data

  clipboard_.data_ = clipboard_.storage_;

  // Prepare selection related information

  GUIRect selRect = getSelectionRect();

  // Set current selection  data

  // the selection rect already is inclusive (width/height are counts)
  clipboard_.column_ = selRect.Left();
  clipboard_.width_ = selRect.Width();
  clipboard_.height_ = selRect.Height();

  unsigned char *dst = clipboard_.data_;

  for (int row = selRect.Top(); row < selRect.Bottom(); row++) {
    for (int column = selRect.Left(); column < selRect.Right(); column++) {
      *dst++ = column >= SONG_FLOW_COLUMN ? viewData_->song_->FlowCell(row) : viewData_->song_->Cell(row, column);
    }
  }
}

/*******************************************************************************
 copySelection:
        copy current selection to clipboard
******************************************************************************/

void SongView::copySelection() {

  fillClipboardData();
  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  viewData_->SetSongColumn(saveX_);
  viewData_->songY_ = saveY_;
  viewData_->songOffset_ = saveOffset_;
  isDirty_ = true;
}

/*******************************************************************************
 cutSelection:
        cut current selection to clipboard
******************************************************************************/

void SongView::cutSelection() {

  // first copy the data to clipboard

  fillClipboardData();
  GUIRect selRect = getSelectionRect();

  // now move all rows up for cut

  // everything below moves up
  Song *song = viewData_->song_;
  SongRow *rows = selRect.Left() < SONG_FLOW_COLUMN ? song->EditRows(selRect.Top(), SONG_ROW_COUNT - 1) : nullptr;
  uint8_t *flow =
      selRect.Right() > SONG_FLOW_COLUMN ? song->EditFlowRows(selRect.Top(), selRect.Bottom() - 1) : nullptr;

  for (int column = selRect.Left(); column < selRect.Right(); column++) {
    // the flow cells go back to the default table where they are, nothing moves up
    if (column == SONG_FLOW_COLUMN) {
      for (int row = selRect.Top(); row < selRect.Bottom(); row++) {
        flow[row] = FLOW_TABLE_START;
      }
      continue;
    }
    for (int row = selRect.Top(); row < SONG_ROW_COUNT; row++) {
      const int below = row + selRect.Height();
      songCell(rows, flow, column, row) =
          below < SONG_ROW_COUNT ? songCell(rows, flow, column, below) : EMPTY_SONG_VALUE;
    }
  }

  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  viewData_->SetSongColumn(saveX_);
  viewData_->songY_ = saveY_;
  viewData_->songOffset_ = saveOffset_;

  isDirty_ = true;
}

/*******************************************************************************
 pasteSelection:
        paste clipboard content to song
******************************************************************************/

void SongView::pasteClipboard() {

  if (!clipboard_.data_)
    return;

  // the flow track holds tables, the channels hold chains: a copy goes back to the same kind of column
  const bool hasFlow = clipboard_.column_ + clipboard_.width_ > SONG_FLOW_COLUMN;
  if (hasFlow != viewData_->songFlow_) {
    ToastView::GetInstance()->Show(hasFlow ? "Tables only paste on flow." : "Chains can't paste on flow.", &ttError,
                                   ToastDuration::quick);
    return;
  }

  // Check we're not out of scope

  // a copy with the flow track goes back with its flow column on the flow track (its channels left of it), a copy of
  // channels starts at the cursor and is cut at the last channel
  const int column = hasFlow ? SONG_FLOW_COLUMN + 1 - clipboard_.width_ : viewData_->SongColumn();
  const int width = hasFlow ? clipboard_.width_ : std::min(clipboard_.width_, SONG_CHANNEL_COUNT - column);
  int height = clipboard_.height_;
  Song *song = viewData_->song_;
  const int insertRow = viewData_->songY_ + viewData_->songOffset_;
  const bool fits = insertRow + height <= SONG_ROW_COUNT;
  if (!fits) {
    height = SONG_ROW_COUNT - insertRow;
  }

  const int lastRow = fits ? SONG_ROW_COUNT - 1 : insertRow + height - 1;
  SongRow *rows = column < SONG_FLOW_COLUMN ? song->EditRows(insertRow, lastRow) : nullptr;
  uint8_t *flow = hasFlow ? song->EditFlowRows(insertRow, lastRow) : nullptr;

  for (int i = 0; i < width; i++) {
    // Move down from insert point
    if (fits) {
      for (int row = SONG_ROW_COUNT - 1; row >= insertRow + height; row--) {
        songCell(rows, flow, column + i, row) = songCell(rows, flow, column + i, row - height);
      }
    }

    for (int j = 0; j < height; j++) {
      songCell(rows, flow, column + i, insertRow + j) = clipboard_.data_[j * clipboard_.width_ + i];
    }
  }

  updateCursor(0, height);
}

void SongView::unMuteAll() {

  UIController *controller = UIController::GetInstance();
  controller->UnMuteAll();
}

bool SongView::cursorChannels(int &from, int &to) {
  from = viewData_->SongColumn();
  to = from;
  if (clipboard_.active_) {
    GUIRect r = getSelectionRect();
    from = r.Left();
    to = r.Right() - 1;
  }
  to = std::min(to, SONG_CHANNEL_COUNT - 1);
  return from <= to;
}

void SongView::toggleMute() {

  int from;
  int to;
  if (cursorChannels(from, to)) {
    UIController::GetInstance()->BeginMute(from, to);
  }
}

void SongView::switchSoloMode() {

  int from;
  int to;
  if (cursorChannels(from, to)) {
    UIController::GetInstance()->BeginSolo(from, to);
    isDirty_ = true;
  }
}

void SongView::onStart() {
  Player *player = Player::GetInstance();
  int from;
  int to;
  // song mode plays all the channels from the cursor row, live mode queues the channels of the cursor
  if (!cursorChannels(from, to)) {
    if (player->GetSequencerMode() == SM_LIVE) {
      return;
    }
    to = from;
  }
  player->OnSongStartButton(from, to, false, false);
}

void SongView::startCurrentRow() {
  Player *player = Player::GetInstance();
  player->SetSequencerMode(SM_LIVE);
  // the title and the flow track show the mode
  isDirty_ = true;
  player->OnSongStartButton(0, 7, false, false);
}

void SongView::startImmediate() {
  if (viewData_->songFlow_) {
    return;
  }
  Player *player = Player::GetInstance();

  unsigned char from = viewData_->songX_;
  unsigned char to = from;
  player->OnSongStartButton(from, to, false, true);
}

void SongView::onStop() {
  Player *player = Player::GetInstance();
  int from;
  int to;
  if (!cursorChannels(from, to)) {
    if (player->GetSequencerMode() == SM_LIVE) {
      return;
    }
    to = from;
  }
  player->OnSongStartButton(from, to, true, false);
}

void SongView::jumpToNextSection(int direction) {

  // the value of the cursor column in a row
  const int column = viewData_->SongColumn();
  const Song *song = viewData_->song_;
  auto value = [song, column](int row) {
    return column >= SONG_FLOW_COLUMN ? song->FlowCell(row) : song->Cell(row, column);
  };
  // the gaps between the sections: empty chains, on the flow track the default table
  const unsigned char gap = column >= SONG_FLOW_COLUMN ? FLOW_TABLE_START : EMPTY_SONG_VALUE;

  int current = viewData_->songY_ + viewData_->songOffset_;
  bool foundGap = false;
  for (int i = 0; i < SONG_ROW_COUNT; i++) {
    if (foundGap && (value(current) != gap)) {
      break;
    } else {
      if (value(current) == gap) {
        foundGap = true;
      }
    }
    current += direction;
    if (current < 0) {
      current += SONG_ROW_COUNT;
    }
    if (current >= SONG_ROW_COUNT) {
      current -= SONG_ROW_COUNT;
    }
  }
  // If we go backwards, we stil have to go to the beginning of the block

  if (direction < 0) {
    while (current > 0) {
      if (value(current) == gap) {
        current++;
        break;
      };
      current--;
    };
  }

  // Update viewdata position from current

  if ((current - viewData_->songOffset_ > 0x17) || (current - viewData_->songOffset_ < 0)) {
    viewData_->songOffset_ = current - 4;
    if (viewData_->songOffset_ < 0) {
      viewData_->songOffset_ = 0;
    }
  }
  viewData_->songY_ = current - viewData_->songOffset_;
  isDirty_ = true;
}

/*******************************************************************************
 ButtonDown / ButtonUp:
        process button events coming from the main
        application window
******************************************************************************/

void SongView::beginSelection() {
  if (clipboard_.active_) {
    return;
  }
  clipboard_.active_ = true;
  clipboard_.x_ = viewData_->SongColumn();
  clipboard_.y_ = viewData_->songY_;
  clipboard_.offset_ = viewData_->songOffset_;
  saveX_ = clipboard_.x_;
  saveY_ = clipboard_.y_;
  saveOffset_ = clipboard_.offset_;
}

void SongView::ButtonUp(ButtonMask button, ButtonMask mask) {
  // mask is what remains held after the release

  // Cloning needs ALT (ENTER while ALT is held), so there is nothing to clone once ALT is let go: the selection
  // starts here instead of with the next key press
  if (viewMode_ == VM_CLONE && button == BM_ALT) {
    if (menuUsedUndo_) {
      // the menu was used for undo / redo, nothing to select
      viewMode_ = VM_NORMAL;
    } else {
      viewMode_ = VM_SELECTION;
      beginSelection();
    }
    isDirty_ = true;
  }
}

bool SongView::NavigationDown(ButtonMask direction) {
  switch (direction) {
    case BM_RIGHT:
      if (viewData_->songFlow_) {
        enterFlowTableUnderCursor();
      } else {
        enterChainUnderCursor();
      }
      return true;
    case BM_UP:
      switchTo(VT_PROJECT, vtRevealFromTop);
      return true;
    case BM_DOWN:
      switchTo(VT_MIXER, vtRevealFromBottom);
      return true;
    case BM_LEFT:
      toggleLoopState();
      return true;
    default:
      break;
  }
  return false;
}

void SongView::ButtonDown(ButtonMask newButton, ButtonMask mask) {

  if (viewMode_ == VM_NEW) {
    if (IsChord(newButton, mask, BM_ENTER) && viewData_->songFlow_) {
      const int table = TableHolder::GetInstance()->GetNext(FLOW_TABLE_START);
      if (table != NO_MORE_TABLE) {
        setChain((unsigned char)table);
      }
      viewMode_ = VM_NORMAL;
      return;
    }
    if (IsChord(newButton, mask, BM_ENTER)) {
      uint16_t next = viewData_->song_->chain_.GetNext();
      if (next != NO_MORE_CHAIN) {
        setChain((unsigned char)next);
        isDirty_ = true;
      }
      viewMode_ = VM_NORMAL;
      return;
    }
  }

  if (viewMode_ == VM_CLONE) {
    if (newButton == BM_ENTER && (mask & BM_ALT)) {
      clonePosition();
      viewMode_ = VM_NORMAL;
      return;
    } else {
      viewMode_ = VM_SELECTION;
    }
  };

  if (clipboard_.active_) {
    viewMode_ = VM_SELECTION;
  };
  // Process selection related keys

  if (viewMode_ == VM_SELECTION) {
    beginSelection();
    processSelectionButtonMask(newButton, mask);
  } else {

    // Switch back to normal mode

    viewMode_ = VM_NORMAL;
    processNormalButtonMask(newButton, mask);
  }
}

/*******************************************************************************
 navigateToChain / navigate helpers shared by normal and selection mode
******************************************************************************/

void SongView::switchTo(ViewType vt, ViewTransition transition) {
  ViewEventData ved = {vt, transition};
  ViewEvent ve(vetSwitchView, &ved);
  SetChanged();
  NotifyObservers(&ve);
}

void SongView::enterChainUnderCursor() {
  const unsigned char *data = viewData_->GetCurrentSongPointer();
  if (*data != EMPTY_SONG_VALUE) {
    ViewEventData ved = {VT_CHAIN, vtRevealFromRight};
    ViewEvent ve(vetSwitchView, &ved);
    viewData_->currentChain_ = *data;
    SetChanged();
    NotifyObservers(&ve);
  } else {
    ToastView::GetInstance()->Show("No chain selected to jump to.", &ttError, ToastDuration::quick);
  }
}

void SongView::enterFlowTableUnderCursor() {
  // a flow cell always has a table
  viewData_->currentFlowTable_ = *viewData_->GetCurrentFlowPointer();
  switchTo(VT_TABLE_FLOW, vtRevealFromRight);
}

/*******************************************************************************
 processNormalButtonMask:
        process button mask in the case there is no
        selection active
******************************************************************************/

void SongView::processNormalButtonMask(ButtonMask newButton, ButtonMask mask) {

  // EDIT chords
  if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    viewMode_ = VM_CLONE;
    return;
  }
  if (IsPair(newButton, mask, BM_EDIT, BM_NAV)) {
    toggleMute();
    return;
  }
  if (mask == BM_EDIT) {
    Player *player = Player::GetInstance();
    switch (newButton) {
      case BM_DOWN:
        updateSongOffset(View::songRowCount_);
        break;
      case BM_UP:
        updateSongOffset(-View::songRowCount_);
        break;
      case BM_LEFT:
      case BM_RIGHT:
        switch (player->GetSequencerMode()) {
          case SM_SONG:
            player->SetSequencerMode(SM_LIVE);
            break;
          case SM_LIVE:
            player->SetSequencerMode(SM_SONG);
            break;
        }
        isDirty_ = true;
        break;
      case BM_PLAY:
        if (player->GetSequencerMode() == SM_LIVE) {
          startImmediate();
        }
        break;
      default:
        break;
    }
    return;
  }

  // ENTER chords
  if (mask == BM_ENTER) {
    // ENTER modifier
    switch (newButton) {
      case BM_EDIT:
        cutPosition();
        break;
      case BM_DOWN:
        updateChain(-0x10);
        break;
      case BM_UP:
        updateChain(0x10);
        break;
      case BM_LEFT:
        updateChain(-0x01);
        break;
      case BM_RIGHT:
        updateChain(0x01);
        break;
      default:
        break;
    }
    return;
  }
  if (newButton == BM_ENTER) {
    if (mask == BM_ALT) {
      pasteClipboard();
    } else if (mask == BM_NAV) {
      switchSoloMode();
    } else if (mask == 0) {
      pasteLast();
      viewMode_ = VM_NEW;
    }
    return;
  }

  // NAV chords
  if (IsPair(newButton, mask, BM_NAV, BM_ALT)) {
    unMuteAll();
    return;
  }
  if (mask == BM_NAV) {
    if (newButton == BM_PLAY) {
      onStop();
    }
    return;
  }

  // ALT chords
  if (mask == BM_ALT) {
    switch (newButton) {
      case BM_DOWN:
        jumpToNextSection(1);
        break;
      case BM_UP:
        jumpToNextSection(-1);
        break;
      case BM_PLAY:
        startCurrentRow();
        break;
      case BM_LEFT:
        nudgeTempo(-1);
        break;
      case BM_RIGHT:
        nudgeTempo(1);
        break;
      default:
        break;
    }
    return;
  }

  // No modifier
  if (mask == 0) {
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
        onStart();
        break;
      default:
        break;
    }
  }
}

/*******************************************************************************
 processSelectionButtonMask:
        process button mask in the case there is a
        selection active
******************************************************************************/

void SongView::processSelectionButtonMask(ButtonMask newButton, ButtonMask mask) {

  if (IsPair(newButton, mask, BM_EDIT, BM_NAV)) {
    toggleMute();
  } else if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    extendSelection();
  } else if ((newButton & BM_DIRECTIONAL) && mask == (BM_ENTER | BM_EDIT)) {
    // ENTER + EDIT + arrows nudge the selection
    nudgeSelection(newButton == BM_RIGHT  ? +1
                   : newButton == BM_LEFT ? -1
                                          : 0,
                   newButton == BM_DOWN ? +1
                   : newButton == BM_UP ? -1
                                        : 0);
  } else if (IsChord(newButton, mask, BM_EDIT)) {
    copySelection();
  } else if (IsChord(newButton, mask, BM_ENTER, BM_ALT)) {
    cutSelection();
  } else if (IsChord(newButton, mask, BM_ENTER, BM_NAV)) {
    switchSoloMode();
  } else if (IsPair(newButton, mask, BM_NAV, BM_ALT)) {
    unMuteAll();
  } else if (mask == BM_NAV) {
    if (newButton == BM_PLAY) {
      onStop();
    }
  } else if (mask == 0) {
    // No modifier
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
        onStart();
        break;
      default:
        break;
    }
  }
}

/*******************************************************************************
 Redraw:
        redraw completely the song view
******************************************************************************/

void SongView::DrawView() {
  Clear();

  // Prepare selection related information
  GUIRect selRect;
  if (clipboard_.active_) {
    selRect = getSelectionRect();
  }

  // Draw title

  Player *player = Player::GetInstance();
  drawTitleText();

  // Compute song grid location

  GUIPoint anchor = GetAnchor();

  // Draw section header

  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::bg);
  DrawString(CHANNEL_X, anchor.y_ - 1, "T1 T2 T3 T4 T5 T6 T7 T8 Fl");

  // Display row numbers
  drawRowNumbers(ROW_NUMBER_X, anchor.y_, viewData_->songOffset_, 16);

  char row[3];
  GUIPoint pos = anchor;

  const unsigned char *data = viewData_->song_->Row(viewData_->songOffset_).chains;

  int16_t dx = 3;
  int16_t dy = 1;

  for (int j = 0; j < View::songRowCount_; j++) {
    char p = j + viewData_->songOffset_;
    bool isAlt = (p % ALT_ROW_NUMBER == 0);

    pos.x_ = CHANNEL_X;

    // the last column is the flow track
    for (int i = 0; i <= SONG_FLOW_COLUMN; i++) {
      bool highlighted;
      bool nextHighlighted = false;

      // see if we need to invert current step
      // if there's a selection or we are at cursor position

      if (clipboard_.active_) {
        highlighted = selRect.Contains({i, j + viewData_->songOffset_});
        nextHighlighted = highlighted && selRect.Contains({i + 1, j + viewData_->songOffset_});
      } else {
        highlighted = (i == viewData_->SongColumn() && j == viewData_->songY_);
      }

      // draw current step
      unsigned char d = i == SONG_FLOW_COLUMN ? viewData_->song_->FlowCell(j + viewData_->songOffset_) : *data++;
      // last possible value gets special color to be more visible (typically this is the empty placeholder),
      // chains without content have their own colors: none for chains without phrases, the other for chains that
      // only have empty phrases
      SetBackgroundColor(Theme::View::bg);
      Color color = Theme::Song::fg(isAlt);
      if (i == SONG_FLOW_COLUMN) {
        // the flow track does not play in live mode, it is grayed out like a preview. Otherwise a table without
        // commands is shown like a chain without phrases
        if (player->GetSequencerMode() == SM_LIVE) {
          color = Theme::Song::preview(isAlt);
        } else if (d != EMPTY_SONG_VALUE && TableHolder::GetInstance()->GetTable(d).IsEmpty()) {
          color = Theme::View::empty(true);
        }
      } else if (d != EMPTY_SONG_VALUE) {
        switch (viewData_->song_->GetChainContent(d)) {
          case ChainContent::NoPhrases:
            color = Theme::View::empty(true);
            break;
          case ChainContent::OnlyEmptyPhrases:
            color = Theme::View::empty(false);
            break;
          case ChainContent::HasContent:
            break;
        }
      }
      SetColor(color);

      if (highlighted) {
        SwapColors();
      }

      // the focus follows the cursor, also while selecting
      if (i == viewData_->SongColumn() && j == viewData_->songY_) {
        focusRect_ = GUIRect(pos.x_, pos.y_, 2, 1);
      }

      if (d == 0xFF) {
        DrawString(pos.x_, pos.y_, "--");
      } else {
        byteToHexString(d, row);
        DrawString(pos.x_, pos.y_, row);
      }

      // highlight spacing also highlit if possible

      if (!(highlighted && nextHighlighted)) {
        SetBackgroundColor(Theme::View::bg);
      }

      DrawChar(pos.x_ + 2, pos.y_, ' ');

      // Next step

      pos.x_ += dx;
    }
    pos.y_ += dy;
  }

  SetColor(Theme::View::fg);

  drawMap();

  // context help trumps everything else in the info area: the notes and the
  // CPU load are less important than knowing what the buttons do right now
  if (!drawContextLegendInfoArea()) {
    infoAreaMode_ = InfoAreaDrawMode::Notes;
    drawSongNotes();
    drawRenderLoad(true);
  }

  if (player->IsRunning()) {
    OnPlayerUpdate(PET_UPDATE);
  }

  DrawLoopMarker();

  chainPreview_ = wantsChainPreview();
  if (chainPreview_) {
    drawChainPreview();
  }

  needsPlayTimeUpdate_ = true;
  needsUIUpdate_ = true;
  AnimationUpdate();
}

bool SongView::wantsChainPreview() const {
  return (heldButtons_ & BM_ALT) && !viewData_->songFlow_ &&
         viewData_->song_->Cell(viewData_->songY_ + viewData_->songOffset_, viewData_->songX_) != EMPTY_SONG_VALUE;
}

// the phrases of the chain under the cursor, over the column right of it (the flow track right of the last channel)
void SongView::drawChainPreview() {
  const unsigned char chain = viewData_->song_->Cell(viewData_->songY_ + viewData_->songOffset_, viewData_->songX_);
  const int x = CHANNEL_X + 3 * (viewData_->songX_ + 1);
  const GUIPoint anchor = GetAnchor();
  char buffer[3];

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::Song::preview(false));

  for (int i = 0; i < PHRASES_PER_CHAIN; i++) {
    SetColor(Theme::Song::preview((i % ALT_ROW_NUMBER) == 0));
    const unsigned char phrase = viewData_->song_->chain_.Step(chain, i).phrase;
    if (phrase == EMPTY_CHAIN_VALUE) {
      DrawString(x, anchor.y_ + i, "--");
    } else {
      byteToHexString(phrase, buffer);
      buffer[2] = 0;
      DrawString(x, anchor.y_ + i, buffer);
    }
  }

  drawChainPreviewBracket();
}

// a line down the column between the chain and the preview, with corners to the preview one row above the first and
// one row below the last phrase and a branch to the chain in the row of the cursor:
//   ┌     (header row)
//   │ 00
// 00┤ 01
//   │ ..
//   │ 0F
//   └     (row below the grid)
// The column is the play position of the next channel as well, it is drawn again after the positions.
void SongView::drawChainPreviewBracket() {
  const int x = CHANNEL_X + 3 * viewData_->songX_ + 2;
  const int y = GetAnchor().y_;
  const int cursor = viewData_->songY_;

  bool isAlt = (cursor % ALT_ROW_NUMBER == 0);
  SetColor(Theme::Song::fg(isAlt));
  SetBackgroundColor(Theme::View::bg);

  DrawString(x, y - 1,
             char_border_single_topLeft_s char_border_single_horizontal_s char_border_single_horizontal_s
                 char_border_single_topRight_s);
  DrawString(x, y + PHRASES_PER_CHAIN,
             char_border_single_bottomLeft_s char_border_single_horizontal_s char_border_single_horizontal_s
                 char_border_single_bottomRight_s);

  for (int i = 0; i < PHRASES_PER_CHAIN; i++) {
    char c = CHAR(char_border_single_vertical_s);
    if (i == cursor) {
      c = CHAR(char_border_single_verticalLeft_s);
    }
    DrawChar(x, y + i, c);
    DrawChar(x + 3, y + i, CHAR(char_border_single_vertical_s));
  }
}

// The notes of the channels, under their columns
void SongView::drawSongNotes() {
  // on the flow track no channel is highlighted
  drawNotes(CHANNEL_X, viewData_->songFlow_ ? SONG_CHANNEL_COUNT : viewData_->songX_);
}

ContextLegend SongView::currentContextLegend() const {
  if (UIController::GetInstance()->IsMuteSoloHeld()) {
    return ContextLegend::SoloMute;
  }
  if (viewMode_ == VM_CLONE) {
    return ContextLegend::SongClone;
  }
  if (viewMode_ == VM_SELECTION || clipboard_.active_) {
    return ContextLegend::SongSelection;
  }
  if (loopState_ == lsSelecting) {
    return ContextLegend::SongLoop;
  }
  // a single button that is down (not an arrow): the chords that can follow. The flow track holds tables, not chains
  const bool flow = viewData_->songFlow_;
  switch (chordHintButtons()) {
    case BM_ALT:
      return ContextLegend::SongChordsAlt;
    case BM_NAV:
      return flow ? ContextLegend::SongFlowChordsNav : ContextLegend::SongChordsNav;
    case BM_EDIT:
      return ContextLegend::SongChordsEdit;
    case BM_ENTER:
      return flow ? ContextLegend::SongFlowChordsEnter : ContextLegend::SongChordsEnter;
    default:
      break;
  }
  return ContextLegend::None;
}

void SongView::DrawLoopMarker() {
  // no loop marker when idle
  if (loopState_ == lsIdle) {
    return;
  }

  int b = (loopState_ == lsSelecting) ? (viewData_->songY_ + viewData_->songOffset_) : loopB_;
  int a = loopA_;

  int visibleStart = std::min(a, b) - viewData_->songOffset_;
  int visibleEnd = std::max(a, b) - viewData_->songOffset_ + 1;

  GUIPoint pos = GetAnchor();

  SetBackgroundColor(Theme::View::bg);
  SetColor(loopState_ == lsSelecting ? Theme::View::Button::bg(true) : Theme::View::fg);

  for (int y = std::max(0, visibleStart); y < std::min(visibleEnd, 16); y++) {
    char c = CHAR(char_border_single_vertical_s);

    if (y == visibleStart) {
      c = CHAR(char_border_single_topLeft_s);
    } else if (y == visibleEnd - 1) {
      c = CHAR(char_border_single_bottomLeft_s);
    }
    if (visibleStart == visibleEnd - 1) {
      c = CHAR(char_border_single_rightBracket_s);
    }

    DrawChar(LOOP_MARKER_X, pos.y_ + y, c);
  }

  if (visibleStart > 15) {
    DrawChar(LOOP_MARKER_X, pos.y_ + 15, CHAR(char_indicator_down_s));
  } else if (visibleEnd <= 0) {
    DrawChar(LOOP_MARKER_X, pos.y_, CHAR(char_indicator_up_s));
  }
}

/*******************************************************************************
 OnPlayterUpdate:
        Called when positions in player change. Should
        provide visual feedback of currently played
        position
******************************************************************************/

void SongView::OnPlayerUpdate(PlayerEventType eventType, unsigned int tick) {
  // Since this can be called from core1 via the Observer pattern,
  // we need to ensure we don't call any drawing functions directly
  // Instead of drawing directly, we'll just update our state and let
  // AnimationUpdate handle the actual drawing
  SyncMaster *sync = SyncMaster::GetInstance();
  if ((eventType == PET_UPDATE) && (!sync->MajorSlice()))
    return;

  // Set the consolidated flag for UI updates
  needsUIUpdate_ = true;

  // Only set the play time update flag when not stopping
  if (eventType != PET_STOP) {
    needsPlayTimeUpdate_ = true;
  }

  // Create a memory barrier to ensure changes are visible across cores
  createMemoryBarrier();
}

// Shows how close the audio render (core1) is to missing a buffer, in the
// bottom right corner while playing. On the device the load of core 0 (the UI)
// is shown above it in light gray. Redrawn only when a shown value changes.
void SongView::drawRenderLoad(bool force) {
  constexpr int width = 3; // "72%"
  constexpr int x = SCREEN_WIDTH - width;
  constexpr int y = SCREEN_HEIGHT - 1;

  uint32_t load = 0;

  if (Player::GetInstance()->IsRunning()) {
    load = MixerService::GetInstance()->GetRenderLoad();
  }

#ifdef CORE0_LOAD_METER
  const uint32_t uiLoad = Core0Load::Percent();
  if (!force && load == lastRenderLoad_ && uiLoad == lastUiLoad_) {
    return;
  }
  lastUiLoad_ = uiLoad;
#else
  if (!force && load == lastRenderLoad_) {
    return;
  }
#endif

  lastRenderLoad_ = load;

  SetBackgroundColor(Theme::View::bg);

  if (load >= RENDER_LOAD_CRITICAL) {
    SetColor(Theme::View::error);
  } else if (load >= RENDER_LOAD_CRITICAL) {
    SetColor(Theme::View::warning);
  } else {
    SetColor(Theme::View::fg);
  }

  char buffer[width + 1];
  npf_snprintf(buffer, sizeof(buffer), load > 99 ? "%3d" : "%2d%%", load);

#ifdef CORE0_LOAD_METER
  // CPU, then core 0 (UI), then core 1 (audio)
  DrawString(x, y - 2, "CPU");
  DrawString(x, y, buffer);

  char uiBuffer[width + 1];
  npf_snprintf(uiBuffer, sizeof(uiBuffer), "%2d%%", static_cast<int>(uiLoad));
  SetColor(Theme::View::uiLoad);
  DrawString(x, y - 1, uiBuffer);
#else
  DrawString(x, y - 1, "CPU");
  DrawString(x, y, buffer);
#endif
}

void SongView::AnimationUpdate() {
  // First call the parent class implementation to draw the battery gauge
  ScreenView::AnimationUpdate();

  // Get player instance safely
  Player *player = Player::GetInstance();
  // Only process updates if we're fully initialized
  if (!viewData_ || !player) {
    return;
  }

  // Handle any pending updates from OnPlayerUpdate
  // This ensures all UI drawing happens on the "main" thread (core0)

  // ALT went down or up (or the cursor left the chain): the preview comes or goes with the next redraw
  if (wantsChainPreview() != chainPreview_) {
    isDirty_ = true;
  }

  // the loop marker shares a column with the meter
  DrawLoopMarker();
  drawTitleVuMeter(player);
  drawTitleCPUMeter();
  if (infoAreaMode_ == InfoAreaDrawMode::Notes) {
    drawRenderLoad(false);
  }

  SetBackgroundColor(Theme::View::Title::bg);
  SetColor(Theme::View::Title::fg);
  char c = (loopState_ == lsLooping) ? CHAR(char_symbol_loop_s) : CHAR(char_symbol_noloop_s);
  DrawChar(INDICATOR_LOOP_MODE_X, 0, c);

  // Use the consolidated flag for all UI updates
  if (needsUIUpdate_) {
    if (infoAreaMode_ == InfoAreaDrawMode::Notes) {
      drawSongNotes();
    }

    // Only handle play time updates if needed
    GUIPoint timePos = {INDICATOR_PLAY_TIME_X, 0};

    SetColor(Theme::View::Title::fg);
    SetBackgroundColor(Theme::View::Title::bg);

    if (needsPlayTimeUpdate_ && Player::GetInstance()->IsRunning()) {
      drawPlayTime(player, timePos);
      needsPlayTimeUpdate_ = false;
    } else {
      DrawString(timePos.x_, timePos.y_, "00:00");
    }

    // Handle position updates
    GUIPoint anchor = GetAnchor();
    GUIPoint pos = anchor;
    pos.x_ = CHANNEL_X - 1;

    SetBackgroundColor(Theme::View::bg);

    // Loop on all channels
    for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
      // Clear all current positions
      int y = lastPlayedPosition_[i] - viewData_->songOffset_;
      if (y >= 0 && y < View::songRowCount_) {
        pos.y_ = anchor.y_ + y;
        DrawChar(pos.x_, pos.y_, ' ', fRegular, true);
      }

      // Clear all last queued positions
      y = lastQueuedPosition_[i] - viewData_->songOffset_;
      if (y >= 0 && y < View::songRowCount_) {
        pos.y_ = anchor.y_ + y;
        DrawChar(pos.x_, pos.y_, ' ', fRegular, true);
      }

      // For each playing position, draw current location
      if (player->IsChannelPlaying(i)) {
        if (viewData_->currentPlayChain_[i] != 0xFF) {
          int y = viewData_->songPlayPos_[i] - viewData_->songOffset_;
          if (y >= 0 && y < View::songRowCount_ && viewData_->playMode_ != PM_AUDITION) {
            pos.y_ = anchor.y_ + y;
            SetBackgroundColor(Theme::View::bg);
            if (!player->IsChannelMuted(i)) {
              SetColor(Theme::Song::Playback::active);
              DrawString(pos.x_, pos.y_, char_indicator_position_s);
            } else {
              SetColor(Theme::Song::Playback::muted);
              DrawString(pos.x_, pos.y_, char_indicator_positionMuted_s);
            }
            lastPlayedPosition_[i] = viewData_->songPlayPos_[i];
          }
        }
      }

      // If in live mode, update queued position
      if (player->GetSequencerMode() == SM_LIVE) {
        if (player->GetQueueingMode(i) != QM_NONE) {
          int y = player->GetQueuePosition(i) - viewData_->songOffset_;
          if (y >= 0 && y < View::songRowCount_) {
            pos.y_ = anchor.y_ + y;
            const char *indicator = player->GetLiveIndicator(i);
            SetColor(Theme::Song::Playback::active);
            DrawString(pos.x_, pos.y_, indicator);
            lastQueuedPosition_[i] = player->GetQueuePosition(i);
          }
        }
      }
      pos.x_ += 3;
    }

    // play position of the flow track, pos is in the column left of it now
    int y = lastFlowPosition_ - viewData_->songOffset_;
    if (lastFlowPosition_ >= 0 && y >= 0 && y < View::songRowCount_) {
      pos.y_ = anchor.y_ + y;
      SetBackgroundColor(Theme::View::bg);
      DrawChar(pos.x_, pos.y_, ' ', fRegular, true);
    }
    lastFlowPosition_ = -1;

    const int flowRow = viewData_->flowPlayRow_; // written by core1
    y = flowRow - viewData_->songOffset_;
    if (player->IsRunning() && flowRow >= 0 && y >= 0 && y < View::songRowCount_) {
      pos.y_ = anchor.y_ + y;
      SetBackgroundColor(Theme::View::bg);
      SetColor(Theme::Song::Playback::active);
      DrawString(pos.x_, pos.y_, char_indicator_position_s);
      lastFlowPosition_ = flowRow;
    }

    // the positions share a column with the bracket of the chain preview
    if (chainPreview_) {
      drawChainPreviewBracket();
    }

    // Create a memory barrier to ensure proper synchronization between cores
    createMemoryBarrier();

    // Reset the consolidated flag
    needsUIUpdate_ = false;
  }

  // Flush the window to ensure changes are displayed
}

void SongView::nudgeTempo(int direction) {
  ApplicationCommandDispatcher *dispatcher = ApplicationCommandDispatcher::GetInstance();
  switch (direction) {
    case -1:
      dispatcher->OnNudgeDown();
      break;
    case 1:
      dispatcher->OnNudgeUp();
      break;
  }
}

void SongView::toggleLoopState() {
  switch (loopState_) {
    case lsIdle:
      // lock in first position, have second loop point follow the cursor
      loopA_ = viewData_->songY_ + viewData_->songOffset_;
      loopB_ = loopA_;
      loopState_ = lsSelecting;
      break;

    case lsSelecting:
      // loop is fully selected
      loopB_ = viewData_->songY_ + viewData_->songOffset_;
      Player::GetInstance()->SetLoopPoints(loopA_, loopB_);
      viewData_->song_->SetLoop(loopA_, loopB_);
      loopState_ = lsLooping;
      break;

    case lsLooping:
      // end looping
      Player::GetInstance()->SetLoopPoints(NO_LOOP, NO_LOOP);
      viewData_->song_->ClearLoop();
      loopState_ = lsIdle;
  }

  SetDirty(true);
}

// the menu that ALT + EDIT opened stays open (the clone action is still there) while ALT is held
void SongView::AfterUndoRedo() {
  View::AfterUndoRedo();
  if (menuOpen_) {
    viewMode_ = VM_CLONE;
  }
}
