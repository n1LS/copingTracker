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

#include "TableView.h"
#include "Application/AppWindow.h"
#include "Application/Instruments/CommandList.h"
#include "Application/Player/TablePlayback.h"
#include "Application/Utils/ContextLegend.generated.h"
#include "Application/Utils/char.h"
#include "Application/Views/CommandView.h"
#include "Application/Views/SampleEditorView.h"
#include "ViewData.h"
#include <nanoprintf.h>

namespace {

// what a cursor column holds, per command group (see TableColumn)
enum ColumnKind { kindFlag, kindCmd, kindValue };

inline int columnGroup(int col) {
  return col / COLUMNS_PER_GROUP;
}

inline ColumnKind columnKind(int col) {
  return static_cast<ColumnKind>(col % COLUMNS_PER_GROUP);
}

// the command byte (command and flow flag) / parameter of a command group of a step
inline uint8_t &cmdByte(TableStep &step, int group) {
  switch (group) {
    case 0:
      return step.cmd1;
    case 1:
      return step.cmd2;
    default:
      return step.cmd3;
  }
}

inline uint16_t &paramRef(TableStep &step, int group) {
  switch (group) {
    case 0:
      return step.param1;
    case 1:
      return step.param2;
    default:
      return step.param3;
  }
}

// replaces the command, the flow flag stays as it is
inline void setCommand(TableStep &step, int group, uint8_t command) {
  uint8_t &byte = cmdByte(step, group);
  byte = (byte & TABLE_CMD_AFTER) | (command & TABLE_CMD_MASK);
}

// screen width of a command group: command, value and a space, in flow mode the flag in front of them
inline int groupWidth(bool flow) {
  return flow ? 9 : 8;
}

// x of a cursor column, relative to the anchor
inline int columnOffset(int col, bool flow) {
  const int flagWidth = flow ? 1 : 0;
  const int x = columnGroup(col) * groupWidth(flow);
  switch (columnKind(col)) {
    case kindFlag:
      return x;
    case kindCmd:
      return x + flagWidth;
    default:
      return x + flagWidth + 3;
  }
}

} // namespace

// static callback handlers

static void SetCommandCallback(View &v, ModalView &dialog) {
  TableView &view = (TableView &)v;
  view.setCurrentlySelectedCommand(Token::enum_type(dialog.GetReturnCode()));
}

void TableView::setCurrentlySelectedCommand(Token command) {
  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
  if (columnKind(col_) != kindCmd) {
    return;
  }

  setCommand(table.EditStep(row_), columnGroup(col_), command.raw());

  lastCmd_ = command.raw();
  SetDirty(true);
}

// constructor
TableView::TableView(GUIWindow &w, ViewData *viewData)
    : ScreenView(w, viewData), cmdEdit_(Token::ActionEdit, 0), cmdEditPos_(0, 10),
      cmdEditField_(cmdEditPos_, cmdEdit_, 4, "%4.4X", 0, 0xFFFF, 16, true) {
  row_ = 0;
  col_ = colCmd1;

  lastVol_ = 0;
  lastTick_ = 0;
  lastTsp_ = 0;
  lastCmd_ = Token::InstrumentCommandNone;
  lastParam_ = 0;

  clipboard_.active_ = false;
  clipboard_.width_ = 0;
  clipboard_.height_ = 0;
}

TableView::~TableView() {
}

void TableView::Reset() {
  row_ = 0;
  col_ = colCmd1;
  lastVol_ = 0;
  lastTick_ = 0;
  lastTsp_ = 0;
  lastCmd_ = Token::InstrumentCommandNone;
  lastParam_ = 0;
  cmdEdit_.SetInt(0, false);

  clipboard_.active_ = false;
  clipboard_.width_ = 0;
  clipboard_.height_ = 0;
  clipboard_.col_ = colCmd1;
  clipboard_.row_ = 0;
  for (int i = 0; i < 16; i++) {
    clipboard_.steps_[i] = {};
  }

  saveCol_ = colCmd1;
  saveRow_ = 0;
  needsUIUpdate_ = false;
  needsPlayPositionUpdate_ = false;
  needsNotesUpdate_ = false;
  lastPosition_[0] = 0;
  lastPosition_[1] = 0;
  lastPosition_[2] = 0;
  lastFlowStep_ = -1;
}

bool TableView::isFlowMode() const {
  return viewType_ == VT_TABLE_FLOW;
}

HelpContext TableView::helpContext() const {
  return isFlowMode() ? HelpContext::FlowTable : HelpContext::Table;
}

int TableView::tableIndex() const {
  return isFlowMode() ? viewData_->currentFlowTable_ : viewData_->currentTable_;
}

void TableView::setFlag(bool after) {
  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
  TableStep &step = table.EditStep(row_);
  const int group = columnGroup(col_);
  // "after" takes the commands to the right along, "before" the ones to the left
  if (after) {
    for (int i = group; i < TABLE_COLUMNS; i++) {
      cmdByte(step, i) |= TABLE_CMD_AFTER;
    }
  } else {
    for (int i = 0; i <= group; i++) {
      cmdByte(step, i) &= TABLE_CMD_MASK;
    }
  }
  isDirty_ = true;
}

void TableView::normalizeFlags(int row) {
  if (!isFlowMode()) {
    return;
  }

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
  bool after = false;
  for (int group = 0; group < TABLE_COLUMNS; group++) {
    if (table.isAfter(row, group)) {
      after = true;
    } else if (after) {
      cmdByte(table.EditStep(row), group) |= TABLE_CMD_AFTER;
    }
  }
}

void TableView::OnFocus() {
  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  lastPosition_[0] = lastPosition_[1] = lastPosition_[2] = 0xFF;
  lastFlowStep_ = -1;
  updateCursor(0, 0);
}

void TableView::cutPosition() {
  clipboard_.active_ = true;
  clipboard_.row_ = row_;
  clipboard_.col_ = col_;
  saveRow_ = row_;
  saveCol_ = col_;

  if (columnKind(col_) == kindCmd) {
    col_ += 1; // This way, A+B on note cuts the instruments too and parameters get cut with commands
  }
  cutSelection();
}

GUIRect TableView::getSelectionRect() {
  // anchor and cursor in either order: the origin is the top left most point
  const int left = std::min<int>(clipboard_.col_, col_);
  const int right = std::max<int>(clipboard_.col_, col_);
  const int top = std::min<int>(clipboard_.row_, row_);
  const int bottom = std::max<int>(clipboard_.row_, row_);
  return GUIRect(left, top, right - left + 1, bottom - top + 1);
}

void TableView::fillClipboardData() {

  // Get Current normalized selection rect

  GUIRect selRect = getSelectionRect();

  // Get size & store in clipboard

  clipboard_.width_ = selRect.Width();
  clipboard_.height_ = selRect.Height();
  clipboard_.row_ = selRect.Top();
  clipboard_.col_ = selRect.Left();

  // Copy the data

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());

  for (int i = 0; i < clipboard_.height_; i++) {
    clipboard_.steps_[i] = table.Step(clipboard_.row_ + i);
  }
  updateCursor(0, 0);
}

void TableView::nudgeSelection(int delta) {
  const GUIRect r = getSelectionRect();
  const int left = r.Left();
  const int right = r.Left() + r.Width() - 1;
  const int top = r.Top();
  const int bottom = r.Top() + r.Height() - 1;

  // the first / last row of the table
  if (top + delta < 0 || bottom + delta >= 16) {
    return;
  }

  Table &nudgeTable = TableHolder::GetInstance()->GetTable(tableIndex());
  const TableStep jumped = nudgeTable.Step(delta > 0 ? bottom + 1 : top - 1);

  // only the columns of the selection move
  auto copyColumns = [&](TableStep &target, const TableStep &source) {
    for (int col = left; col <= right; col++) {
      const int group = columnGroup(col);
      TableStep from = source;
      // a flag goes with its command, the whole byte moves
      if (columnKind(col) == kindValue) {
        paramRef(target, group) = paramRef(from, group);
      } else {
        cmdByte(target, group) = cmdByte(from, group);
      }
    }
  };

  if (delta > 0) {
    for (int row = bottom; row >= top; --row) {
      copyColumns(nudgeTable.EditStep(row + 1), nudgeTable.Step(row));
    }
    copyColumns(nudgeTable.EditStep(top), jumped);
  } else {
    for (int row = top; row <= bottom; ++row) {
      copyColumns(nudgeTable.EditStep(row - 1), nudgeTable.Step(row));
    }
    copyColumns(nudgeTable.EditStep(bottom), jumped);
  }

  // the rows of the selection and the one that jumped
  for (int row = std::min(top, top + delta); row <= std::max(bottom, bottom + delta); row++) {
    normalizeFlags(row);
  }

  // the selection, the position it started at (the cursor goes back there after a copy) and the cursor move
  clipboard_.row_ += delta;
  saveRow_ += delta;
  row_ += delta;
  updateCursor(0, 0);
}

void TableView::extendSelection() {
  GUIRect rect = getSelectionRect();
  const int first = isFlowMode() ? colFlag1 : colCmd1;
  if (rect.Left() > first || rect.Right() <= colCmdVal3) {
    if (col_ < clipboard_.col_) {
      col_ = first;
      clipboard_.col_ = colCmdVal3;
    } else {
      col_ = colCmdVal3;
      clipboard_.col_ = first;
    }
    isDirty_ = true;
  } else {
    if (row_ < clipboard_.row_) {
      row_ = 0;
      clipboard_.row_ = 15;
    } else {
      clipboard_.row_ = 0;
      row_ = 15;
    }
    isDirty_ = true;
  }
}

void TableView::copySelection() {

  // Keep up with row,col of selection because
  // fillClipboardData will trash it

  fillClipboardData();

  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  row_ = saveRow_;
  col_ = saveCol_;
  // the editor of the parameter is at the cursor again
  updateCursor(0, 0);

  isDirty_ = true;
}

void TableView::cutSelection() {

  // Keep up with row,col of selection because
  // fillClipboardData will trash it

  fillClipboardData();

  // Loop over selection col, row & clear data inside it

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());

  for (int i = 0; i < clipboard_.width_; i++) {
    for (int j = 0; j < clipboard_.height_; j++) {
      const int row = j + clipboard_.row_;
      const int col = i + clipboard_.col_;
      const int group = columnGroup(col);
      TableStep &step = table.EditStep(row);
      switch (columnKind(col)) {
        case kindFlag:
          // back to "before", the command stays (unless it is selected too). The columns left of it are before as
          // well, as when the flag is set to before
          for (int g = 0; g <= group; g++) {
            cmdByte(step, g) &= TABLE_CMD_MASK;
          }
          break;
        case kindCmd:
          cmdByte(step, group) = Token(Token::InstrumentCommandNone).raw8();
          // its flag went back to before, so did the ones left of it
          if (isFlowMode()) {
            for (int g = 0; g < group; g++) {
              cmdByte(step, g) &= TABLE_CMD_MASK;
            }
          }
          break;
        case kindValue:
          paramRef(step, group) = 0x0000;
          break;
      }
    }
  }
  for (int j = 0; j < clipboard_.height_; j++) {
    normalizeFlags(j + clipboard_.row_);
  }

  // Clear selection, end selection process & reposition cursor

  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  row_ = saveRow_;
  col_ = saveCol_;
  updateCursor(0, 0);
  isDirty_ = true;
}

/*******************************************************************************
 pasteClipboard:
        copies data in the clipboard to the current step
******************************************************************************/

void TableView::pasteClipboard() {

  // Get number of row to paste

  int height = clipboard_.height_;

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());

  for (int i = 0; i < clipboard_.width_; i++) {
    for (int j = 0; j < height; j++) {
      const int row = (j + row_) % 16;
      const int col = i + clipboard_.col_;
      const int group = columnGroup(col);
      TableStep &step = table.EditStep(row);
      // a flag goes with its command, the whole byte is pasted
      if (columnKind(col) == kindValue) {
        paramRef(step, group) = paramRef(clipboard_.steps_[j], group);
      } else {
        cmdByte(step, group) = cmdByte(clipboard_.steps_[j], group);
      }
    }
  }
  for (int j = 0; j < height; j++) {
    normalizeFlags((j + row_) % 16);
  }
  int offset = (row_ + height) % 16 - row_;
  updateCursor(0x00, offset);
  isDirty_ = true;
}

void TableView::updateCursor(int dx, int dy) {
  const bool flow = isFlowMode();
  col_ += dx;
  row_ += dy;

  const int first = flow ? colFlag1 : colCmd1;
  if (col_ > colCmdVal3) {
    col_ = colCmdVal3;
  } else if (col_ < first) {
    col_ = first;
  }
  // the flag columns are only there in flow mode
  if (!flow && columnKind(col_) == kindFlag) {
    col_ += dx < 0 ? -1 : 1;
  }

  if (row_ > 15) {
    row_ = 15;
  } else if (row_ < 0) {
    row_ = 0;
  }

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());

  GUIPoint p = GetAnchor();
  p.x_ += columnOffset(col_, flow);

  const ColumnKind kind = columnKind(col_);
  if (kind == kindValue) {
    const bool hilit = row_ % ALT_ROW_NUMBER == 0;
    const int group = columnGroup(col_);
    GUIPoint fieldPos(p.x_, p.y_ + row_);
    cmdEditField_.SetPosition(fieldPos);
    cmdEditField_.SetFieldConfiguration(group == 0   ? command1Configuration(hilit)
                                        : group == 1 ? command2Configuration(hilit)
                                                     : command3Configuration(hilit));
    cmdEdit_.SetInt(table.getParam(row_, group));
  }

  const int width = kind == kindFlag ? 1 : kind == kindCmd ? 3 : 4;
  focusRect_ = GUIRect(p.x_, row_ + 3, width, 1);

  isDirty_ = true;
}

void TableView::warpToNeighbour(int dir) {

  int &table = isFlowMode() ? viewData_->currentFlowTable_ : viewData_->currentTable_;
  int current = table + dir;

  if (current >= TABLE_COUNT) {
    current -= TABLE_COUNT;
  }
  if (current < 0) {
    current += TABLE_COUNT;
  }
  table = current;
  updateCursor(0, 0);
  isDirty_ = true;
}

// next/previous command for a button: LEFT/RIGHT step through the list,
// UP/DOWN jump to the next/previous command group. The "Table" command is
// not available in a table, so it is skipped in either direction.
static Token stepCommand(Token command, uint16_t button) {
  Token (*step)(Token) = nullptr;
  switch (button) {
    case BM_RIGHT:
      step = CommandList::GetNext;
      break;
    case BM_UP:
      step = CommandList::GetNextAlpha;
      break;
    case BM_LEFT:
      step = CommandList::GetPrev;
      break;
    case BM_DOWN:
      step = CommandList::GetPrevAlpha;
      break;
    default:
      return command;
  }

  command = step(command);
  if (command == Token::InstrumentCommandTable) {
    command = step(command);
  }
  return command;
}

void TableView::updateCursorValue(ButtonMask button) {
  unsigned char *c = 0;
  unsigned char limit = 0;
  bool wrap = false;
  Token *cc;

  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
  const int group = columnGroup(col_);

  switch (columnKind(col_)) {
    case kindFlag:
      // ENTER + RIGHT / UP is "after", ENTER + LEFT / DOWN is "before" (ENTER alone toggles)
      setFlag(button == BM_RIGHT || button == BM_UP);
      break;

    case kindCmd:
      {
        Token command = stepCommand(table.getCmd(row_, group), button);
        setCommand(table.EditStep(row_), group, command.raw8());
        lastCmd_ = command;
        break;
      }

    case kindValue:
      {
        cmdEditField_.ProcessArrow(button);
        Token currentCmd = table.getCmd(row_, group);
        uint16_t paramValue = cmdEdit_.GetInt();
        paramValue = CommandList::RangeLimitCommandParam(currentCmd, paramValue);
        cmdEdit_.SetInt(paramValue);
        paramRef(table.EditStep(row_), group) = paramValue;
        lastParam_ = paramValue;
        break;
      }
  }
  isDirty_ = true;
}

void TableView::pasteLast() {
  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());

  if (columnKind(col_) != kindCmd) {
    return;
  }

  const int group = columnGroup(col_);
  if (table.getCmd(row_, group) == Token::InstrumentCommandNone) {
    setCommand(table.EditStep(row_), group, static_cast<uint8_t>(lastCmd_));
    isDirty_ = true;
  } else {
    lastCmd_ = table.getCmd(row_, group);
  }
}

bool TableView::NavigationDown(ButtonMask direction) {
  if (isFlowMode()) {
    // the flow table is reached from the song view, below it is the register viewer
    if (direction == BM_LEFT) {
      Navigate(VT_SONG, vtRevealFromLeft);
    } else if (direction == BM_DOWN) {
      Navigate(VT_REGISTER, vtRevealFromBottom);
    }
    return true;
  }

  switch (direction) {
    case BM_UP:
      if (viewType_ == VT_TABLE) {
        NavigateToPhrase(vtRevealFromTop);
      } else {
        Navigate(VT_INSTRUMENT, vtRevealFromTop);
      }
      return true;
    case BM_LEFT:
      Navigate(viewType_ == VT_TABLE ? VT_MIXER : VT_TABLE, vtRevealFromLeft);
      return true;
    case BM_RIGHT:
      if (viewType_ == VT_TABLE) {
        Navigate(VT_TABLE2, vtRevealFromRight);
        return true;
      }
      break;
    default:
      break;
  }
  return false;
}

void TableView::beginSelection() {
  if (!clipboard_.active_) {
    clipboard_.active_ = true;
    clipboard_.col_ = col_;
    clipboard_.row_ = row_;
    saveCol_ = col_;
    saveRow_ = row_;
  }
}

void TableView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  // the menu that ALT + EDIT opened: any other button starts the selection (as in the song, chain and phrase view)
  if (viewMode_ == VM_CLONE) {
    viewMode_ = VM_SELECTION;
  }

  if (viewMode_ == VM_SELECTION) {
    beginSelection();
    processSelectionButtonMask(newButton, mask);
  } else {
    processNormalButtonMask(newButton, mask);
  };
}

void TableView::processNormalButtonMask(ButtonMask newButton, ButtonMask mask) {

  Player *player = Player::GetInstance();

  if (IsChord(newButton, mask, BM_ENTER)) {
    // a flag is toggled
    if (columnKind(col_) == kindFlag) {
      const Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
      setFlag(!table.isAfter(row_, columnGroup(col_)));
      return;
    }

    // enter only (check if picker for commands is enabled)
    bool picker = Config::GetInstance()->FindVariable(Token::VarConfigCommandPicker)->GetInt();

    if (picker) {
      if (columnKind(col_) == kindCmd) {
        const Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
        Token command = table.getCmd(row_, columnGroup(col_));

        // use lastCmd if we hit an empty command field
        if (command == Token::InstrumentCommandNone) {
          command = Token::enum_type(lastCmd_);
        }

        // a table can play on any instrument, so no instrument decides which commands are inactive here
        CommandView *cv = CommandView::Create(*this, command, nullptr, helpContext());
        DoModal(cv, ModalViewCallback::create<&SetCommandCallback>());
      }
    }
    pasteLast();
    return;
  }

  if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    // the menu: undo / redo, and any other button starts the selection
    viewMode_ = VM_CLONE;
  } else if (mask == BM_EDIT) {
    switch (newButton) {
      case BM_LEFT:
        warpToNeighbour(-1);
        break;
      case BM_RIGHT:
        warpToNeighbour(+1);
        break;
      case BM_DOWN:
        warpToNeighbour(-16);
        break;
      case BM_UP:
        warpToNeighbour(16);
        break;
      default:
        break;
    }
  } else if (mask == BM_ENTER) {
    // ENTER modifier
    switch (newButton) {
      case BM_EDIT:
        cutPosition();
        break;
      case BM_DOWN:
        updateCursorValue(BM_DOWN);
        break;
      case BM_UP:
        updateCursorValue(BM_UP);
        break;
      case BM_LEFT:
        updateCursorValue(BM_LEFT);
        break;
      case BM_RIGHT:
        updateCursorValue(BM_RIGHT);
        break;
      default:
        break;
    }
  } else if (IsChord(newButton, mask, BM_ENTER, BM_ALT)) {
    pasteClipboard();
  } else if (mask == BM_NAV) {
    // NAV Modifier
    if (newButton == BM_PLAY) {
      player->OnStartButton(PM_PHRASE, viewData_->songX_, true, viewData_->chainRow_);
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
        player->OnStartButton(PM_PHRASE, viewData_->songX_, false, viewData_->chainRow_);
        break;
      default:
        break;
    }
  }
}

void TableView::processSelectionButtonMask(ButtonMask newButton, ButtonMask mask) {

  Player *player = Player::GetInstance();

  if (IsChord(newButton, mask, BM_EDIT)) {
    copySelection();
  } else if (IsPair(newButton, mask, BM_EDIT, BM_ALT)) {
    extendSelection();
  } else if (IsChord(newButton, mask, BM_ENTER, BM_ALT)) {
    cutSelection();
  } else if ((newButton == BM_UP || newButton == BM_DOWN) && mask == (BM_ENTER | BM_EDIT)) {
    // ENTER + EDIT + UP / DOWN nudge the selection
    nudgeSelection(newButton == BM_DOWN ? +1 : -1);
  } else if (mask == BM_NAV) {
    if (newButton == BM_PLAY) {
      player->OnStartButton(PM_PHRASE, viewData_->songX_, true, viewData_->chainRow_);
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
        player->OnStartButton(PM_PHRASE, viewData_->songX_, false, viewData_->chainRow_);
        break;
      default:
        break;
    }
  }
}

void TableView::setTextProps(int col, int row, Color color = Theme::View::fg) {
  bool highlighted = false;

  if (clipboard_.active_) {
    GUIRect selRect = getSelectionRect();
    highlighted = selRect.Contains({col, row});
  } else if ((col_ == col) && (row_ == row)) {
    highlighted = true;
  }

  SetColor(highlighted ? Theme::View::bg : color);
  SetBackgroundColor(highlighted ? color : Theme::View::bg);
}

ContextLegend TableView::currentContextLegend() const {
  if (viewMode_ == VM_CLONE) {
    return ContextLegend::TableMenu;
  }
  if (viewMode_ == VM_SELECTION || clipboard_.active_) {
    return ContextLegend::TableSelection;
  }
  // a single button that is down (not an arrow): the chords that can follow
  switch (chordHintButtons()) {
    case BM_ALT:
      return ContextLegend::TableChordsAlt;
    case BM_NAV:
      if (isFlowMode()) {
        return ContextLegend::TableFlowChordsNav;
      }
      return viewType_ == VT_TABLE2 ? ContextLegend::Table2ChordsNav : ContextLegend::TableChordsNav;
    case BM_EDIT:
      return ContextLegend::TableChordsEdit;
    case BM_ENTER:
      return ContextLegend::TableChordsEnter;
    default:
      break;
  }
  return ContextLegend::None;
}

void TableView::DrawView() {
  Token helpLegendCommand = Token::InstrumentCommandNone;

  Clear();
  lastFlowStep_ = -1;

  // Draw title

  const bool flow = isFlowMode();
  Table &table = TableHolder::GetInstance()->GetTable(tableIndex());
  DrawTitle("Table %2.2X", tableIndex());

  // Compute song grid location

  GUIPoint anchor = GetAnchor();

  // Draw section header

  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::bg);
  DrawString(anchor.x_, anchor.y_ - 1, flow ? " Cmd1Val  Cmd2Val  Cmd3Val" : "Cmd1Val Cmd2Val Cmd3Val");

  // Display row numbers
  drawRowNumbers(anchor.x_ - 3, anchor.y_, 0, 16);

  // Draw all columns row by row

  char buffer[6];
  buffer[5] = 0;

  GUIRect selRect = getSelectionRect();

  for (int j = 0; j < 16; j++) {

    const int y = anchor.y_ + j;
    const bool hilit = j % ALT_ROW_NUMBER == 0;

    for (int group = 0; group < TABLE_COLUMNS; group++) {
      const int flagCol = group * COLUMNS_PER_GROUP;
      const int cmdCol = flagCol + kindCmd;
      const int valueCol = flagCol + kindValue;
      const Color color = group == 0   ? Theme::Phrase::command1(hilit)
                          : group == 1 ? Theme::Phrase::command2(hilit)
                                       : Theme::Phrase::command3(hilit);

      // before / after flag
      if (flow) {
        setTextProps(flagCol, j, color);
        DrawString(anchor.x_ + columnOffset(flagCol, flow), y, table.isAfter(j, group) ? char_after_s : char_before_s);
      }

      // command

      Token command = table.getCmd(j, group);
      setTextProps(cmdCol, j, color);
      DrawString(anchor.x_ + columnOffset(cmdCol, flow), y, command.c_str());
      if (j == row_ && columnGroup(col_) == group) {
        helpLegendCommand = command;
      }

      // command param

      setTextProps(valueCol, j, color);
      wordToHexString(table.getParam(j, group), buffer);
      DrawString(anchor.x_ + columnOffset(valueCol, flow), y, buffer);

      // the space to the next group is part of a selection that spans it
      const int nextCol = flagCol + COLUMNS_PER_GROUP + (flow ? kindFlag : kindCmd);
      if (group < TABLE_COLUMNS - 1 && selRect.Contains({valueCol, j}) && selRect.Contains({nextCol, j})) {
        DrawChar(anchor.x_ + (group + 1) * groupWidth(flow) - 1, y, ' ');
      }
    }
  }

  if ((viewMode_ != VM_SELECTION) && (columnKind(col_) == kindValue)) {
    cmdEditField_.SetFocus();
    cmdEditField_.Draw(w_);
  };

  drawMap();

  // Set info area draw mode based on what will be drawn. Context help trumps
  // the command help, which trumps the notes.
  if (drawContextLegendInfoArea()) {
    // the legend for the current mode is shown
  } else if (helpLegendCommand != Token::InstrumentCommandNone) {
    infoAreaMode_ = InfoAreaDrawMode::HelpLegend;
    drawCommandLegend(5, SCREEN_HEIGHT - 4, helpLegendCommand, helpContext());
  } else {
    infoAreaMode_ = InfoAreaDrawMode::Notes;
    drawNotes();
  }

  Player *player = Player::GetInstance();

  if (player->IsRunning()) {
    OnPlayerUpdate(PET_UPDATE);
  };
}

void TableView::OnPlayerUpdate(PlayerEventType eventType, unsigned int tick) {
  // Since this can be called from core1 via the Observer pattern,
  // we just need to set the update flag and let AnimationUpdate
  // handle the actual drawing on the main thread
  needsUIUpdate_ = true;
  needsNotesUpdate_ = true;
  needsPlayPositionUpdate_ = true;

  // Create a memory barrier to ensure changes are visible across cores
  createMemoryBarrier();
}

void TableView::AnimationUpdate() {
  // First call the parent class implementation to draw the battery gauge
  ScreenView::AnimationUpdate();

  // do not draw above the modal
  if (HasModalView()) {
    return;
  }

  // Get player instance safely
  Player *player = Player::GetInstance();
  TableHolder *th = TableHolder::GetInstance();

  // Only process updates if we're fully initialized
  if (!viewData_ || !player || !th) {
    return;
  }

  // Handle any pending updates from OnPlayerUpdate using the consolidated flag
  // This ensures all UI drawing happens on the "main" thread (core0)
  if (needsUIUpdate_) {

    // Get anchor position for drawing
    GUIPoint anchor = GetAnchor();
    GUIPoint pos = anchor;

    // Only draw notes if help legend is not being shown (mutually exclusive)
    if (infoAreaMode_ == InfoAreaDrawMode::Notes) {
      drawNotes();
    }

    if (isFlowMode()) {
      drawFlowPlayPosition();
    } else if (player->IsRunning()) {
      // Only update play position if player is running
      // Get current channel
      int channel = viewData_->songX_;
      TablePlayback &tpb = TablePlayback::GetTablePlayback(channel);
      TablePlayback &atp = TablePlayback::GetAutomationPlayback(channel);
      Table &viewTable = th->GetTable(tableIndex());

      if (viewData_->playMode_ != PM_AUDITION) {
        SetBackgroundColor(Theme::View::bg);

        // Clear previous playback position indicators
        for (int i = 0; i < 3; i++) {
          if (lastPosition_[i] < 16) {
            pos.x_ = anchor.x_ - 1 + (i * 8);
            pos.y_ = anchor.y_ + lastPosition_[i];
            DrawString(pos.x_, pos.y_, " ");
          }
        }

        SetColor(Theme::Song::Playback::active);

        if (tpb.GetTable() == &viewTable) {
          for (int i = 0; i < 3; i++) {
            int yPos = tpb.GetPlaybackPosition(i);
            if (yPos >= 0 && yPos < 16) {
              pos.x_ = anchor.x_ - 1 + (i * 8);
              pos.y_ = anchor.y_ + yPos;
              DrawString(pos.x_, pos.y_, char_indicator_position_s);
              lastPosition_[i] = yPos;
            } else {
              lastPosition_[i] = 0xFF;
            }
          }
        }

        if (atp.GetTable() == &viewTable) {
          for (int i = 0; i < 3; i++) {
            int yPos = atp.GetPlaybackPosition(i);
            if (yPos >= 0 && yPos < 16) {
              pos.x_ = anchor.x_ - 1 + (i * 8);
              pos.y_ = anchor.y_ + yPos;
              DrawString(pos.x_, pos.y_, char_indicator_position_s);
              lastPosition_[i] = yPos;
            } else {
              lastPosition_[i] = 0xFF;
            }
          }
        }
      }
    }

    // Create a memory barrier to ensure proper synchronization between cores
    createMemoryBarrier();

    // Reset the consolidated flag
    needsUIUpdate_ = false;
  }

  // Flush the window to ensure changes are displayed
}

void TableView::drawFlowPlayPosition() {
  const GUIPoint anchor = GetAnchor();
  // written by core1
  const int table = viewData_->flowPlayTable_;
  int step = viewData_->flowPlayStep_;
  if (!Player::GetInstance()->IsRunning() || table != tableIndex() || step < 0 || step >= 16) {
    step = -1;
  }

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::Song::Playback::active);

  // in the column left of each command group
  for (int group = 0; group < TABLE_COLUMNS; group++) {
    const int x = anchor.x_ + group * groupWidth(true) - 1;
    if (lastFlowStep_ >= 0 && lastFlowStep_ != step) {
      DrawString(x, anchor.y_ + lastFlowStep_, " ");
    }
    if (step >= 0) {
      DrawString(x, anchor.y_ + step, char_indicator_position_s);
    }
  }
  lastFlowStep_ = step;
}

void TableView::ButtonUp(ButtonMask button, ButtonMask mask) {
  // there is nothing to do in the menu without ALT: the selection starts here instead of with the next button (when
  // the menu was used for undo / redo it just ends)
  if (viewMode_ == VM_CLONE && button == BM_ALT) {
    if (menuUsedUndo_) {
      viewMode_ = VM_NORMAL;
    } else {
      viewMode_ = VM_SELECTION;
      beginSelection();
    }
    isDirty_ = true;
  }
}

// the menu that ALT + EDIT opened stays open while ALT is held
void TableView::AfterUndoRedo() {
  View::AfterUndoRedo();
  if (menuOpen_) {
    viewMode_ = VM_CLONE;
  }
}
