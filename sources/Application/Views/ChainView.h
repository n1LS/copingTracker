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

#ifndef _CHAIN_VIEW_H_
#define _CHAIN_VIEW_H_

#include "Application/Model/Chain.h"
#include "ScreenView.h"
#include "ViewData.h"

enum ChainStepColumn { colPhrase, colScaleAware, colTranspose };

class ChainView : public ScreenView {
public:
  ChainView(GUIWindow &w, ViewData *data);
  void Reset();
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  bool NavigationDown(ButtonMask direction) override;
  virtual void ButtonUp(ButtonMask button, ButtonMask mask);
  virtual void DrawView();
  ContextLegend currentContextLegend() const override;
  virtual void OnFocus();
  bool SupportsUndo() const override {
    return true;
  }
  void AfterUndoRedo() override;
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int tick = 0);
  virtual void AnimationUpdate();

protected:
  void updateFocusRect();
  void updateCursor(int dx, int dy);
  void updateCursorValue(int offset, int dx = 0, int dy = 0);
  void updateSelectionValue(int offset);
  void setPhrase(unsigned char value);
  void setTranspose(unsigned char value);
  void warpToNeighbour(int offset);
  void warpInColumn(int offset);
  void cutPosition();
  void clonePosition();
  void pasteLastPhrase();
  void pasteLastTranspose();
  void extendSelection();
  // starts a selection at the cursor, if there is none
  void beginSelection();
  // ENTER + EDIT + UP / DOWN: moves the content of the selection one row, the row in the way jumps to the row
  // that was just emptied at the other end
  void nudgeSelection(int delta);

  GUIRect getSelectionRect();
  void fillClipboardData();
  void copySelection();
  void cutSelection();
  void pasteClipboard();

  void unMuteAll();
  void toggleMute();
  void switchSoloMode();

  void processNormalButtonMask(ButtonMask newButton, ButtonMask mask);
  void processSelectionButtonMask(ButtonMask newButton, ButtonMask mask);
  void finalizePhraseUpdate();
  void openGeneratorWizard();
  void enterPhraseUnderCursor();
  void setTextProps(int col, int row, bool emptyPhrase = false);

  void drawPhrasePreview(uint8_t phrase);

  static void GeneratorWizardCallback(View &v, ModalView &dialog);

private:
  bool updatingPhrase_;      // Tells if we're in the middle of updating a phrase to avoid allocation of unused phrases
  int updateRow_;            // Tells which row is being updated
  unsigned char lastPhrase_; // Clipboard for phrase
  unsigned char lastTranspose_; // Clipboard for transpose
  int lastPlayingPos_;
  int lastQueuedPos_;

  struct {
    bool active_;
    int col_;
    int row_;
    int width_;
    int height_;
    ChainStep steps_[16];
    bool scaleAware_[16];
  } clipboard_;

  int saveRow_;
  int saveCol_;

  // Flags to track which UI elements need updating
  // These prevent core1 from directly updating the UI
  bool needsUIUpdate_ = false; // Single flag for notes, positions, and VU meter updates
};

#endif
