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

// the command / parameter of a column of a step, recorded in the undo history before it is handed out
inline uint8_t &getCmdRef(Table &table, int row, int col) {
  TableStep &step = table.EditStep(row);
  switch (col) {
    case 0:
      return step.cmd1;
    case 1:
      return step.cmd2;
    default:
      return step.cmd3;
  }
}

inline uint16_t &getParamRef(Table &table, int row, int col) {
  TableStep &step = table.EditStep(row);
  switch (col) {
    case 0:
      return step.param1;
    case 1:
      return step.param2;
    default:
      return step.param3;
  }
}

} // namespace

// static callback handlers

static void SetCommandCallback(View &v, ModalView &dialog) {
  TableView &view = (TableView &)v;
  view.setCurrentlySelectedCommand(Token::enum_type(dialog.GetReturnCode()));
}

void TableView::setCurrentlySelectedCommand(Token command) {
  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);
  if (col_ != colCmd1 && col_ != colCmd2 && col_ != colCmd3) {
    return;
  }

  TableStep &step = table.EditStep(row_);
  switch (col_) {
    case colCmd1:
      step.cmd1 = command.raw();
      break;
    case colCmd2:
      step.cmd2 = command.raw();
      break;
    case colCmd3:
      step.cmd3 = command.raw();
      break;
  }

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
}

void TableView::OnFocus() {
  clipboard_.active_ = false;
  viewMode_ = VM_NORMAL;
  lastPosition_[0] = lastPosition_[1] = lastPosition_[2] = 0xFF;
  updateCursor(0, 0);
}

void TableView::cutPosition() {
  clipboard_.active_ = true;
  clipboard_.row_ = row_;
  clipboard_.col_ = col_;
  saveRow_ = row_;
  saveCol_ = col_;

  if ((col_ == colCmd1) || (col_ == colCmd2) || (col_ == colCmd3)) {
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

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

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

  Table &nudgeTable = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);
  const TableStep jumped = nudgeTable.Step(delta > 0 ? bottom + 1 : top - 1);

  // only the columns of the selection move
  auto copyColumns = [&](TableStep &target, const TableStep &source) {
    for (int col = left; col <= right; col++) {
      switch (col) {
        case colCmd1:
          target.cmd1 = source.cmd1;
          break;
        case colCmdVal1:
          target.param1 = source.param1;
          break;
        case colCmd2:
          target.cmd2 = source.cmd2;
          break;
        case colCmdVal2:
          target.param2 = source.param2;
          break;
        case colCmd3:
          target.cmd3 = source.cmd3;
          break;
        case colCmdVal3:
          target.param3 = source.param3;
          break;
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

  // the selection, the position it started at (the cursor goes back there after a copy) and the cursor move
  clipboard_.row_ += delta;
  saveRow_ += delta;
  row_ += delta;
  updateCursor(0, 0);
}

void TableView::extendSelection() {
  GUIRect rect = getSelectionRect();
  if (rect.Left() > 0 || rect.Right() < 6) {
    if (col_ < clipboard_.col_) {
      col_ = 0;
      clipboard_.col_ = 6;
    } else {
      col_ = 6;
      clipboard_.col_ = 0;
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

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

  for (int i = 0; i < clipboard_.width_; i++) {
    for (int j = 0; j < clipboard_.height_; j++) {
      const int row = j + clipboard_.row_;
      switch (i + clipboard_.col_) {
        case colCmd1:
          table.EditStep(row).cmd1 = Token(Token::InstrumentCommandNone).raw8();
          break;
        case colCmdVal1:
          table.EditStep(row).param1 = 0x0000;
          break;
        case colCmd2:
          table.EditStep(row).cmd2 = Token(Token::InstrumentCommandNone).raw8();
          break;
        case colCmdVal2:
          table.EditStep(row).param2 = 0x0000;
          break;
        case colCmd3:
          table.EditStep(row).cmd3 = Token(Token::InstrumentCommandNone).raw8();
          break;
        case colCmdVal3:
          table.EditStep(row).param3 = 0x0000;
          break;
      }
    }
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

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

  for (int i = 0; i < clipboard_.width_; i++) {
    for (int j = 0; j < height; j++) {
      const int row = (j + row_) % 16;
      switch (i + clipboard_.col_) {
        case colCmd1:
          table.EditStep(row).cmd1 = clipboard_.steps_[j].cmd1;
          break;
        case colCmdVal1:
          table.EditStep(row).param1 = clipboard_.steps_[j].param1;
          break;
        case colCmd2:
          table.EditStep(row).cmd2 = clipboard_.steps_[j].cmd2;
          break;
        case colCmdVal2:
          table.EditStep(row).param2 = clipboard_.steps_[j].param2;
          break;
        case colCmd3:
          table.EditStep(row).cmd3 = clipboard_.steps_[j].cmd3;
          break;
        case colCmdVal3:
          table.EditStep(row).param3 = clipboard_.steps_[j].param3;
          break;
      }
    }
  }
  int offset = (row_ + height) % 16 - row_;
  updateCursor(0x00, offset);
  isDirty_ = true;
}

void TableView::updateCursor(int dx, int dy) {
  col_ += dx;
  row_ += dy;

  if (col_ > 5) {
    col_ = 5;
  } else if (col_ < 0) {
    col_ = 0;
  }

  if (row_ > 15) {
    row_ = 15;
  } else if (row_ < 0) {
    row_ = 0;
  }

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

  GUIPoint p = GetAnchor();

  const int colPositions[6] = {p.x_, p.x_ + 3, p.x_ + 8, p.x_ + 11, p.x_ + 16, p.x_ + 19};

  switch (col_) {
    case colCmdVal1:
      p.x_ = colPositions[1];
      p.y_ += row_;
      cmdEditField_.SetPosition(p);
      cmdEditField_.SetFieldConfiguration(command1Configuration(row_ % ALT_ROW_NUMBER == 0));
      cmdEdit_.SetInt(table.Step(row_).param1);
      break;
    case colCmdVal2:
      p.x_ = colPositions[3];
      p.y_ += row_;
      cmdEditField_.SetPosition(p);
      cmdEditField_.SetFieldConfiguration(command2Configuration(row_ % ALT_ROW_NUMBER == 0));
      cmdEdit_.SetInt(table.Step(row_).param2);
      break;
    case colCmdVal3:
      p.x_ = colPositions[5];
      p.y_ += row_;
      cmdEditField_.SetPosition(p);
      cmdEditField_.SetFieldConfiguration(command3Configuration(row_ % ALT_ROW_NUMBER == 0));
      cmdEdit_.SetInt(table.Step(row_).param3);
      break;
  };

  focusRect_ = GUIRect(colPositions[col_], row_ + 3, 3 + (col_ & 1), 1);

  isDirty_ = true;
}

void TableView::warpToNeighbour(int dir) {

  int current = viewData_->currentTable_ + dir;

  if (current >= TABLE_COUNT) {
    current -= TABLE_COUNT;
  }
  if (current < 0) {
    current += TABLE_COUNT;
  }
  viewData_->currentTable_ = current;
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

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

  switch (col_) {
    case colCmd1:
    case colCmd2:
    case colCmd3:
      {
        const int commandColumn = col_ / 2;
        Token command = table.getCmd(row_, commandColumn);
        command = stepCommand(command, button);
        getCmdRef(table, row_, commandColumn) = Token(command).raw8();
        lastCmd_ = command;
        break;
      }

    case colCmdVal1:
    case colCmdVal2:
    case colCmdVal3:
      {
        cmdEditField_.ProcessArrow(button);
        const int commandColumn = col_ / 2;
        Token currentCmd = table.getCmd(row_, commandColumn);
        uint16_t paramValue = cmdEdit_.GetInt();
        paramValue = CommandList::RangeLimitCommandParam(currentCmd, paramValue);
        cmdEdit_.SetInt(paramValue);
        getParamRef(table, row_, commandColumn) = paramValue;
        lastParam_ = paramValue;
        break;
      }
  }
  isDirty_ = true;
}

void TableView::pasteLast() {
  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);

  switch (col_) {
    case colCmd1:
    case colCmd2:
    case colCmd3:
      {
        const int commandColumn = col_ / 2;
        if (table.getCmd(row_, commandColumn) == Token::InstrumentCommandNone) {
          getCmdRef(table, row_, commandColumn) = static_cast<uint8_t>(lastCmd_);
          isDirty_ = true;
        } else {
          lastCmd_ = table.getCmd(row_, commandColumn);
        }
        break;
      }
  }
}

bool TableView::NavigationDown(ButtonMask direction) {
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
    // enter only (check if picker for commands is enabled)
    bool picker = Config::GetInstance()->FindVariable(Token::VarConfigCommandPicker)->GetInt();

    if (picker) {
      if (col_ == colCmd1 || col_ == colCmd2 || col_ == colCmd3) {
        Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);
        const TableStep &step = table.Step(row_);
        uint8_t cmd = Token::InstrumentCommandNone;

        switch (col_) {
          case colCmd1:
            cmd = step.cmd1;
            break;
          case colCmd2:
            cmd = step.cmd2;
            break;
          case colCmd3:
            cmd = step.cmd3;
            break;
        }

        // use lastCmd if we hit an empty command field
        if (cmd == Token::InstrumentCommandNone) {
          cmd = lastCmd_;
        }

        // a table can play on any instrument, so no instrument decides which commands are inactive here
        CommandView *cv = CommandView::Create(*this, Token::enum_type(cmd), nullptr);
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

  // Draw title

  Table &table = TableHolder::GetInstance()->GetTable(viewData_->currentTable_);
  DrawTitle("Table %2.2X", viewData_->currentTable_);

  // Compute song grid location

  GUIPoint anchor = GetAnchor();

  // Draw section header

  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::bg);
  DrawString(anchor.x_, anchor.y_ - 1, "Cmd1Val Cmd2Val Cmd3Val");

  // Display row numbers
  drawRowNumbers(anchor.x_ - 3, anchor.y_, 0, 16);

  // Draw all columns row by row

  char buffer[6];
  buffer[5] = 0;

  GUIRect selRect = getSelectionRect();

  for (int j = 0; j < 16; j++) {

    const int y = anchor.y_ + j;
    const bool hilit = j % ALT_ROW_NUMBER == 0;

    // command 1

    Token command1 = table.getCmd(j, 0);
    setTextProps(0, j, Theme::Phrase::command1(hilit));
    DrawString(anchor.x_, y, command1.c_str());
    if (j == row_ && (col_ == 0 || col_ == 1)) {
      helpLegendCommand = command1;
    }

    // command 1 param

    setTextProps(1, j, Theme::Phrase::command1(hilit));
    wordToHexString(table.getParam(j, 0), buffer);
    DrawString(anchor.x_ + 3, y, buffer);

    bool selected = selRect.Contains({1, j});
    bool nextSelected = selRect.Contains({2, j});
    if (selected && nextSelected) {
      DrawChar(anchor.x_ + 7, y, ' ');
    }

    // command 2

    Token command2 = table.getCmd(j, 1);
    setTextProps(2, j, Theme::Phrase::command2(hilit));
    DrawString(anchor.x_ + 8, y, command2.c_str());
    if (j == row_ && (col_ == 2 || col_ == 3)) {
      helpLegendCommand = command2;
    }

    // command 2 param

    setTextProps(3, j, Theme::Phrase::command2(hilit));
    wordToHexString(table.getParam(j, 1), buffer);
    DrawString(anchor.x_ + 11, y, buffer);

    selected = selRect.Contains({3, j});
    nextSelected = selRect.Contains({4, j});
    if (selected && nextSelected) {
      DrawChar(anchor.x_ + 15, y, ' ');
    }

    // command 3

    Token command3 = table.getCmd(j, 2);
    setTextProps(4, j, Theme::Phrase::command3(hilit));
    DrawString(anchor.x_ + 16, y, command3.c_str());
    if (j == row_ && (col_ == 4 || col_ == 5)) {
      helpLegendCommand = command3;
    }

    // command 3 param

    setTextProps(5, j, Theme::Phrase::command3(hilit));
    wordToHexString(table.getParam(j, 2), buffer);
    DrawString(anchor.x_ + 19, y, buffer);
  }

  if ((viewMode_ != VM_SELECTION) && ((col_ == 1) || (col_ == 3) || (col_ == 5))) {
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
    drawCommandLegend(5, SCREEN_HEIGHT - 4, helpLegendCommand);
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

    // Only update play position if player is running
    if (player->IsRunning()) {
      // Get current channel
      int channel = viewData_->songX_;
      TablePlayback &tpb = TablePlayback::GetTablePlayback(channel);
      TablePlayback &atp = TablePlayback::GetAutomationPlayback(channel);
      Table &viewTable = th->GetTable(viewData_->currentTable_);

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
