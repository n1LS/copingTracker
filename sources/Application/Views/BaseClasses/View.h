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

#ifndef _VIEW_H_
#define _VIEW_H_

#include <stdint.h>

#include "Application/Model/Config.h"
#include "Application/Model/Project.h"
#include "Application/Player/Player.h"
#include "Application/Utils/HelpContext.h"
#include "Application/Utils/TintChar.h"
#include "Application/Utils/mathutils.h"
#include "Application/Utils/updateData.h"
#include "Externals/etl/include/etl/delegate.h"
#include "Foundation/Constants/Theme.h"
#include "Foundation/Types/ButtonTypes.h"
#include "Foundation/Types/Colors.h"
#include "Foundation/Types/GraphicTypes.h"
#include "Foundation/Types/ViewType.h"
#include "UIFramework/Interfaces/I_GUIGraphics.h"
#include "UIFramework/SimpleBaseClasses/GUIWindow.h"
#include "ViewEvent.h"

#define VU_METER_HEIGHT 16
#define VU_METER_MAX 159
#define VU_METER_CLIP_LEVEL 15
#define VU_METER_WARN_LEVEL 8
#define ALT_ROW_NUMBER 4 // for now const vs a user setting

#define NUM_COLORS 16

// Info area draw mode - ensures drawNotes(), drawCommandLegend() and drawContextLegend() are mutually exclusive.
// Context help trumps the notes, and so does everything else that wants the space.
enum class InfoAreaDrawMode : uint8_t { Notes, HelpLegend, Context };

// the legends shown by drawContextLegend (generated from ContextLegends.copingDoc)
enum class ContextLegend : uint8_t;

enum ViewMode { VM_NORMAL, VM_NEW, VM_CLONE, VM_SELECTION };

enum ViewUpdateDirection : int { VUD_LEFT = 0, VUD_RIGHT = 1, VUD_UP = 2, VUD_DOWN = 3 };

class View;
class ModalView;

using ModalViewCallback = etl::delegate<void(View &v, ModalView &d)>;

class View : public Observable {
public:
  View(GUIWindow &w, ViewData *viewData);
  View(View &v);

  void SetFocus(ViewType vt) {
    viewType_ = vt;
    hasFocus_ = true;
    OnFocus();
  };

  virtual void LoseFocus() {
    menuOpen_ = false;
    menuUsedUndo_ = false;
    if (!hasFocus_) {
      return;
    }
    hasFocus_ = false;
    OnFocusLost();
  };

  void Clear();

  // Entry point for button events. `button` is the single button that changed,
  // `mask` holds the OTHER buttons held at that moment (it never contains
  // `button`). On release `mask` is what remains held after the release.
  void ProcessButton(ButtonMask button, ButtonMask mask, bool pressed);
  // ALT + EDIT + LEFT / RIGHT undo / redo the song data in the views that return true here
  virtual bool SupportsUndo() const {
    return false;
  }
  // ALT + EDIT opens a menu of actions in the views that support undo: clone, selection, undo / redo (LEFT / RIGHT). It
  // stays open while ALT is held, EDIT can be let go. menuUsedUndo_: undo / redo was used, so letting go of ALT does
  // not start a selection
  static bool menuOpen_;
  static bool menuUsedUndo_;
  // the menu was opened by the tap and hold of ALT (not by ALT + EDIT): letting go of ALT starts no selection
  static bool menuFromTap_;
  // the buttons that are down at the moment, kept up to date by ProcessButton (for the legends of the chords)
  static uint16_t heldButtons_;
  // since when they are down (ms), the chord hints only show after a single button was held for kChordHintDelayMs
  static uint32_t heldSinceMs_;
  static constexpr uint32_t kChordHintDelayMs = 150;
  // the buttons the chord hint is for: the held ones once they have been down for the delay, 0 before that and
  // while a modal is open (the part of the screen it does not cover stays as it is)
  uint16_t chordHintButtons() const;

  void Redraw();

  bool isDirty() {
    return isDirty_;
  };

  // Override in subclasses

  virtual void DrawView() = 0;
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int currentTick) = 0;
  virtual void OnFocus() = 0;
  virtual void OnFocusLost() {};
  virtual void AnimationUpdate() = 0;

  void SetDirty(bool dirty);

  // Methods to access modal view
  bool HasModalView() const {
    return modalView_ != nullptr;
  }
  ModalView *GetModalView() const {
    return modalView_;
  }

  // Primitive locking mechanism

  bool Lock();
  void WaitForObject();
  void Unlock();

  // Char based draw routines

  virtual void SwapColors();
  virtual void SetColor(Color cd);
  virtual void SetBackgroundColor(Color cd);
  virtual void ClearTextRect(int x, int y, int w, int h);
  // the text layer takes the cells as blank ones without drawing, for pixels drawn over text cells (GraphField)
  void ForgetTextRect(GUIRect cells, Color fg, Color bg);
  // a view transition is running
  bool IsTransitioning();
  virtual void DrawString(int x, int y, const char *text, Font font = fRegular);
  virtual void DrawTintString(int x, int y, const TintChar *data, Font font = fRegular);
  virtual void DrawChar(int x, int y, char character, Font font = fRegular, bool transparent = false);
  virtual void DrawRect(const GUIRect r, Color color);

  virtual void ConfirmedStop(Token sender);
  void OnConfirmStopDialog(View &v, ModalView &dialog);
  bool ConfirmStopPlayback(Token source);

  void DoModal(ModalView *view, ModalViewCallback cb = ModalViewCallback());
  void DismissModal();

  virtual const GUIRect GetFocusRect();

protected:
  // `newButton` was just pressed (or auto-repeated) while exactly `mask` was
  // already held. Views match chords as (newButton, mask) pairs, see IsChord().
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask) = 0;
  // `button` was just released; `mask` is what is still held afterwards.
  virtual void ButtonUp(ButtonMask button, ButtonMask mask) {};
  // NAV + a direction was pressed. Called before ButtonDown, independent of any
  // view state. Return true if the press was handled (ButtonDown is skipped).
  virtual bool NavigationDown(ButtonMask direction) {
    return false;
  }
  // NAV was tapped twice in a row: press, release and press again within
  // NAV_DOUBLE_TAP_MS, with no other button used in between. Called before
  // ButtonDown. Return true if handled (ButtonDown is skipped).
  virtual bool OnNavDoubleTap() {
    return false;
  }

  // `trigger` pressed while exactly `held` was down already (held may be 0).
  static inline bool IsChord(uint16_t newButton, uint16_t mask, uint16_t trigger, uint16_t held = 0) {
    return newButton == trigger && mask == held;
  }
  // Two-button chord made of non trigger buttons (ALT/NAV/EDIT): either may be last.
  static inline bool IsPair(uint16_t newButton, uint16_t mask, uint16_t a, uint16_t b) {
    return (newButton == a && mask == b) || (newButton == b && mask == a);
  }

  void DrawTitle(const char *format, ...);

  // to remove once everything got to viewdata

  inline void updateData(unsigned char *c, int offset, unsigned char limit, bool wrap) {
    updateDataValue(c, offset, limit, wrap);
  }

  GUIPoint GetAnchor();
  GUIPoint GetTitlePosition();

  void drawMap();
  void drawRegularNote(const GUIPoint &pos, uint8_t channel);
  void drawInstrument(const GUIPoint &pos, uint8_t instrument);
  // the notes of the channels in the info area: x of the first channel (-1: the default, margin_ + 5), the channel
  // that is highlighted (-1: the current channel songX_, a value out of range: none)
  void drawNotes(int x = -1, int highlighted = -1);
  void drawRowNumbers(int x, int y, int start, int numRows, int limit = 256, int altRowNumber = ALT_ROW_NUMBER);
  void drawCommandLegend(uint8_t x, uint8_t y, Token command, HelpContext context = HelpContext::Phrase);
  // the live button/combo help for the current mode of a view, shown in the info area
  void drawContextLegend(uint8_t x, uint8_t y, ContextLegend legend);
  // Views that have context help override this and return the legend for their current mode
  virtual ContextLegend currentContextLegend() const;
  // the legend that shows: the undo menu that ALT tapped and held opened has its own one in every view that has the
  // menu, otherwise the one of the current mode of the view
  ContextLegend activeContextLegend() const;
  // the data under the view was replaced by an undo / redo: modes and selections end, the cursor is put back in range
  virtual void AfterUndoRedo();
  void DispatchButton(ButtonMask button, ButtonMask mask, bool pressed);
  void undoRedo(bool undo);
  static void setHeldButtons(uint16_t held);
  // Draws the legend of the current mode into the info area and claims it
  // (infoAreaMode_). Returns false, and draws nothing, if the mode has none.
  bool drawContextLegendInfoArea();
  // Marks the view dirty when the legend that should show is not the one that is drawn
  void updateContextLegend();
  void drawScrollBar(uint16_t x, uint16_t y, uint16_t height, uint16_t index, uint16_t total);
  void drawBattery();
  void drawPlaybackIndicator();
  void drawMasterVuMeter(Player *player, bool forceRedraw = false, int xoffset = 24);
  void drawTitleVuMeter(Player *player);
  void drawTitleCPUMeter();
  void drawPlayTime(Player *player, GUIPoint pos);
  void drawVUMeter(int32_t leftBars, int32_t rightBars, GUIPoint pos, int vuIndex, bool forceRedraw = false);
  void DrawBorder(int32_t x, int32_t y, int32_t width, int32_t height, bool thick);
  void DrawFilledBorder(int32_t x, int32_t y, int32_t width, int32_t height, Color fill, bool half);
  void DrawWindow(int32_t x, int32_t y, int32_t width, int32_t height, const char *title);
  // returns width of the drawn button
  int DrawButton(int x, int y, const char *title, bool selected, bool down = false, Color background = Theme::View::bg);
  // a button inside a dialog window, all dialogs share these colours
  int DrawDialogButton(int x, int y, const char *title, bool selected, bool down);
  // returns width of the drawn tab
  int DrawTab(int x, int y, const char *title, bool selected);

  static int32_t amplitudeToBar(uint16_t level) {
    int dB = amplitudeToDb(level);
    // Map dB to bar levels  -60dB to 0dB range mapped to 0-159 bars
    // Optimized 159/60 ≈ 2.65 = (2.65 * 256) / 256 = 678 / 256
    // Using fixed-point: multiply by 678, then right-shift by 8 (divide by 256)
    return std::clamp<int32_t>(((dB + 60) * 678) >> 8, 0, VU_METER_MAX);
  }

  static inline void amplitudeToBars(stereosample level, int32_t *left, int32_t *right) {
    // Extract both channels
    uint16_t leftAmp = (level >> 16) & 0xFFFF;
    uint16_t rightAmp = level & 0xFFFF;
    *left = amplitudeToBar(leftAmp);
    *right = amplitudeToBar(rightAmp);
  }

public: // temp hack for modal window constructors
  GUIWindow &w_;
  ViewData *viewData_;
  bool needsRedraw_;
  bool isVisible_;

protected:
  // the context legend that is currently drawn, to notice when it has to change.
  // Declared here on purpose: it fits into the padding after isVisible_, so
  // having it in every view costs no RAM. (value 0 is ContextLegend::None)
  ContextLegend drawnContextLegend_ = ContextLegend();

public:
  int vuMeterCount_;
  ViewMode viewMode_;
  bool isDirty_; // Do we need to redraw screeen
  ViewType viewType_;
  bool hasFocus_;

  ModalView *GetModalView() {
    return modalView_;
  }

  Token stopPlaybackSource_;

protected:
  GUIRect focusRect_;

private:
  int drawButtonShape(int x, int y, const char *title, Color face, Color text, bool down, Color background);

  uint16_t mask_;
  bool locked_;

protected:
  // what the info area at the bottom of the screen is currently used for.
  // Declared here on purpose: it fits into the padding after locked_, so
  // having it in every view costs no RAM.
  InfoAreaDrawMode infoAreaMode_ = InfoAreaDrawMode::Notes;

private:
  static bool initPrivate_;
  ModalView *modalView_;
  ModalViewCallback modalViewCallback_;

public:
  static int margin_;
  static int songRowCount_;
  static BatteryState batteryState_;

protected:
  // VU meter state is shared by all views: the meters show the same signal
  // everywhere, so there is exactly one copy (one pair per channel + master)
  static constexpr int VU_METER_COUNT = SONG_CHANNEL_COUNT + 1;
  static int32_t prevLeftVU_[VU_METER_COUNT];
  static int32_t prevRightVU_[VU_METER_COUNT];
  // a set bit means the meter's cells are not on screen (a view cleared it),
  // so it has to be drawn in full even if its level did not change
  static uint16_t vuNeedsRepaint_;

  // Peak hold, also shared. Peaks follow the raw level (not the smoothed bar)
  // so short transients are not cut off.
  struct VUPeak {
    uint8_t level = 0;      // in bar units (0..VU_METER_MAX)
    uint8_t holdFrames = 0; // frames left before the peak starts to fall
    int8_t drawnCell = -1;  // cell the marker is currently drawn in, -1 for none
  };
  static VUPeak vuPeakLeft_[VU_METER_COUNT];
  static VUPeak vuPeakRight_[VU_METER_COUNT];
  static uint32_t vuPeakFrame_[VU_METER_COUNT];
  static void updateVUPeak(VUPeak &peak, int32_t rawBars, uint32_t elapsedFrames);
  // the cell a peak marker is drawn in for this bar height, -1 if the bar covers it
  static int markerCell(const VUPeak &peak, int32_t bars);
  // true while any channel peak is still on screen or moving
  static bool anyVUPeakActive();

private:
  static BatteryState latestBatteryState_;
  static uint32_t lastBatteryDisplayFrame_;
  static bool batteryDisplayInitialized_;

  // NAV double tap detection. Shared, there is only one set of buttons.
  static uint32_t navTapTime_; // when the last clean NAV tap was released
  static bool navTapArmed_;    // a clean NAV tap was released and nothing was pressed since
  static bool navHoldClean_;   // NAV is held and no other button was pressed meanwhile
  bool trackNavDoubleTap(ButtonMask button, ButtonMask mask, bool pressed);

  // ALT tap, then ALT pressed again and held: opens the undo menu like ALT + EDIT does. Shared, there is one ALT.
  static uint32_t altTapTime_; // when the last clean ALT tap was released
  static bool altTapArmed_;    // a clean ALT tap was released and nothing was pressed since
  static bool altHoldClean_;   // ALT is held and no other button was pressed meanwhile
  bool trackAltTapHold(ButtonMask button, ButtonMask mask, bool pressed);
};

#endif
