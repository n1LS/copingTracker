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

#ifndef _TABLE_VIEW_H_
#define _TABLE_VIEW_H_

#include "Application/Model/Table.h"
#include "BaseClasses/UIHexVarField.h"
#include "ScreenView.h"
#include "ViewData.h"

namespace {

// The cursor columns: per command the flow flag, the command and its value. The flag columns are only there in flow
// mode (VT_TABLE_FLOW), the cursor skips them otherwise.
typedef enum TableColumn {
  colFlag1,
  colCmd1,
  colCmdVal1,
  colFlag2,
  colCmd2,
  colCmdVal2,
  colFlag3,
  colCmd3,
  colCmdVal3,
} TableColumn;

constexpr int COLUMNS_PER_GROUP = 3;

}; // namespace
class TableView : public ScreenView {
public:
  TableView(GUIWindow &w, ViewData *viewData);
  ~TableView();
  void Reset();
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  bool NavigationDown(ButtonMask direction) override;
  virtual void DrawView();
  ContextLegend currentContextLegend() const override;
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int tick = 0);
  virtual void OnFocus();
  bool SupportsUndo() const override {
    return true;
  }
  void AfterUndoRedo() override;
  virtual void ButtonUp(ButtonMask button, ButtonMask mask) override;
  virtual void AnimationUpdate();
  void setCurrentlySelectedCommand(Token command);

protected:
  // the table view of the flow track of the song view
  bool isFlowMode() const;
  // the command help of the mode
  HelpContext helpContext() const;
  // the table that is shown
  int tableIndex() const;
  // sets the before / after flag under the cursor, the flags of the step stay in order (before, then after)
  void setFlag(bool after);
  // flow mode: every command right of an "after" one becomes "after" too
  void normalizeFlags(int row);
  // the play position of the flow track in front of the command groups
  void drawFlowPlayPosition();

  // the selection starts at the cursor
  void beginSelection();
  void processNormalButtonMask(ButtonMask newButton, ButtonMask mask);
  void processSelectionButtonMask(ButtonMask newButton, ButtonMask mask);

  void cutPosition();
  void pasteLast();
  void copySelection();
  void cutSelection();
  void pasteClipboard();

  void fillClipboardData();
  void extendSelection();
  // ENTER + EDIT + UP / DOWN: moves the content of the selection one row, the row in the way jumps to the row
  // that was just emptied at the other end
  void nudgeSelection(int delta);

  void updateCursor(int dx, int dy);
  void updateCursorValue(ButtonMask button);
  void setTextProps(int col, int row, Color color);
  void warpToNeighbour(int dir);

  GUIRect getSelectionRect();

private:
  int8_t row_;
  int8_t col_;
  uint8_t lastVol_;
  uint8_t lastTick_;
  uint8_t lastTsp_;
  int lastCmd_;
  int lastParam_;

  Variable cmdEdit_;
  GUIPoint cmdEditPos_;
  UIHexVarField cmdEditField_;

  struct clipboard {
    int col_;
    int row_;
    int width_;
    int height_;
    TableStep steps_[16];
    bool active_;
  } clipboard_;

  int saveCol_;
  int saveRow_;

  // Flags to track which UI elements need updating
  // These prevent core1 from directly updating the UI
  bool needsUIUpdate_ = false; // Single flag for all UI updates (notes, VU meter, positions)

  // Keep these for backward compatibility
  bool needsPlayPositionUpdate_ = false;
  bool needsNotesUpdate_ = false;

#ifdef PICO_DEOPTIMIZED_DEBUG
  // These variables are specifically for thread synchronization in debug builds
  // They create memory barriers between cores when manipulated in a specific
  // pattern DO NOT REMOVE - they are critical for performance in debug builds
  bool syncVar1_ = false;
  bool syncVar2_ = false;
  bool syncVar3_ = false;
#endif

  // Memory barrier function that uses the sync variables in debug DEOPTIMISED
  // builds only
  inline void createMemoryBarrier() {
#ifdef PICO_DEOPTIMIZED_DEBUG
    // This specific pattern of operations was found to be necessary
    // for proper thread synchronization in debug builds
    syncVar1_ = false;
    syncVar2_ = true;
    syncVar3_ = false;
#endif
  }

  uint8_t lastPosition_[3];
  int lastFlowStep_ = -1; // step of the drawn flow track play position, -1 if none
};

#endif
