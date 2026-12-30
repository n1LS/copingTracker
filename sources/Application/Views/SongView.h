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

#ifndef _SONG_VIEW_H_
#define _SONG_VIEW_H_

#include "ScreenView.h"

typedef enum LoopState { lsIdle, lsLooping, lsSelecting } LoopState;

class SongView : public ScreenView {
public:
  SongView(GUIWindow &w, ViewData *viewData);
  ~SongView();
  void Reset();

  // View implementation
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  bool NavigationDown(ButtonMask direction) override;
  virtual void ButtonUp(ButtonMask button, ButtonMask mask);
  virtual void DrawView();
  void DrawLoopMarker();
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int tick = 0);
  virtual void OnFocus();
  bool SupportsUndo() const override {
    return true;
  }
  void AfterUndoRedo() override;
  virtual void AnimationUpdate();

protected:
  void processNormalButtonMask(ButtonMask newButton, ButtonMask mask);
  void processSelectionButtonMask(ButtonMask newButton, ButtonMask mask);
  void switchTo(ViewType vt, ViewTransition transition);
  void enterChainUnderCursor();
  void enterFlowTableUnderCursor();

  void extendSelection();
  // starts a selection at the cursor, if there is none
  void beginSelection();
  // ENTER + EDIT + arrows: moves the content of the selection one chain / row in the direction, the row or column
  // in the way jumps to the other end of the selection
  void nudgeSelection(int dx, int dy);
  void updateChain(int offset);
  void updateSongOffset(int offset);
  void updateCursor(int dx, int dy);
  void setChain(unsigned char);
  void cutPosition();
  void clonePosition();
  void pasteLast();
  void fillClipboardData();
  GUIRect getSelectionRect();
  void copySelection();
  void pasteClipboard();
  void cutSelection();
  // the channels the cursor or the selection is on, false if that is the flow track alone
  bool cursorChannels(int &from, int &to);
  void drawSongNotes();
  // while ALT is held on a chain: its phrases in the column right of it
  bool wantsChainPreview() const;
  void drawChainPreview();
  // the bracket from the chain to its preview, in the column between them
  void drawChainPreviewBracket();

  // the legend for the current mode (clone/selection), None in normal mode
  ContextLegend currentContextLegend() const override;

  void unMuteAll();
  void toggleMute();
  void switchSoloMode();

  void onStart();
  void startCurrentRow();
  void startImmediate();
  void onStop();

  void jumpToNextSection(int dir);

  void nudgeTempo(int direction);

  void toggleLoopState();

private:
  unsigned char lastChain_;   // Last chain clipboard
  unsigned char lastTable_;   // Last table clipboard of the flow track
  bool chainPreview_ = false; // the chain preview is on the screen

  int lastPlayedPosition_[SONG_CHANNEL_COUNT]; // Last position played for song used for drawing purpose
  int lastQueuedPosition_[SONG_CHANNEL_COUNT]; // Last live queued position for song used for drawing purpose
  int lastFlowPosition_ = -1;                  // Row of the drawn play position of the flow track, -1 if none

  struct {                                                             // Clipboard structure
    bool active_;                                                      // If currently making a selection
    unsigned char *data_;                                              // Null if clipboard empty
    unsigned char storage_[(SONG_CHANNEL_COUNT + 1) * SONG_ROW_COUNT]; // the channels and the flow track
    int column_; // Leftmost column of the data (SONG_FLOW_COLUMN is the flow track)
    int x_;      // Current selection positions, column SONG_FLOW_COLUMN is the flow track
    int y_;
    int offset_;
    int width_; // Size of selection
    int height_;
  } clipboard_;

  int saveX_;
  int saveY_;
  int saveOffset_;
  bool invertBatt_;
  bool needClear_;

  void drawRenderLoad(bool force);
  uint32_t lastRenderLoad_ = 0;
#ifdef CORE0_LOAD_METER
  uint32_t lastUiLoad_ = 0;
#endif

  void drawTitleText();

  LoopState loopState_ = lsIdle;
  int loopA_;
  int loopB_;

  // Flags to track which UI elements need updating
  // These prevent core1 from directly updating the UI
  bool needsUIUpdate_ = false;       // Single flag for all UI updates (notes, VU
                                     // meter, positions, play time)
  bool needsPlayTimeUpdate_ = false; // Separate flag for play time updates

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
};

#endif
