/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RomplerPresetView.h"

#include "Application/AppWindow.h"
#include "Application/Instruments/GMBank.h"
#include "Application/Instruments/InstrumentBank.h"
#include "Application/Instruments/RomplerInstrument/RomplerInstrument.h"
#include "Application/Model/Project.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include <algorithm>
#include <nanoprintf.h>

// the list starts below the title bar and ends above the last row
static constexpr size_t PresetPageSize = SCREEN_HEIGHT - 4;

ViewType RomplerPresetView::returnView_ = VT_ROMPLER_EDIT;

RomplerPresetView::RomplerPresetView(GUIWindow &w, ViewData *viewData)
    : ListView(w, viewData, this, this, PresetPageSize), pendingPreset_(NO_GM_INSTRUMENT) {
}

RomplerPresetView::~RomplerPresetView() {
}

RomplerInstrument *RomplerPresetView::currentInstrument() {
  if (!viewData_ || !viewData_->project_) {
    return nullptr;
  }
  InstrumentBank *bank = viewData_->project_->GetInstrumentBank();
  return bank ? AsRompler(bank->GetInstrument(viewData_->currentInstrumentID_)) : nullptr;
}

void RomplerPresetView::OnFocus() {
  ListView::OnFocus();
  pendingPreset_ = NO_GM_INSTRUMENT;
  topIndex_ = 0;
  currentIndex_ = 0;
  // the list starts on the preset the instrument plays
  RomplerInstrument *instrument = currentInstrument();
  if (instrument) {
    SetCurrentIndex(static_cast<size_t>(std::max(0, instrument->GetPreset())));
  }
  isDirty_ = true;
}

void RomplerPresetView::DrawView() {
  Clear();
  DrawTitle(char_back_s " GM Preset");
  ListView::DrawView();
}

bool RomplerPresetView::NavigationDown(ButtonMask direction) {
  if (direction == BM_LEFT) {
    goBack();
    return true;
  }
  return false;
}

void RomplerPresetView::goBack() {
  Navigate(returnView_, vtCollapse);
}

/******************************************************************************
 * data source                                                                *
 ******************************************************************************/

size_t RomplerPresetView::GetItemCount() const {
  return static_cast<size_t>(std::max(0, GMBank::presetCount()));
}

void RomplerPresetView::PrepareItemDrawing(int index, bool isSelected, Color *fg, Color *bg, char *buffer,
                                           size_t bufferSize) {
  *fg = Theme::View::Selection::fg(isSelected);
  *bg = Theme::View::Selection::bg(isSelected);

  // the presets that only play read-only are marked with a lock
  const bool readOnly = RomplerInstrument::PresetRunCount(index) > RomplerInstrument::SlotCount;
  char label[LIST_VIEW_LINE_LENGTH + 1];
  npf_snprintf(buffer, bufferSize, "%3d %s%-*.*s", index, readOnly ? char_symbol_lock_s " " : "  ",
               LIST_VIEW_LINE_LENGTH - 6, LIST_VIEW_LINE_LENGTH - 6, GMBank::nameForPreset(index));
}

void RomplerPresetView::DrawItem(int x, int y, int index, bool isSelected, Color fg, Color bg, const char *buffer) {
  (void)index;
  (void)isSelected;
  (void)fg;
  (void)bg;
  DrawString(x, y, buffer);
}

const char *RomplerPresetView::GetEmptyStateMessage() const {
  return "No presets installed";
}

/******************************************************************************
 * selection                                                                  *
 ******************************************************************************/

void RomplerPresetView::OnItemSelected(int index, int selectedTab) {
  (void)selectedTab;
  RomplerInstrument *instrument = currentInstrument();
  if (!instrument || index < 0) {
    return;
  }
  // what the instrument has goes, ask first unless it is new
  if (instrument->HasData()) {
    pendingPreset_ = index;
    MessageBox *mb =
        MessageBox::Create(*this, "Preset", "All samples will be", "overridden, continue?", MBBF_YES_NO);
    DoModal(mb, ModalViewCallback::create<&RomplerPresetView::ConfirmCallback>());
    return;
  }
  applyPreset(index);
}

void RomplerPresetView::ConfirmCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<RomplerPresetView &>(v);
  const int preset = self.pendingPreset_;
  self.pendingPreset_ = NO_GM_INSTRUMENT;
  if (dialog.GetReturnCode() == MBL_YES) {
    self.applyPreset(preset);
    return;
  }
  // the list is drawn again where the dialog was
  self.ClearTextRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
  self.isDirty_ = true;
  ((AppWindow &)self.w_).SetDirty();
}

void RomplerPresetView::applyPreset(int preset) {
  RomplerInstrument *instrument = currentInstrument();
  if (!instrument || preset < 0) {
    return;
  }
  instrument->ApplyPreset(preset);
  // the editor starts on the first slot of the new setup
  viewData_->romplerPresetApplied = true;
  goBack();
}
