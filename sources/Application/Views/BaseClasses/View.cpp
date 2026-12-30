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

#include "View.h"
#include "Application/AppWindow.h"
#include "Application/Model/UndoJournal.h"
#include "Application/Player/Player.h"
#include "Application/Utils/CommandHelp.h"
#include "Application/Utils/ContextLegend.generated.h"
#include "Application/Utils/char.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/PhraseEditingView.h"
#include "Application/Views/SampleEditorView.h"
#include "Application/Views/ToastView.h"
#include "Application/Views/UIController.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "ModalView.h"
#include "System/Console/Trace.h"
#include "System/System/System.h"
#include <UIFramework/SimpleBaseClasses/EventManager.h>
#include <nanoprintf.h>

bool View::initPrivate_ = false;

int View::margin_ = 0;
int View::songRowCount_ = 16;

bool View::menuOpen_ = false;
bool View::menuUsedUndo_ = false;
uint16_t View::heldButtons_ = 0;
uint32_t View::heldSinceMs_ = 0;

BatteryState View::batteryState_ = {
    .voltage_mv = 0,
    .percentage = 0,
    .charging = false,
};

BatteryState View::latestBatteryState_ = {
    .voltage_mv = 0,
    .percentage = 0,
    .charging = false,
};

int32_t View::prevLeftVU_[View::VU_METER_COUNT] = {};
int32_t View::prevRightVU_[View::VU_METER_COUNT] = {};
uint16_t View::vuNeedsRepaint_ = (1u << View::VU_METER_COUNT) - 1;

View::VUPeak View::vuPeakLeft_[View::VU_METER_COUNT] = {};
View::VUPeak View::vuPeakRight_[View::VU_METER_COUNT] = {};
uint32_t View::vuPeakFrame_[View::VU_METER_COUNT] = {};

// Peak hold timing, in animation frames (~30 per second)
static constexpr uint32_t VU_PEAK_HOLD_FRAMES = etClock_HZ; // hold for about a second
static constexpr int32_t VU_PEAK_FALL_STEP = 3;             // bar units per frame once released

uint32_t View::navTapTime_ = 0;
bool View::navTapArmed_ = false;
bool View::navHoldClean_ = false;
uint32_t View::altTapTime_ = 0;
bool View::altTapArmed_ = false;
bool View::altHoldClean_ = false;
bool View::menuFromTap_ = false;

// two NAV taps within this time count as a double tap
static constexpr uint32_t NAV_DOUBLE_TAP_MS = 300;
// an ALT tap, then ALT pressed again within this time and held, opens the undo menu
static constexpr uint32_t ALT_TAP_HOLD_MS = 300;

uint32_t View::lastBatteryDisplayFrame_ = 0;
bool View::batteryDisplayInitialized_ = false;

View::View(GUIWindow &w, ViewData *viewData)
    : w_(w), viewData_(viewData), needsRedraw_(false), isVisible_(true), vuMeterCount_(0), viewMode_(VM_NORMAL),
      isDirty_(true), viewType_(VT_SONG), hasFocus_(false) {
  if (!initPrivate_) {
    View::margin_ = 0;
    songRowCount_ = 16;
    initPrivate_ = true;
  }
  mask_ = 0;
  locked_ = false;
  modalView_ = 0;
  modalViewCallback_ = ModalViewCallback();
}

GUIPoint View::GetAnchor() {
  // Original code had a dynamic anchor point dending on song count, but
  // changing the song count didn't work anyway given that there are many places
  // where it was statically defined as 8. Other screens also don't fit with a
  // dynamic anchor point
  return GUIPoint(5, 3);
}

GUIPoint View::GetTitlePosition() {
  return GUIPoint(0, 0);
}

bool View::Lock() {
  if (locked_)
    return false;
  locked_ = true;
  return true;
}

void View::WaitForObject() {
  while (locked_) {
  };
}

void View::Unlock() {
  locked_ = false;
}

void View::drawMap() {
  const int y = SCREEN_HEIGHT - 5;

  // collect state information to determine drawing colors and letters
  // LIVE mode or SONG mode
  const char songChar = Player::GetInstance()->GetSequencerMode() == SM_LIVE ? 'L' : 'S';
  // PIANO ROLL or PHRASE view
  const ViewType phraseType = PhraseEditingView::currentViewType();
  const char phraseChar = phraseType == VT_PHRASE ? 'P' : 'R';
  // the flow track: the cursor of the song view is on it, its table or the register viewer is open. The map has F where
  // C is and R right of M, P, I, G and the T's are gone (the flow table is only reached from the song view)
  const bool flow =
      (viewType_ == VT_SONG && viewData_->songFlow_) || viewType_ == VT_TABLE_FLOW || viewType_ == VT_REGISTER;
  // reachability of different portions
  bool chainReachable = flow ? *(viewData_->GetCurrentFlowPointer()) != EMPTY_SONG_VALUE
                             : *(viewData_->GetCurrentSongPointer()) != EMPTY_SONG_VALUE;
  bool phraseReachable = !flow && chainReachable && (*(viewData_->GetCurrentChainPointer()) != EMPTY_CHAIN_VALUE);

  // draw entire map
  SetColor(Theme::View::inactive);
  SetBackgroundColor(Theme::View::Map::bg(false));

  // this is just a placeholder map that gets overwritten
  DrawString(0, y + 0, "   ");
  DrawString(0, y + 1, "XX  ");
  DrawString(0, y + 2, flow ? "X    " : "X" char_dotted_arrow_left_s "X  ");
  DrawString(0, y + 3, flow ? "XX   " : "XXXX ");
  DrawString(0, y + 4, flow ? "XX   " : "X" char_dotted_arrow_left_s "XX ");

  const int viewCount = 12;

  // clang-format off
  struct MapEntry { ViewType viewType; uint8_t x; uint8_t y; char character; bool reachable = true; bool shown = true;};
  
  MapEntry mapEntries[viewCount] = {
    {VT_SONG,       0, 3, songChar},
    {VT_MIXER,      0, 4, 'M'},
    {VT_DEVICE,     0, 1, 'D'},
    {VT_HELP,       1, 1, 'H'},
    {VT_PROJECT,    0, 2, 'W'},
    {flow ? VT_TABLE_FLOW : VT_CHAIN, 1, 3, flow ? 'F' : 'C', chainReachable},
    {phraseType,    2, 3, phraseChar, phraseReachable, !flow},
    {VT_INSTRUMENT, 3, 3, 'I', phraseReachable, !flow},
    {VT_TABLE,      2, 4, 'T', phraseReachable, !flow},
    {VT_TABLE2,     3, 4, 'T', phraseReachable, !flow},
    {VT_GROOVE,     2, 2, 'G', phraseReachable, !flow},
    {VT_REGISTER,   1, 4, 'R', true, flow}
  };
  // clang-format on

  // draw current screen on map
  for (int n = 0; n < viewCount; n++) {
    if (!mapEntries[n].shown) {
      continue;
    }
    bool selected = (viewType_ == mapEntries[n].viewType);
    SetColor(mapEntries[n].reachable ? Theme::View::Map::fg(selected) : Theme::View::Map::unreachable);
    SetBackgroundColor(Theme::View::Map::bg(selected));
    DrawChar(mapEntries[n].x, y + mapEntries[n].y, mapEntries[n].character);
  }
}

void View::drawInstrument(const GUIPoint &pos, uint8_t instrument) {
  char buf[3] = "  ";

  if (instrument != NO_INSTRUMENT) {
    byteToHexString(instrument, buf);
  }

  DrawString(pos.x_, pos.y_, buf); // draw instrument number
}

void View::drawRegularNote(const GUIPoint &pos, uint8_t channel) {
  Player *player = Player::GetInstance();

  int note = player->GetChannelNote(channel);
  uint8_t instrument = player->GetPlayedInstrument(channel);

  char buf[3];

  if (note == NOTE_OFF) {
    strcpy(buf, "of");
  } else if (note == NO_NOTE) {
    strcpy(buf, "  ");
  } else {
    strcpy(buf, noteNames[note % 12]);
  }

  DrawString(pos.x_, pos.y_ + 0, buf); // row for the note values

  // draw octave

  if (note != NO_NOTE) {
    npf_snprintf(buf, sizeof(buf), " %X", note / 12);
  } else {
    strcpy(buf, "  ");
  }
  DrawString(pos.x_, pos.y_ + 1, buf); // row for the octive values

  // draw instrument

  if (instrument == NO_INSTRUMENT || note == NO_NOTE) {
    strcpy(buf, "  ");
  } else {
    byteToHexString(instrument, buf);
  }

  // draw instrument number
  DrawString(pos.x_, pos.y_ + 2, "  ");
}

void View::drawNotes(int x, int highlight) {
  GUIPoint anchor = GetAnchor();
  int initialX = x >= 0 ? x : View::margin_ + 5;
  const int highlightedChannel = highlight >= 0 ? highlight : viewData_->songX_;
  int initialY = anchor.y_ + View::songRowCount_ + 2;
  GUIPoint pos(initialX, initialY);

  Player *player = Player::GetInstance();

  for (int i = 0; i < SONG_CHANNEL_COUNT; i++) {
    bool highlighted = (i == highlightedChannel);
    SetBackgroundColor(Theme::Notes::bg(highlighted));
    SetColor(Theme::Notes::fg(highlighted));

    char line1[3] = "  ";
    char line2[3] = "  ";

    if (player->IsRunning() && viewData_->playMode_ != PM_AUDITION) {
      I_Instrument *instrument = PlayerMixer::GetInstance()->GetInstrument(i);

      if (instrument) {
        instrument->noteDisplayCondensed(player->GetChannelNote(i), line1, line2);
      }
    }

    DrawString(pos.x_, pos.y_, line1);
    DrawString(pos.x_, pos.y_ + 1, line2);

    if (player->IsRunning()) {
      drawInstrument(pos + GUIPoint(0, 2), player->GetPlayedInstrument(i));
    } else {
      DrawString(pos.x_, pos.y_ + 2, "  ");
    }

    pos.y_ = initialY;
    pos.x_ += 3;
  }
}

void View::drawMasterVuMeter(Player *player, bool forceRedraw, int xoffset) {
  stereosample playerLevel = player->GetMasterLevel();

  // Convert amplitude to bar levels
  int32_t leftBars, rightBars;
  amplitudeToBars(playerLevel, &leftBars, &rightBars);

  // we start at the bottom of the VU meter and draw it growing upwards
  GUIPoint pos = GetAnchor();
  pos.x_ += xoffset;
  pos.y_ += VU_METER_HEIGHT - 1; // -1 to align with song grid

  // Use index 0 for the master VU meter
  drawVUMeter(leftBars, rightBars, pos, 0, forceRedraw);
}

void View::drawTitleCPUMeter() {
  SetBackgroundColor(Theme::View::Title::bg);

  uint8_t load = 0;

  if (Player::GetInstance()->IsRunning()) {
    uint32_t percent = MixerService::GetInstance()->GetRenderLoad();
    load = (percent > 99) ? 99 : percent;
  }

  if (load >= RENDER_LOAD_CRITICAL) {
    SetColor(Theme::View::error);
  } else if (load >= RENDER_LOAD_CRITICAL) {
    SetColor(Theme::View::warning);
  } else {
    SetColor(Theme::View::Title::fg);
  }

  DrawChar(INDICATOR_CPU_X, 0, char_v_bar_lookup[load / 10 + 1], fGraphic);
}

void View::drawTitleVuMeter(Player *player) {
  SetBackgroundColor(Theme::View::Title::bg);

  const Color barColor[10] = {Theme::View::Title::fg, Theme::View::Title::fg, Theme::View::Title::fg,
                              Theme::View::Title::fg, Theme::View::Title::fg, Theme::View::Title::fg,
                              Theme::VU::warn,        Theme::VU::warn,        Theme::VU::warn,
                              Theme::VU::clip};

  if (!player->IsRunning()) {
    SetColor(barColor[0]);
    DrawChar(INDICATOR_TITLE_VU_X + 0, 0, char_v_bar_lookup[1], fGraphic);
    DrawChar(INDICATOR_TITLE_VU_X + 1, 0, char_v_bar_lookup[1], fGraphic);
    return;
  }

  stereosample playerLevel = player->GetMasterLevel();

  // Convert amplitude to bar levels
  int32_t leftBars, rightBars;
  amplitudeToBars(playerLevel, &leftBars, &rightBars);

  // navigation bar mini VU meter
  int left = (leftBars + 1) >> 4;
  int right = (rightBars + 1) >> 4;

  SetColor(barColor[left]);
  DrawChar(INDICATOR_TITLE_VU_X + 0, 0, char_v_bar_lookup[left], fGraphic);

  SetColor(barColor[right]);
  DrawChar(INDICATOR_TITLE_VU_X + 1, 0, char_v_bar_lookup[right], fGraphic);
}

void View::updateVUPeak(VUPeak &peak, int32_t rawBars, uint32_t elapsedFrames) {
  if (rawBars >= peak.level) {
    // a new peak, hold it
    peak.level = static_cast<uint8_t>(rawBars);
    peak.holdFrames = VU_PEAK_HOLD_FRAMES;
    return;
  }

  // use up the hold time first, then let the peak fall towards the current level
  const uint32_t held = std::min<uint32_t>(peak.holdFrames, elapsedFrames);
  peak.holdFrames -= held;
  const uint32_t fallFrames = elapsedFrames - held;

  if (fallFrames > 0) {
    const int32_t fallen = static_cast<int32_t>(peak.level) - static_cast<int32_t>(fallFrames) * VU_PEAK_FALL_STEP;
    peak.level = static_cast<uint8_t>(std::max<int32_t>(fallen, rawBars));
  }
}

int View::markerCell(const VUPeak &peak, int32_t bars) {
  if (peak.level == 0) {
    return -1;
  }
  const int cell = peak.level / 10;
  // the bar always wins: no marker in a cell the bar reaches into
  return (bars - 10 * cell > 0) ? -1 : cell;
}

bool View::anyVUPeakActive() {
  for (int i = 0; i < VU_METER_COUNT; i++) {
    if (vuPeakLeft_[i].level > 0 || vuPeakRight_[i].level > 0) {
      return true;
    }
  }
  return false;
}

void View::drawVUMeter(int32_t leftBars, int32_t rightBars, GUIPoint pos, int vuIndex, bool forceRedraw) {
  SetBackgroundColor(Theme::View::bg);

  // Clamp the values to the maximum height
  leftBars = std::min<int32_t>(leftBars, VU_METER_MAX);
  rightBars = std::min<int32_t>(rightBars, VU_METER_MAX);

  // Peaks use the raw levels, before the inertia below. Time is counted in
  // elapsed frames, so drawing a meter twice in one frame (or after a while on
  // a screen without meters) neither double counts nor freezes the hold.
  const uint32_t frame = AppWindow::GetAnimationFrameCounter();
  const uint32_t elapsed = std::min<uint32_t>(frame - vuPeakFrame_[vuIndex], 255);
  vuPeakFrame_[vuIndex] = frame;
  updateVUPeak(vuPeakLeft_[vuIndex], leftBars, elapsed);
  updateVUPeak(vuPeakRight_[vuIndex], rightBars, elapsed);

  // Add inertia effect by limiting the rate of change
  // Maximum step change allowed per update
  const int maxStepChange = 20;
  const int fallStepChange = 10;

  // For rising levels (current > previous), allow faster response
  if (leftBars > prevLeftVU_[vuIndex]) {
    // If the difference is greater than maxStepChange, limit it
    if (leftBars - prevLeftVU_[vuIndex] > maxStepChange) {
      leftBars = prevLeftVU_[vuIndex] + maxStepChange;
    }
  }
  // For falling levels (current < previous), add more inertia for a slower fall
  else if (leftBars < prevLeftVU_[vuIndex]) {
    // Use a smaller step for falling levels to create more inertia
    if (prevLeftVU_[vuIndex] - leftBars > fallStepChange) {
      leftBars = prevLeftVU_[vuIndex] - fallStepChange;
    }
  }

  // Same for right channel
  if (rightBars > prevRightVU_[vuIndex]) {
    if (rightBars - prevRightVU_[vuIndex] > maxStepChange) {
      rightBars = prevRightVU_[vuIndex] + maxStepChange;
    }
  } else if (rightBars < prevRightVU_[vuIndex]) {
    if (prevRightVU_[vuIndex] - rightBars > fallStepChange) {
      rightBars = prevRightVU_[vuIndex] - fallStepChange;
    }
  }

  // Left channel: Handle level changes
  // after a Clear() the meter area is already blank. Only the cells that show
  // something have to be drawn then; drawing the empty ones would wipe whatever
  // the view put into the same columns (e.g. the chain preview in the song view)
  const bool cleared = !forceRedraw && (vuNeedsRepaint_ & (1u << vuIndex));
  const bool repaint = forceRedraw || cleared;
  VUPeak &peakLeft = vuPeakLeft_[vuIndex];
  VUPeak &peakRight = vuPeakRight_[vuIndex];
  const int markerLeft = markerCell(peakLeft, leftBars);
  const int markerRight = markerCell(peakRight, rightBars);
  bool leftChanged = repaint || (leftBars != prevLeftVU_[vuIndex]) || (markerLeft != peakLeft.drawnCell);
  bool rightChanged = repaint || (rightBars != prevRightVU_[vuIndex]) || (markerRight != peakRight.drawnCell);

  if (leftChanged || rightChanged) {
    // If forcing redraw or level changed, redraw the entire meter
    // Then draw the active cells with inversion enabled

    for (int i = 0; i < VU_METER_HEIGHT; i++) {
      // Set appropriate color based on level
      if (i == VU_METER_CLIP_LEVEL) {
        SetColor(Theme::VU::clip);
      } else if (i > VU_METER_WARN_LEVEL) {
        SetColor(Theme::VU::warn);
      } else {
        SetColor(Theme::VU::normal);
      }

      // draw left channel if changed; the peak marker is a full cell
      const char peak = 3;
      if (leftChanged) {
        const int level = (i == markerLeft) ? peak : leftBars - 10 * i;
        if (!cleared || level > 0) {
          DrawChar(pos.x_, pos.y_ - i, char_v_bar(level), fGraphic);
        }
      }

      // draw right channel if changed
      if (rightChanged) {
        const int level = (i == markerRight) ? peak : rightBars - 10 * i;
        if (!cleared || level > 0) {
          DrawChar(pos.x_ + 1, pos.y_ - i, char_v_bar(level), fGraphic);
        }
      }
    }
  }

  peakLeft.drawnCell = static_cast<int8_t>(markerLeft);
  peakRight.drawnCell = static_cast<int8_t>(markerRight);

  // Store the current values for next time
  prevLeftVU_[vuIndex] = leftBars;
  prevRightVU_[vuIndex] = rightBars;
  vuNeedsRepaint_ &= ~(1u << vuIndex);
}

void View::drawPlayTime(Player *player, GUIPoint pos) {
  char strbuffer[10];

  int time = int(player->GetPlayTime());
  int mi = time / 60;
  int se = time - mi * 60;
  npf_snprintf(strbuffer, sizeof(strbuffer), "%2.2d:%2.2d", mi, se);
  DrawString(pos.x_, pos.y_, strbuffer);
}

void View::DoModal(ModalView *view, ModalViewCallback cb) {
  // the focus jumps to the modal, no focus animation
  w_.SnapFocusRect();
  modalView_ = view;
  modalView_->OnFocus();
  modalViewCallback_ = cb;
  isDirty_ = true;
}

void View::DismissModal() {
  if (modalView_ && modalView_->IsFinished()) {
    ModalView *finishedModal = modalView_;
    const uint32_t finishedModalId = finishedModal->GetInstanceId();
    ModalViewCallback callback = modalViewCallback_;

    // the focus jumps back from the modal, no focus animation
    w_.SnapFocusRect();

    // Clear current modal first so callback can safely open another modal.
    modalView_ = nullptr;
    modalViewCallback_ = ModalViewCallback();

    if (callback) {
      callback(*this, *finishedModal);
    }

    // Callback may have already replaced this instance in shared storage.
    if (finishedModal->GetInstanceId() == finishedModalId) {
      finishedModal->Destroy();
    }

    isDirty_ = true;
  }
}

void View::Redraw() {
  DrawView();

  if (modalView_) {
    modalView_->Redraw();
  }

  isDirty_ = false;
}

void View::SetDirty(bool isDirty) {
  isDirty_ = isDirty;
}

bool View::trackNavDoubleTap(ButtonMask button, ButtonMask mask, bool pressed) {
  const uint32_t now = System::GetInstance()->Millis();

  if (pressed) {
    if (button != BM_NAV || mask != 0) {
      // anything but a lone NAV press ends the gesture
      navTapArmed_ = false;
      navHoldClean_ = false;
      return false;
    }

    if (navTapArmed_ && (now - navTapTime_) <= NAV_DOUBLE_TAP_MS) {
      // the second tap. It is consumed, so its release must not start a new gesture
      navTapArmed_ = false;
      navHoldClean_ = false;
      return true;
    }

    navTapArmed_ = false;
    navHoldClean_ = true;
    return false;
  }

  // a NAV that was pressed and released without any other button is a tap
  if (button == BM_NAV && navHoldClean_) {
    navHoldClean_ = false;
    navTapArmed_ = true;
    navTapTime_ = now;
  }
  return false;
}

// An ALT tap (pressed and released alone), then ALT pressed again within ALT_TAP_HOLD_MS and held, opens the undo menu,
// like ALT + EDIT. While it is held LEFT / RIGHT undo / redo (ProcessButton). Plain ALT + LEFT / RIGHT is not affected:
// it is not preceded by a tap. The menu closes when ALT is let go, as for ALT + EDIT.
bool View::trackAltTapHold(ButtonMask button, ButtonMask mask, bool pressed) {
  const uint32_t now = System::GetInstance()->Millis();

  if (pressed) {
    if (button != BM_ALT || mask != 0 || modalView_ || !SupportsUndo()) {
      // anything but a lone ALT press ends the gesture
      altTapArmed_ = false;
      altHoldClean_ = false;
      return false;
    }

    if (altTapArmed_ && (now - altTapTime_) <= ALT_TAP_HOLD_MS) {
      // the second press, held: open the menu. Its release must not start a new gesture
      altTapArmed_ = false;
      altHoldClean_ = false;
      menuOpen_ = true;
      menuFromTap_ = true;
      return true;
    }

    altTapArmed_ = false;
    altHoldClean_ = true;
    return false;
  }

  // ALT released: a tap if nothing else was pressed while it was down
  if (button == BM_ALT && altHoldClean_) {
    altHoldClean_ = false;
    altTapArmed_ = true;
    altTapTime_ = now;
  } else if (button == BM_ALT) {
    altHoldClean_ = false;
  }
  return false;
}

// Everything a button does is one entry of the undo history: the data classes record what they change while the action
// is open. A modal handles its buttons through the same function, the outermost call is the action.
void View::ProcessButton(ButtonMask button, ButtonMask mask, bool pressed) {
  static int depth = 0;

  // The buttons that are down feed the chord hints of the view. While a modal is open the view below it keeps showing
  // what it showed when the modal opened (the part of the screen the modal does not cover), the buttons of the modal
  // do not change it.
  const ButtonMask held = pressed ? static_cast<ButtonMask>(mask | button) : mask;
  if (depth == 0 && !modalView_) {
    setHeldButtons(held);
  }

  // ALT + EDIT opens the menu, it stays open while ALT is held
  if (pressed && !modalView_ && SupportsUndo() && IsPair(button, mask, BM_ALT, BM_EDIT)) {
    menuOpen_ = true;
  }

  // ALT tapped, then ALT held, opens the menu too
  if (depth == 0) {
    trackAltTapHold(button, mask, pressed);
  }

  // LEFT / RIGHT while ALT is held after its tap and hold: undo / redo, not an action itself. ALT + EDIT opens the
  // menu too, but its LEFT / RIGHT cannot be pressed (the left hand holds ALT), so they are not undo / redo there.
  if (pressed && depth == 0 && !modalView_ && SupportsUndo() && (button == BM_LEFT || button == BM_RIGHT) &&
      menuOpen_ && menuFromTap_ && mask == BM_ALT) {
    undoRedo(button == BM_LEFT);
    if (isDirty_) {
      ((AppWindow &)w_).SetDirty();
    }
    return;
  }

  UndoJournal &journal = UndoJournal::Instance();
  if (depth == 0) {
    // a press of the same buttons soon again, like a value that is changed by several presses, merges with the one
    // before when it changes the same memory
    const uint32_t key = pressed ? (0x80000000u | (static_cast<uint32_t>(button) << 16) | mask) : 0;
    journal.BeginAction(key, static_cast<uint32_t>(System::GetInstance()->GetClock()));
  }
  depth++;
  DispatchButton(button, mask, pressed);
  depth--;
  if (depth == 0 && !modalView_) {
    // a modal that was open is closed now
    setHeldButtons(held);
  }
  if (!pressed && button == BM_ALT) {
    menuOpen_ = false;
    menuUsedUndo_ = false;
    menuFromTap_ = false;
  }
  if (depth == 0) {
    journal.CommitAction(0);
    if (journal.TakeOverflowed()) {
      ToastView::GetInstance()->Show("Undo history cleared", &ttWarning, ToastDuration::regular);
    }
  }
}

void View::setHeldButtons(uint16_t held) {
  held &= ~BM_DIRECTIONAL; // directional buttons are not part of the chord hints

  if (held != heldButtons_) {
    heldButtons_ = held;
    heldSinceMs_ = System::GetInstance()->Millis();
  }
}

void View::undoRedo(bool undo) {
  if (UIController::GetInstance()->UndoRedo(undo)) {
    menuUsedUndo_ = true;
    AfterUndoRedo();
    ToastView::GetInstance()->Show(undo ? "Undone" : "Redone", &ttSuccess, ToastDuration::quick);
  } else {
    ToastView::GetInstance()->Show(undo ? "Nothing to undo" : "Nothing to redo", &ttInfo, ToastDuration::quick);
  }
}

uint16_t View::chordHintButtons() const {
  if (modalView_ || System::GetInstance()->Millis() - heldSinceMs_ < kChordHintDelayMs) {
    return 0;
  }
  return heldButtons_ & ~BM_DIRECTIONAL;
}

void View::AfterUndoRedo() {
  viewMode_ = VM_NORMAL;
  OnFocus();
  isDirty_ = true;
}

void View::DispatchButton(ButtonMask button, ButtonMask mask, bool pressed) {
  if (!pressed) {
    // a mute / solo chord that is held ends here, whichever view or modal gets the release
    UIController::GetInstance()->OnButtonUp(button, mask);
  }
  // Normal button processing
  if (modalView_) {
    modalView_->ProcessButton(button, mask, pressed);
    // checks if modal is done and if it is disposes of it:
    DismissModal();
  } else if (pressed) {
    if (trackNavDoubleTap(button, mask, true) && OnNavDoubleTap()) {
      // handled by the view, no ButtonDown
    } else if (!((button & BM_DIRECTIONAL) && mask == BM_NAV && NavigationDown(button))) {
      ButtonDown(button, mask);
    }
  } else {
    trackNavDoubleTap(button, mask, false);
    ButtonUp(button, mask);
  }

  if (isDirty_)
    ((AppWindow &)w_).SetDirty();
}

void View::Clear() {
  w_.Clear();
  // everything on screen is gone, including the VU meters
  vuNeedsRepaint_ = (1u << VU_METER_COUNT) - 1;
}

void View::SwapColors() {
  ((AppWindow &)w_).SwapColors();
}

void View::SetColor(Color cd) {
  w_.SetColor(cd);
}

void View::SetBackgroundColor(Color cd) {
  w_.SetBackgroundColor(cd);
}

void View::ClearTextRect(int x, int y, int w, int h) {
  GUIRect rect(x, y, w, h);
  w_.ClearTextRect(rect);
}

bool View::IsTransitioning() {
  return static_cast<AppWindow &>(w_).IsTransitioning();
}

void View::ForgetTextRect(GUIRect cells, Color fg, Color bg) {
  w_.ForgetTextRect(cells, fg, bg);
}

void View::DrawString(int x, int y, const char *text, Font font) {
  w_.DrawString(x, y, text, font);
}

void View::DrawTintString(int x, int y, const TintChar *data, Font font) {
  TintChar *cell = (TintChar *)data;

  while (cell->character != 0) {
    w_.SetColor(cell->fgBg.fg);
    w_.SetBackgroundColor(cell->fgBg.bg);
    w_.DrawChar(x, y, cell->character, font, false);
    x++;
    cell++;
  }
}

void View::DrawChar(int x, int y, char character, Font font, bool transparent) {
  w_.DrawChar(x, y, character, font, transparent);
}

void View::DrawRect(const GUIRect r, Color color) {
  w_.SetCurrentRectColor(color);
  w_.DrawRect(r);
}

void View::drawPlaybackIndicator() {
  SetBackgroundColor(Theme::View::Title::bg);
  SetColor(Theme::View::Title::fg);
  DrawChar(INDICATOR_PLAY_STATUS_X, 0, Player::GetInstance()->IsRunning() ? CHAR(char_indicator_position_s) : ' ');
}

void View::drawBattery() {
  SetBackgroundColor(Theme::View::Title::bg);

  const uint32_t frameCounter = AppWindow::GetAnimationFrameCounter();
  const bool sampleNow = (frameCounter % etClock_HZ) == 0;

  // Sample the battery once per second.
  if (sampleNow) {
    System *sys = System::GetInstance();
    sys->GetBatteryState(latestBatteryState_);
    if (!batteryDisplayInitialized_) {
      batteryState_ = latestBatteryState_;
      lastBatteryDisplayFrame_ = frameCounter;
      batteryDisplayInitialized_ = true;
    } else {
      if (latestBatteryState_.charging != batteryState_.charging) {
        // Immediately display change in charging state
        batteryState_ = latestBatteryState_;
        lastBatteryDisplayFrame_ = frameCounter;
      } else {
        constexpr uint32_t kBatteryDisplayUpdateFrames = etClock_HZ * 120;
        if ((frameCounter - lastBatteryDisplayFrame_) >= kBatteryDisplayUpdateFrames) {
          // While discharging, update the display at most every 120 seconds.
          batteryState_ = latestBatteryState_;
          lastBatteryDisplayFrame_ = frameCounter;
        }
      }
    }
  }

  GUIPoint battpos = GUIPoint(SCREEN_WIDTH - 4, 0); // battery gauge is consistently 4 chars

  // use define to choose between drawing battery percentage or battery level as
  // bars
  SetColor(Theme::View::Title::fg);
  const char *battText = nullptr;

  if (batteryState_.charging) {
    SetColor(Theme::View::charging);
    battText = string_battery_charging;
  } else {
    if (batteryState_.percentage > 90) {
      battText = string_battery_100_percent;
    } else if (batteryState_.percentage > 65) {
      battText = string_battery_75_percent;
    } else if (batteryState_.percentage > 40) {
      battText = string_battery_50_percent;
    } else if (batteryState_.percentage > 35) {
      battText = string_battery_25_percent;
    } else if (batteryState_.percentage > 10) {
      SetColor(Theme::View::warning);
      battText = string_battery_0_percent;
    } else {
      SetColor(Theme::View::error);
      battText = string_battery_0_percent;
    }
  }

  int battLen = static_cast<int>(strlen(battText));
  constexpr int kBattWidth = 4;
  int startX = SCREEN_WIDTH - kBattWidth;
  battpos.x_ = startX + (kBattWidth - battLen);
  DrawString(battpos.x_, battpos.y_, battText);
}

void View::DrawBorder(int32_t x, int32_t y, int32_t width, int32_t height, bool thick = false) {
  const char *thickChars = char_border_double_topLeft_s char_border_double_topRight_s char_border_double_bottomLeft_s
      char_border_double_bottomRight_s char_border_double_horizontal_s char_border_double_vertical_s;
  const char *thinChars = char_border_double_topLeft_s char_border_double_topRight_s char_border_double_bottomLeft_s
      char_border_double_bottomRight_s char_border_double_horizontal_s char_border_double_vertical_s;

  const char *chars = thick ? thickChars : thinChars;

  DrawChar(x, y, chars[0]);
  DrawChar(x + width - 1, y, chars[1]);
  DrawChar(x, y + height - 1, chars[2]);
  DrawChar(x + width - 1, y + height - 1, chars[3]);

  // horizontal borders
  for (int32_t i = x + 1; i < x + width - 1; i++) {
    DrawChar(i, y, chars[4]);
    DrawChar(i, y + height - 1, chars[4]);
  }

  // left and right borders
  for (int32_t j = y + 1; j < y + height - 1; j++) {
    DrawChar(x, j, chars[5]);
    DrawChar(x + width - 1, j, chars[5]);
  }
}

int View::DrawButton(int x, int y, const char *title, bool selected, bool down, Color background) {
  return drawButtonShape(x, y, title, Theme::View::Button::bg(selected), Theme::View::Button::fg(selected), down,
                         background);
}

int View::DrawDialogButton(int x, int y, const char *title, bool selected, bool down) {
  return drawButtonShape(x, y, title, Theme::Dialog::Button::bg(selected), Theme::Dialog::Button::fg(selected), down,
                         Theme::Dialog::bg);
}

int View::drawButtonShape(int x, int y, const char *title, Color face, Color text, bool down, Color background) {
  int len = (int)strlen(title);

  SetBackgroundColor(background);
  SetColor(face);
  DrawChar(x, y, char_button_left(down));

  SetBackgroundColor(face);
  SetColor(text);
  DrawString(x + 1, y, title);

  SetBackgroundColor(background);
  SetColor(face);
  DrawChar(x + 1 + len, y, char_button_right(down));

  return len + 2;
}

int View::DrawTab(int x, int y, const char *title, bool selected) {
  int len = (int)strlen(title);

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::Tab::bg(selected));
  DrawString(x, y, char_tab_border_left_s);

  SetBackgroundColor(Theme::View::Tab::bg(selected));
  SetColor(Theme::View::Tab::fg(selected));
  DrawString(x + 1, y, title);

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::Tab::bg(selected));
  DrawString(x + 1 + len, y, char_tab_border_right_s);

  return len + 2;
}

void View::DrawWindow(int32_t x, int32_t y, int32_t width, int32_t height, const char *title) {
  const char *chars =
      char_filledHalfBorder_topLeft_s char_filledHalfBorder_topRight_s char_filledHalfBorder_bottomLeft_s
          char_filledHalfBorder_bottomRight_s char_block_bottom_s char_block_left_s char_block_top_s char_block_right_s;

  SetColor(Theme::Dialog::Title::bg);
  SetBackgroundColor(Theme::Dialog::Title::bg);

  // top corners
  DrawChar(x, y, chars[0], fRegular, true);
  DrawChar(x + width - 1, y, chars[1], fRegular, true);

  // top border
  for (int32_t i = x + 1; i < x + width - 1; i++) {
    DrawChar(i, y, chars[4], fRegular, true);
  }

  // title vertical borders
  for (int j = 1; j < 3; j++) {
    DrawChar(x, y + j, chars[5], fRegular, true);
    DrawChar(x + width - 1, y + j, chars[7], fRegular, true);
  }

  // title
  SetBackgroundColor(Theme::Dialog::Title::bg);
  SetColor(Theme::Dialog::Title::fg);
  char buffer[32];
  npf_snprintf(buffer, sizeof(buffer), "%-*s", width - 2, title);
  DrawString(x + 1, y + 1, buffer, fBold);

  SetColor(Theme::Dialog::bg);
  memset(buffer, CHAR(char_block_bottom_s), width - 2);
  DrawString(x + 1, y + 2, buffer);

  // bottom corners
  DrawChar(x, y + height - 1, chars[2], fRegular, true);
  DrawChar(x + width - 1, y + height - 1, chars[3], fRegular, true);

  // bottom borders
  for (int32_t i = x + 1; i < x + width - 1; i++) {
    DrawChar(i, y + height - 1, chars[6], fRegular, true);
  }

  // vertical borders
  for (int32_t j = y + 3; j < y + height - 1; j++) {
    DrawChar(x, j, chars[5], fRegular, true);
    DrawChar(x + width - 1, j, chars[7], fRegular, true);
  }

  // fill
  SetBackgroundColor(Theme::Dialog::bg);

  for (int i = x + 1; i < x + width - 1; i++) {
    for (int j = y + 3; j < y + height - 1; j++) {
      DrawChar(i, j, ' ');
    }
  }
}

void View::DrawFilledBorder(int32_t x, int32_t y, int32_t width, int32_t height, Color fill, bool half = false) {
  // corners, top, right, bottom, left
  const char *halfChars =
      char_filledHalfBorder_topLeft_s char_filledHalfBorder_topRight_s char_filledHalfBorder_bottomLeft_s
          char_filledHalfBorder_bottomRight_s char_block_bottom_s char_block_left_s char_block_top_s char_block_right_s;
  const char *fullChars = char_filledBorder_topLeft_s char_filledBorder_topRight_s char_filledBorder_bottomLeft_s
      char_filledBorder_bottomRight_s char_block_full_s char_block_full_s char_block_full_s char_block_full_s;

  const char *chars = half ? halfChars : fullChars;

  SetColor(fill);

  // corners
  DrawChar(x, y, chars[0], fRegular, true);
  DrawChar(x + width - 1, y, chars[1], fRegular, true);
  DrawChar(x, y + height - 1, chars[2], fRegular, true);
  DrawChar(x + width - 1, y + height - 1, chars[3], fRegular, true);

  // horizontal borders
  for (int32_t i = x + 1; i < x + width - 1; i++) {
    DrawChar(i, y, chars[4], fRegular, true);
    DrawChar(i, y + height - 1, chars[6], fRegular, true);
  }

  // left and right borders
  for (int32_t j = y + 1; j < y + height - 1; j++) {
    DrawChar(x, j, chars[5], fRegular, true);
    DrawChar(x + width - 1, j, chars[7], fRegular, true);
  }

  // fill
  SetBackgroundColor(fill);

  for (int i = x + 1; i < x + width - 1; i++) {
    for (int j = y + 1; j < y + height - 1; j++) {
      DrawChar(i, j, ' ');
    }
  }
}

void View::drawScrollBar(uint16_t x, uint16_t y, uint16_t height, uint16_t index, uint16_t total) {
  if (height < 3 || total <= height) {
    return; // no scrollbar needed
  }

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::scrollbar(true));

  // The first and last row hold the arrows, the rows in between are the track.
  // Every track row has two halves (top and bottom), so the thumb moves in
  // half-character steps.
  const uint32_t trackRows = height - 2;
  const uint32_t steps = trackRows * 2;
  const uint32_t maxScroll = total - height;

  // Thumb length in half steps (rounded up), at least one full character
  uint32_t thumbLen = (static_cast<uint32_t>(height) * steps + total - 1) / total;
  thumbLen = std::min<uint32_t>(std::max<uint32_t>(thumbLen, 2u), steps);

  // Thumb start in half steps (rounded down)
  const uint32_t freeSteps = steps - thumbLen;
  uint32_t thumbStart = (std::min<uint32_t>(index, maxScroll) * freeSteps) / maxScroll;

  DrawChar(x, y, CHAR(char_indicator_up_s), fRegular);
  DrawChar(x, y + height - 1, CHAR(char_indicator_down_s), fRegular);

  for (uint32_t row = 0; row < trackRows; row++) {
    const uint32_t upper = 2 * row;
    const uint32_t lower = upper + 1;
    const bool upperFilled = upper >= thumbStart && upper < thumbStart + thumbLen;
    const bool lowerFilled = lower >= thumbStart && lower < thumbStart + thumbLen;

    char c = ' ';
    if (upperFilled && lowerFilled) {
      c = CHAR(char_block_full_s);
    } else if (upperFilled) {
      c = CHAR(char_block_top_s);
    } else if (lowerFilled) {
      c = CHAR(char_block_bottom_s);
    }
    DrawChar(x, y + 1 + row, c, fRegular);
  }
}

void View::drawCommandLegend(uint8_t x, uint8_t y, Token command, HelpContext context) {
  if (command == Token::InstrumentCommandNone) {
    // no command -> no help text
    return;
  }

  CommandHelp help = getCommandHelp(command, context);

  // highlight the letters that are the symbol for the command
  SetBackgroundColor(Theme::View::bg);

  DrawTintString(x, y + 0, help.line1.data());
  DrawTintString(x, y + 1, help.line2.data());
  DrawTintString(x, y + 2, help.line3.data());
  DrawTintString(x, y + 3, help.line4.data());
}

void View::drawContextLegend(uint8_t x, uint8_t y, ContextLegend legend) {
  if (legend == ContextLegend::None) {
    return;
  }

  ContextLegendText text = getContextLegend(legend);

  SetBackgroundColor(Theme::View::bg);

  DrawTintString(x, y + 0, text.line1.data());
  DrawTintString(x, y + 1, text.line2.data());
  DrawTintString(x, y + 2, text.line3.data());
  DrawTintString(x, y + 3, text.line4.data());
}

ContextLegend View::currentContextLegend() const {
  return ContextLegend::None;
}

ContextLegend View::activeContextLegend() const {
  if (menuOpen_ && menuFromTap_ && !modalView_ && SupportsUndo()) {
    return ContextLegend::UndoMenu;
  }
  return currentContextLegend();
}

bool View::drawContextLegendInfoArea() {
  drawnContextLegend_ = activeContextLegend();
  if (drawnContextLegend_ == ContextLegend::None) {
    return false;
  }

  infoAreaMode_ = InfoAreaDrawMode::Context;
  drawContextLegend(5, SCREEN_HEIGHT - 4, drawnContextLegend_);
  return true;
}

void View::updateContextLegend() {
  // The mode changes in button handlers that don't all redraw, so notice it here
  if (activeContextLegend() != drawnContextLegend_) {
    isDirty_ = true;
  }
}

void View::DrawTitle(const char *format, ...) {
  GUIPoint pos = GetTitlePosition();

  SetBackgroundColor(Theme::View::Title::bg);
  SetColor(Theme::View::Title::fg);

  constexpr size_t maxLength = INDICATOR_BATTERY_GAUGE_X;

  va_list val;
  va_start(val, format);
  static char buffer[SCREEN_WIDTH + 1];
  npf_vsnprintf(buffer, sizeof(buffer), format, val);
  va_end(val);

  // make sure we extend the length to fill the entire screen -  battery gauge
  size_t len = strlen(buffer);

  if (len <= maxLength) {
    memset(buffer + len, ' ', INDICATOR_BATTERY_GAUGE_X - len);
    buffer[maxLength] = '\0';
  } else {
    buffer[maxLength] = '\0';
  }

  DrawString(pos.x_, pos.y_, buffer, fBold);

  memset(buffer, CHAR(char_block_top_s), SCREEN_WIDTH);
  buffer[SCREEN_WIDTH] = 0;

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::Title::bg);
  DrawString(0, 1, buffer);
}

void View::drawRowNumbers(int x, int y, int start, int numRows, int limit, int altRowNumber) {
  SetBackgroundColor(Theme::View::bg);

  char row[3];

  for (int j = 0; j < numRows; j++) {
    int index = j + start;
    if (index < limit) {
      SetColor(Theme::View::index((index) % altRowNumber == 0));
    } else {
      SetColor(Theme::View::inactive);
    }
    byteToHexString(index, row);
    DrawString(x, y + j, row);
  }
}

void View::OnConfirmStopDialog(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_STOP) {
    Player::GetInstance()->Stop();
    v.ConfirmedStop(stopPlaybackSource_);
  }
}

void View::ConfirmedStop(Token sender) {
}

bool View::ConfirmStopPlayback(Token source) {
  if (!Player::GetInstance()->IsRunning()) {
    ConfirmedStop(source);
    return true;
  }

  stopPlaybackSource_ = source;
  MessageBox *mb = MessageBox::Create(*this, "Playback", "Not while playing", MBBF_OK | MBBF_STOP);
  DoModal(mb, ModalViewCallback::create<View, &View::OnConfirmStopDialog>(*this));

  return false;
}

const GUIRect View::GetFocusRect() {
  if (modalView_) {
    return modalView_->GetFocusRect();
  }

  return focusRect_;
}
