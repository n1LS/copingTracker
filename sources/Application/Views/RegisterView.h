/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _REGISTER_VIEW_H_
#define _REGISTER_VIEW_H_

#include "Application/Player/Registers.h"
#include "ScreenView.h"
#include "ViewData.h"

// The registers of all tracks as a grid like the song view: the tracks 1..8 and the flow track right of them, one row
// per register. The values follow the player while the song plays. No undo, nothing is saved.
class RegisterView : public ScreenView {
public:
  RegisterView(GUIWindow &w, ViewData *viewData);
  ~RegisterView();
  void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  bool NavigationDown(ButtonMask direction) override;
  void DrawView() override;
  void OnPlayerUpdate(PlayerEventType, unsigned int tick = 0) override;
  void OnFocus() override;
  void AnimationUpdate() override;
  ContextLegend currentContextLegend() const override;

private:
  // the columns of the grid: the tracks, the flow track is the last one
  static constexpr int COLUMNS = REGISTER_BANKS;
  static constexpr int ROWS = REGISTERS_PER_BANK;
  static constexpr int FLOW_COLUMN = COLUMNS - 1;

  void processNormalButtonMask(ButtonMask newButton, ButtonMask mask);
  void processSelectionButtonMask(ButtonMask newButton, ButtonMask mask);

  void updateCursor(int dx, int dy);
  void updateValue(int offset);
  // ENTER: puts the last value into a 00 cell, otherwise the value of the cell becomes the last one
  void pasteLast();
  void cutPosition();
  void pasteClipboard();

  // the selection starts at the cursor
  void beginSelection();
  // ends the selection, the cursor goes back to where it started
  void endSelection();
  GUIRect getSelectionRect() const;
  void copySelectionData();
  void cutSelection();
  // ALT + EDIT: all columns, then all rows (a second time it flips to the other end)
  void extendSelection();
  // ENTER + EDIT + arrows: moves the content of the selection one cell, the row or column in the way jumps to the other
  // end of the selection
  void nudgeSelection(int dx, int dy);

  // the channels the cursor or the selection is on, false if that is the flow track alone
  bool cursorChannels(int &from, int &to) const;
  void start(bool requestStop);
  void startImmediate();
  void startCurrentRow();

  void drawCell(int column, int row);
  void drawRegisterNotes();

  // cursor
  int column_ = 0;
  int row_ = 0;
  uint8_t lastValue_ = 0;

  struct {
    bool active_ = false; // a selection is being made
    int x_ = 0;           // where the selection started
    int y_ = 0;
    int width_ = 0; // size of the copied block, 0 if nothing was copied
    int height_ = 0;
    uint8_t data_[COLUMNS * ROWS] = {};
  } clipboard_;
  int saveColumn_ = 0;
  int saveRow_ = 0;

  // the values on the screen
  uint8_t drawn_[COLUMNS][ROWS] = {};

  // set by core1, the drawing happens in AnimationUpdate
  bool needsNotesUpdate_ = false;
  bool needsPlayTimeUpdate_ = false;
};
#endif
