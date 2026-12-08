/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2024 xiphonics, inc.
 * Copyright (c) 2026 nILS Podewski
 *
 * This file was part of the picoTracker firmware
 * This file is part of the copingTracker firmware
 */

#include "SampleSlicesView.h"

#include "Application/AppWindow.h"
#include "Application/Instruments/InstrumentBank.h"
#include "Application/Instruments/SampleInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Model/Project.h"
#include "Application/Model/Song.h"
#include "Application/Player/Player.h"
#include "Application/Utils/ZeroCrossing.h"
#include "Application/Utils/char.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/ModalDialogs/SampleEditProgressModal.h"
#include "Application/Views/SampleEditorView.h"
#include "System/Console/Trace.h"
#include <algorithm>
#include <nanoprintf.h>

namespace {
constexpr uint16_t PreviewChannel = SONG_CHANNEL_COUNT - 1;
constexpr int32_t SliceXOffset = 0;
constexpr int32_t SliceYOffset = 2 * CHAR_HEIGHT;
} // namespace

SampleSlicesView::SampleSlicesView(GUIWindow &w, ViewData *data)
    : FieldView(w, data), sliceIndexVar_(Token::SampleInstrumentSlices, 0),
      sliceStartVar_(Token::SampleInstrumentStart, 0), sliceCountVar_(Token::SampleInstrumentMaxSlices, 4),
      instrument_(nullptr), instrumentIndex_(0), sampleSize_(0), graphFieldPos_(SliceXOffset, SliceYOffset),
      graphField_(graphFieldPos_, GraphField::BitmapWidth, GraphField::BitmapHeight), hadModal_(false),
      playKeyHeld_(false), previewActive_(false), previewNote_(SampleInstrument::SliceNoteBase),
      sys_(System::GetInstance()), previewStartMs_(0), previewStartSample_(0), previewEndSample_(0),
      previewDurationMs_(0.0f), previewPlayheadSample_(0), previewCursorVisible_(false) {
  sliceIndexVar_.AddObserver(*this);
  sliceStartVar_.AddObserver(*this);
  graphField_.SetShowBaseline(true);
}

SampleSlicesView::~SampleSlicesView() {
  stopPreview();
}

void SampleSlicesView::Reset() {
  stopPreview();
  instrument_ = nullptr;
  instrumentIndex_ = 0;
  sampleSize_ = 0;
  hadModal_ = false;
  playKeyHeld_ = false;
  previewActive_ = false;
  previewNote_ = SampleInstrument::SliceNoteBase;
  previewStartMs_ = 0;
  previewStartSample_ = 0;
  previewEndSample_ = 0;
  previewDurationMs_ = 0.0f;
  previewPlayheadSample_ = 0;
  previewCursorVisible_ = false;
  sliceIndexVar_.SetInt(0, false);
  sliceStartVar_.SetInt(0, false);
  sliceCountVar_.SetInt(4, false);
  graphField_.Reset();
  graphField_.SetShowBaseline(true);
  graphField_.SetMarkerCount(1 + SampleInstrument::MaxSlices);
}

void SampleSlicesView::OnFocus() {
  stopPreview();
  // coming back from the sample editor, which was opened on the project pool
  viewData_->isShowingSampleEditorProjectPool = false;
  instrumentIndex_ = static_cast<int32_t>(viewData_->currentInstrumentID_);
  instrument_ = currentInstrument();
  playKeyHeld_ = false;
  previewActive_ = false;
  sampleSize_ = 0;
  initialDraw_ = true;
  hadModal_ = false;
  previewStartMs_ = 0;
  previewStartSample_ = 0;
  previewEndSample_ = 0;
  previewDurationMs_ = 0.0f;
  previewPlayheadSample_ = 0;
  previewCursorVisible_ = false;
  clearWaveformRegion();
  graphField_.Reset();
  graphField_.SetShowBaseline(ETL_USING_BUILTIN_IS_TRIVIALLY_CONSTRUCTIBLE);

  if (instrument_) {
    SamplePool *pool = SamplePool::GetInstance();
    int32_t sampleIndex = instrument_->GetSampleIndex();
    if (sampleIndex >= 0) {
      if (SoundSource *source = pool->GetSource(sampleIndex)) {
        int32_t size = source->GetSize(0);
        sampleSize_ = (size > 0) ? static_cast<uint32_t>(size) : 0;
      }
    }
  }

  buildFieldLayout();

  // graphfield setup
  sliceIndexVar_.SetInt(0, false);
  sliceCountVar_.SetInt(definedSliceCount(), false);
  updateSliceSelectionFromInstrument();
  rebuildWaveform();
  graphField_.RequestFullRedraw();
  updateZoomLimits();
  updateZoomWindow();
  isDirty_ = true;
}

void SampleSlicesView::ButtonUp(ButtonMask button, ButtonMask mask) {
  if (playKeyHeld_ && button == BM_PLAY) {
    playKeyHeld_ = false;
    stopPreview();
    graphField_.RequestFullRedraw();
  }
  FieldView::ButtonUp(button, mask);
}

bool SampleSlicesView::NavigationDown(ButtonMask direction) {
  if (direction == BM_LEFT) {
    // Go back to sample browser NAV+LEFT
    stopPreview();
    Navigate(VT_INSTRUMENT, vtCollapse);
    return true;
  }
  if (direction == BM_RIGHT) {
    // NAV+RIGHT opens the sample editor with the sample of the instrument, NAV+LEFT there comes back here
    return showSampleEditor();
  }
  return false;
}

bool SampleSlicesView::showSampleEditor() {
  SamplePool *pool = SamplePool::GetInstance();
  if (!instrument_ || !pool) {
    return false;
  }
  int32_t sampleIndex = instrument_->GetSampleIndex();
  if (sampleIndex < 0 || sampleIndex >= pool->GetNameListSize()) {
    return false;
  }

  stopPreview();
  viewData_->sampleEditorFilename = pool->GetNameList()[sampleIndex];
  viewData_->isShowingSampleEditorProjectPool = true;
  SampleEditorView::SetSourceViewType(VT_SAMPLE_SLICES);
  Navigate(VT_SAMPLE_EDITOR, vtRevealFromCenter);
  return true;
}

void SampleSlicesView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  if (newButton == BM_NAV || (mask & BM_NAV)) {
    // For other NAV combinations, let parent handle it
    FieldView::ButtonDown(newButton, mask);
    return;
  }

  // EDIT + ENTER + LEFT / RIGHT: the slice point to the next zero crossing
  if ((newButton == BM_LEFT || newButton == BM_RIGHT) && mask == (BM_EDIT | BM_ENTER)) {
    moveSliceToZeroCrossing(newButton == BM_RIGHT ? +1 : -1);
    return;
  }

  if (mask == BM_EDIT) {
    if (newButton == BM_UP) {
      adjustZoom(+1);
      return;
    }

    if (newButton == BM_DOWN) {
      adjustZoom(-1);
      return;
    }

    if (newButton & (BM_LEFT | BM_RIGHT)) {
      uint32_t viewStart = graphField_.ViewStart();
      uint32_t viewEnd = graphField_.ViewEnd();
      uint32_t viewSpan = (viewEnd > viewStart) ? (viewEnd - viewStart) : 0;
      if (viewSpan == 0) {
        updateZoomWindow();
        viewStart = graphField_.ViewStart();
        viewEnd = graphField_.ViewEnd();
        viewSpan = (viewEnd > viewStart) ? (viewEnd - viewStart) : 0;
      }

      if (viewSpan > 0) {
        int32_t delta = 0;

        {
          // We allow single sample movement at max zoom level
          if (graphField_.ZoomLevel() >= graphField_.MaxZoomLevel()) {
            delta = 1;
          } else {
            delta = static_cast<int32_t>(std::max<uint32_t>(1, viewSpan / 64));
          }
          if (newButton == BM_LEFT) {
            delta = -delta;
          }
        }

        if (delta != 0) {
          int32_t start = sliceStartVar_.GetInt();
          int32_t newStart = start + delta;
          if (newStart < 0) {
            newStart = 0;
          }
          if (sampleSize_ > 0) {
            int32_t maxStart = static_cast<int32_t>(sampleSize_ - 1);
            if (newStart > maxStart) {
              newStart = maxStart;
            }
          }
          sliceStartVar_.SetInt(newStart);
          return;
        }
      }
      return;
    }
  }

  if (IsChord(newButton, mask, BM_PLAY)) {
    if (!playKeyHeld_) {
      startPreview();
      playKeyHeld_ = true;
      graphField_.RequestFullRedraw();
    }
    return;
  }

  FieldView::ButtonDown(newButton, mask);
}

void SampleSlicesView::DrawView() {
  // draw title
  DrawTitle(char_back_s " Sample Slicer");

  bool hasModal = HasModalView();

  if (!hasModal) {
    // only the text below the graph: the graph covers the rows above and is not redrawn with every DrawView, so
    // clearing its last text row wipes the bottom pixels of the waveform
    const int firstRowBelowGraph = (SliceYOffset + GraphField::BitmapHeight) / CHAR_HEIGHT;
    ClearTextRect(0, firstRowBelowGraph, SCREEN_WIDTH, SCREEN_HEIGHT - firstRowBelowGraph);
  }

  drawStatusLabels();
  drawHelpLegend();

  // draw UI labels
  char buffer[32];

  SetColor(Theme::View::fg);
  SetBackgroundColor(Theme::View::bg);

  // draw slice selection

  for (int s = 0; s < 16; ++s) {
    SetColor(graphField_.colorForIndex(s));
    DrawChar(2 * s, 12, 'A' + s);
  }

  if (hasModal) {
    // Modal text cleanup does not cover the graph bitmap area, so avoid
    // redrawing the graph field frame behind the modal.
    if (GetFocus() == 0 && !fieldList_.empty()) {
      SetFocus(*fieldList_.begin());
    }
    for (auto it = fieldList_.begin(); it != fieldList_.end(); ++it) {
      if (*it == &graphField_) {
        continue;
      }
      (*it)->Draw(w_);
    }
  } else {
    FieldView::Redraw();
  }

  // Draw waveform last: flush all text to LCD first so chargfx_draw_changed()
  // has no pending changes left that could overwrite the graphics layer.
  if (!hasModal) {
    ((AppWindow &)w_).Flush();
    drawWaveform();
  }
}

void SampleSlicesView::LoseFocus() {
  clearWaveformRegion();
}

void SampleSlicesView::drawStatusLabels() {
  char buffer[32];

  int slice = sliceIndexVar_.GetInt();
  int start = sliceStartVar_.GetInt();

  int x = graphField_.SampleToPixel(start);
  SetBackgroundColor(graphField_.colorForIndex(slice));
  SetColor(Theme::View::bg);
  DrawChar(x / CHAR_WIDTH, 10, 'A' + slice);

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::fg);

  DrawString(0, 16, "End");
  DrawString(0, 18, "Max. slices");

  npf_snprintf(buffer, sizeof(buffer), "Slice     %c=", 'A' + slice);
  DrawString(0, 14, buffer);

  npf_snprintf(buffer, sizeof(buffer), "Start  %08x", start);
  DrawString(0, 15, buffer);

  npf_snprintf(buffer, sizeof(buffer), "End    %08x", sliceEndForIndex(static_cast<size_t>(slice), start));
  DrawString(0, 16, buffer);

  npf_snprintf(buffer, sizeof(buffer), "Zoom    %02dx/%02dx", graphField_.ZoomLevel() + 1,
               graphField_.MaxZoomLevel() + 1);
  DrawString(0, 17, buffer);
}

void SampleSlicesView::drawHelpLegend() {
  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::inactive);

  DrawString(16, SCREEN_HEIGHT - 10, "Preview        " char_button_play_s);
  DrawString(16, SCREEN_HEIGHT - 9, "Zoom       " char_button_edit_s "+" char_button_up_s "/" char_button_down_s);
  DrawString(16, SCREEN_HEIGHT - 8, "Move slice " char_button_edit_s "+" char_button_left_s "/" char_button_right_s);
  DrawString(16, SCREEN_HEIGHT - 7,
             char_indicator_ellipsis_s "to zero " char_button_enter_s "+" char_button_edit_s "+" char_button_left_s
                                       "/" char_button_right_s);
  DrawString(16, SCREEN_HEIGHT - 6, "Edit Sample  " char_button_nav_s "+" char_button_right_s);
  DrawString(16, SCREEN_HEIGHT - 5, "Exit         " char_button_nav_s "+" char_button_left_s);
}

void SampleSlicesView::AnimationUpdate() {
  ScreenView::AnimationUpdate();

  if (previewActive_ && previewCursorVisible_ && previewDurationMs_ > 0.0f) {
    uint32_t nowMs = sys_ ? sys_->Millis() : 0;
    uint32_t elapsedMs = nowMs - previewStartMs_;
    if (static_cast<float>(elapsedMs) >= previewDurationMs_) {
      previewCursorVisible_ = false;
      isDirty_ = true;
    } else {
      float fraction = static_cast<float>(elapsedMs) / previewDurationMs_;
      uint32_t span = (previewEndSample_ > previewStartSample_) ? (previewEndSample_ - previewStartSample_) : 0;
      previewPlayheadSample_ = previewStartSample_ + static_cast<uint32_t>(fraction * static_cast<float>(span));
      isDirty_ = true;
    }
    ((AppWindow &)w_).SetDirty();
  }

  bool hasModal = HasModalView();

  if (hadModal_ && !hasModal) {
    graphField_.RequestFullRedraw();
    isDirty_ = true;
  }

  if (initialDraw_) {
    graphField_.RequestFullRedraw();
    isDirty_ = true;
    initialDraw_ = false;
  }

  // waveform always needs redrawing when previewing
  if (!hasModal && (previewActive_ || previewCursorVisible_)) {
    drawWaveform();
  }

  hadModal_ = hasModal;
}

void SampleSlicesView::Update(Observable &o, I_ObservableData *d) {
  if (!hasFocus_) {
    return;
  }

  uintptr_t token = (uintptr_t)d;

  switch (token) {

    case Token::SampleInstrumentSlices:
      handleSliceSelectionChange();
      ((AppWindow &)w_).SetDirty();
      break;

    case Token::SampleInstrumentStart:
      applySliceStart(static_cast<uint32_t>(sliceStartVar_.GetInt()));
      isDirty_ = true;
      ((AppWindow &)w_).SetDirty();
      break;

    case Token::SampleInstrumentMaxSlices:
      limitSliceCount();
      break;

    case Token::ActionAutoSlice:
      if (instrument_ && instrument_->HasSlicesForPlayback()) {
        MessageBox *mb = MessageBox::Create(*this, "Slices", "Replace current slices?", MBBF_YES | MBBF_NO);
        DoModal(mb, ModalViewCallback::create<&SampleSlicesView::AutoSliceConfirmCallback>());
      } else {
        showAutoSliceModeBox();
      }
      break;

    case Token::ActionSlicingRevert:
      if (instrument_ && instrument_->HasSlicesForPlayback()) {
        MessageBox *mb = MessageBox::Create(*this, "Slices", "Reset all slices?", MBBF_YES | MBBF_NO);
        DoModal(mb, ModalViewCallback::create<&SampleSlicesView::ResetSlicesConfirmCallback>());
      } else {
        resetSlices();
      }
      break;

    default:
      break;
  }
}

void SampleSlicesView::buildFieldLayout() {
  for (auto &f : intVarField_) {
    f.RemoveObserver(*this);
  }

  ForgetFocus();
  fieldList_.clear();
  intVarField_.clear();
  actionField_.clear();

  GUIPoint position;

  position.x_ = 12;
  position.y_ = 14;
  intVarField_.emplace_back(position, sliceIndexVar_, ":%2d", 0, static_cast<int32_t>(SampleInstrument::MaxSlices) - 1,
                            1, 4);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.x_ = 12;
  position.y_ = 18;
  intVarField_.emplace_back(position, sliceCountVar_, ":%2d", 1, static_cast<int32_t>(SampleInstrument::MaxSlices), 1,
                            4);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  // the maximum number of slices is a plain variable, the field tells when it is changed
  intVarField_.back().AddObserver(*this);

  position.x_ = 1;
  position.y_ = 23;
  actionField_.emplace_back("Reset", Token::ActionSlicingRevert, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);

  position.x_ += 7;
  actionField_.emplace_back("Auto slice", Token::ActionAutoSlice, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);

  SetFocus(&graphField_);
}

void SampleSlicesView::rebuildWaveform() {
  graphField_.InvalidateWaveform();
  graphField_.BeginWaveformBuild();

  if (!instrument_ || !refreshSampleSize() || sampleSize_ == 0 || graphField_.ViewEnd() <= graphField_.ViewStart()) {
    graphField_.FinalizeWaveformBuild();
    return;
  }

  SamplePool *pool = SamplePool::GetInstance();
  int32_t sampleIndex = instrument_->GetSampleIndex();
  SoundSource *source = pool->GetSource(sampleIndex);
  if (!source || sampleIndex < 0) {
    graphField_.FinalizeWaveformBuild();
    return;
  }

  int32_t channels = source->GetChannelCount(0);
  int16_t *samples = static_cast<int16_t *>(source->GetSampleBuffer(0));
  if (!samples) {
    graphField_.FinalizeWaveformBuild();
    return;
  }

  uint32_t viewStart = graphField_.ViewStart();
  uint32_t viewEnd = graphField_.ViewEnd();
  for (uint32_t i = viewStart; i < viewEnd; ++i) {
    int16_t value = samples[i * channels];
    graphField_.AccumulateSample(i, value);
  }

  graphField_.FinalizeWaveformBuild();
}

void SampleSlicesView::clearSliceMarkers() {
  updateSliceSelectionFromInstrument();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void SampleSlicesView::updateSliceMarkers() {
  if (!instrument_ || sampleSize_ == 0) {
    clearSliceMarkers();
    return;
  }

  // update all markers
  for (size_t i = 0; i < SampleInstrument::MaxSlices; ++i) {
    // no slice
    if (!instrument_->IsSliceDefined(i)) {
      graphField_.SetMarker(i, -1, false);
      continue;
    }

    // start == 0
    uint32_t start = instrument_->GetSlicePoint(i);
    if (i == 0 && start == 0 && !instrument_->HasSlicesForPlayback()) {
      graphField_.SetMarker(i, 0, false);
      continue;
    }

    // regular slice
    graphField_.SetMarker(i, start, true);
  }
}

void SampleSlicesView::drawWaveform() {
  Trace::Log("DEBUG", "Draw Waveform");

  if (!graphField_.WaveformValid()) {
    rebuildWaveform();
  }

  // Set marker count before updating markers so resetMarkerCache() doesn't wipe them
  graphField_.SetMarkerCount(SampleInstrument::MaxSlices + 1);
  updateSliceMarkers();

  size_t playheadIndex = SampleInstrument::MaxSlices;
  if (previewCursorVisible_) {
    graphField_.SetMarker(playheadIndex, previewPlayheadSample_, true);
  } else {
    graphField_.SetMarker(playheadIndex, 0, false);
  }

  graphField_.DrawGraph(*this);
}

void SampleSlicesView::clearWaveformRegion() {
  // Clear the entire waveform graphics area by drawing it with background color
  GUIRect rect(graphFieldPos_.x_, graphFieldPos_.y_, GraphField::BitmapWidth, GraphField::BitmapHeight);
  DrawRect(rect, Theme::View::bg);

  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

SampleInstrument *SampleSlicesView::currentInstrument() {
  if (!viewData_ || !viewData_->project_) {
    return nullptr;
  }

  InstrumentBank *bank = viewData_->project_->GetInstrumentBank();
  if (!bank) {
    return nullptr;
  }

  I_Instrument *instr = bank->GetInstrument(viewData_->currentInstrumentID_);
  if (!instr || instr->GetType() != IT_SAMPLE) {
    return nullptr;
  }
  return static_cast<SampleInstrument *>(instr);
}

void SampleSlicesView::updateSliceSelectionFromInstrument() {
  if (!instrument_) {
    sliceStartVar_.SetInt(0, false);
    return;
  }

  int32_t index = sliceIndexVar_.GetInt();
  if (index < 0) {
    index = 0;
  }
  if (index >= static_cast<int32_t>(SampleInstrument::MaxSlices)) {
    index = static_cast<int32_t>(SampleInstrument::MaxSlices) - 1;
  }

  size_t sliceIndex = static_cast<size_t>(index);
  uint32_t start = instrument_->GetSlicePoint(sliceIndex);
  if (start == 0 && index > 0) {
    for (int32_t i = index - 1; i >= 0; --i) {
      uint32_t prev = instrument_->GetSlicePoint(static_cast<size_t>(i));
      if (prev > 0) {
        start = prev;
        break;
      }
      if (i == 0 && instrument_->HasSlicesForPlayback()) {
        start = 0;
        break;
      }
    }
  }
  sliceStartVar_.SetInt(static_cast<int32_t>(start), false);
}

void SampleSlicesView::applySliceStart(uint32_t start) {
  if (!instrument_) {
    return;
  }

  size_t index = static_cast<size_t>(sliceIndexVar_.GetInt());
  instrument_->SetSlicePoint(index, start);
  uint32_t stored = instrument_->GetSlicePoint(index);

  if (stored != start) {
    sliceStartVar_.SetInt(static_cast<int32_t>(stored), false);
  }

  // slice 0 at the very start is only shown once another slice exists, so all markers are refreshed
  updateSliceMarkers();

  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
    isDirty_ = true;
  } else {
    graphField_.DrawMarkers(*this);
  }
}

void SampleSlicesView::autoSliceEvenly() {
  if (!instrument_) {
    return;
  }
  if (!refreshSampleSize()) {
    return;
  }
  int32_t count = sliceCountVar_.GetInt();
  if (count < 1) {
    return;
  }
  if (count > static_cast<int32_t>(SampleInstrument::MaxSlices)) {
    count = static_cast<int32_t>(SampleInstrument::MaxSlices);
  }
  instrument_->ClearSlices();
  if (count > 1) {
    for (int32_t i = 0; i < count; ++i) {
      uint32_t start = (static_cast<uint64_t>(sampleSize_) * static_cast<uint64_t>(i)) / static_cast<uint32_t>(count);
      instrument_->SetSlicePoint(static_cast<size_t>(i), start);
    }
  }
  updateSliceSelectionFromInstrument();
  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
  }
  graphField_.RequestFullRedraw();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void SampleSlicesView::showAutoSliceModeBox() {
  MessageBox *mb = MessageBox::Create(*this, "Auto slice", "Use the SmartSlicer to slice", "at silences in the sample?",
                                      MBBF_YES | MBBF_NO, MBBF_YES);
  DoModal(mb, ModalViewCallback::create<&SampleSlicesView::AutoSliceModeCallback>());
}

void SampleSlicesView::startSilenceSlice() {
  if (!instrument_ || !refreshSampleSize()) {
    return;
  }

  SoundSource *source = SamplePool::GetInstance()->GetSource(instrument_->GetSampleIndex());
  if (!source) {
    return;
  }

  const int16_t *samples = static_cast<const int16_t *>(source->GetSampleBuffer(0));
  const uint32_t channels = static_cast<uint32_t>(std::max<int32_t>(1, source->GetChannelCount(0)));
  const int32_t rate = source->GetSampleRate(0);
  if (!samples || rate <= 0) {
    return;
  }

  if (!silenceAction_.Begin(samples, sampleSize_, channels, static_cast<uint32_t>(rate), SampleInstrument::MaxSlices)) {
    return;
  }

  SampleEditProgressModal *progress = SampleEditProgressModal::Create(
      *this, "Auto slice", "Finding silences" char_indicator_ellipsis_s, silenceAction_);
  // Modal cannot properly draw over the waveform gfx area
  clearWaveformRegion();
  DoModal(progress, ModalViewCallback::create<&SampleSlicesView::SilenceSliceFinishedCallback>());
}

void SampleSlicesView::finishSilenceSlice() {
  // cancelled or failed: the slices stay as they are
  if (!silenceAction_.Success()) {
    clearAfterModal(*this);
    return;
  }
  const uint32_t count = silenceAction_.PointCount();
  if (count < 2) {
    MessageBox *mb = MessageBox::Create(*this, "Auto slice", "No silences found", MBBF_OK);
    DoModal(mb, ModalViewCallback::create<&SampleSlicesView::NoSilenceFoundCallback>());
    return;
  }
  instrument_->ClearSlices();
  for (uint32_t i = 0; i < count; ++i) {
    instrument_->SetSlicePoint(static_cast<size_t>(i), silenceAction_.Point(i));
  }
  sliceCountVar_.SetInt(static_cast<int32_t>(count), false);
  updateSliceSelectionFromInstrument();
  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
  }
  graphField_.RequestFullRedraw();
  clearAfterModal(*this);
}

bool SampleSlicesView::refreshSampleSize() {
  sampleSize_ = 0;
  if (!instrument_) {
    graphField_.SetSampleSize(0);
    return false;
  }
  SamplePool *pool = SamplePool::GetInstance();
  int32_t sampleIndex = instrument_->GetSampleIndex();
  if (sampleIndex < 0) {
    graphField_.SetSampleSize(0);
    return false;
  }
  SoundSource *source = pool->GetSource(sampleIndex);
  if (!source) {
    graphField_.SetSampleSize(0);
    return false;
  }
  int32_t size = source->GetSize(0);
  sampleSize_ = (size > 0) ? static_cast<uint32_t>(size) : 0;
  graphField_.SetSampleSize(sampleSize_);
  return sampleSize_ > 0;
}

void SampleSlicesView::clearAfterModal(View &view) {
  view.ClearTextRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void SampleSlicesView::AutoSliceConfirmCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<SampleSlicesView &>(v);
  self.clearAfterModal(v);

  if (dialog.GetReturnCode() == MBL_YES) {
    self.showAutoSliceModeBox();
  }
}

void SampleSlicesView::AutoSliceModeCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<SampleSlicesView &>(v);
  const int code = dialog.GetReturnCode();
  if (code == MBL_YES) {
    // straight on to the progress dialog, the screen is cleared when that one is done
    self.startSilenceSlice();
    return;
  }
  self.clearAfterModal(v);
  if (code == MBL_NO) {
    self.autoSliceEvenly();
  }
}

void SampleSlicesView::SilenceSliceFinishedCallback(View &v, ModalView &) {
  static_cast<SampleSlicesView &>(v).finishSilenceSlice();
}

void SampleSlicesView::NoSilenceFoundCallback(View &v, ModalView &) {
  static_cast<SampleSlicesView &>(v).clearAfterModal(v);
}

void SampleSlicesView::ResetSlicesConfirmCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<SampleSlicesView &>(v);
  self.clearAfterModal(v);

  if (dialog.GetReturnCode() == MBL_YES) {
    self.resetSlices();
  }
}

void SampleSlicesView::updateZoomLimits() {
  graphField_.SetSampleSize(sampleSize_);
}

bool SampleSlicesView::updateZoomWindow() {
  bool changed = graphField_.UpdateZoomWindow(selectedSliceStart());
  return changed;
}

void SampleSlicesView::adjustZoom(int32_t delta) {
  if (sampleSize_ == 0) {
    return;
  }
  if (graphField_.AdjustZoom(delta, selectedSliceStart())) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
    isDirty_ = true;
    ((AppWindow &)w_).SetDirty();
  }
}

void SampleSlicesView::startPreview() {
  if (!hasInstrumentSample()) {
    return;
  }

  stopPreview();

  uint32_t startSample = selectedSliceStart();
  uint32_t endSample = sliceEndForIndex(static_cast<size_t>(sliceIndexVar_.GetInt()), startSample);
  if (endSample <= startSample && sampleSize_ > 0) {
    endSample = sampleSize_ - 1;
  }

  uint8_t note = static_cast<uint8_t>(SampleInstrument::SliceNoteBase + sliceIndexVar_.GetInt());
  if (instrument_ && !instrument_->HasSlicesForPlayback()) {
    // For samples  that have no stored slice points yet, triggering a
    // slice note in that state is interpreted as a pitched note, which makes
    // preview play at the wrong speed because for slices we set the "root note"
    // to C2 for the first slice when we enter the slicer
    Variable *rootNoteVar = instrument_->FindVariable(Token::SampleInstrumentRootNote);
    note = static_cast<uint8_t>(rootNoteVar->GetInt());
  }

  Player::GetInstance()->PlayNote(static_cast<uint16_t>(instrumentIndex_), PreviewChannel, note, 0x7F);
  previewNote_ = note;
  previewActive_ = true;
  previewStartSample_ = startSample;
  previewEndSample_ = endSample;
  previewPlayheadSample_ = startSample;

  float durationMs = 0.0f;
  if (instrument_) {
    SamplePool *pool = SamplePool::GetInstance();
    int32_t sampleIndex = instrument_->GetSampleIndex();
    if (sampleIndex >= 0) {
      if (SoundSource *source = pool->GetSource(sampleIndex)) {
        int32_t sampleRate = source->GetSampleRate(note);
        if (sampleRate > 0 && endSample > startSample) {
          uint32_t frames = endSample - startSample;
          durationMs = (static_cast<float>(frames) * 1000.0f) / static_cast<float>(sampleRate);
        }
      }
    }
  }
  previewDurationMs_ = durationMs;
  previewStartMs_ = sys_ ? sys_->Millis() : 0;
  previewCursorVisible_ = (previewDurationMs_ > 0.0f);
}

void SampleSlicesView::stopPreview() {
  if (!previewActive_) {
    return;
  }
  Player::GetInstance()->StopNote(static_cast<unsigned short>(instrumentIndex_), PreviewChannel);
  previewActive_ = false;
  previewCursorVisible_ = false;
  graphField_.RequestFullRedraw();
}

void SampleSlicesView::handleSliceSelectionChange() {
  updateSliceSelectionFromInstrument();

  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
  }

  int count = sliceIndexVar_.GetInt();
  if (count > sliceCountVar_.GetInt() - 1) {
    sliceCountVar_.SetInt(sliceIndexVar_.GetInt(), false);
  }

  isDirty_ = true;
}

void SampleSlicesView::limitSliceCount() {
  if (!instrument_) {
    return;
  }

  const int32_t count =
      std::clamp<int32_t>(sliceCountVar_.GetInt(), 1, static_cast<int32_t>(SampleInstrument::MaxSlices));
  instrument_->ClearSlicesFrom(static_cast<size_t>(count));

  // the selected slice may be one of them, and the markers of the others are gone
  updateSliceSelectionFromInstrument();
  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
  }
  graphField_.RequestFullRedraw();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void SampleSlicesView::moveSliceToZeroCrossing(int direction) {
  if (!hasInstrumentSample()) {
    return;
  }

  SoundSource *source = SamplePool::GetInstance()->GetSource(instrument_->GetSampleIndex());
  if (!source) {
    return;
  }
  const int16_t *samples = static_cast<const int16_t *>(source->GetSampleBuffer(0));
  if (!samples) {
    return;
  }
  const uint32_t channels = static_cast<uint32_t>(std::max<int32_t>(1, source->GetChannelCount(0)));

  const uint32_t current = selectedSliceStart();
  uint32_t target = 0;
  if (!ZeroCrossing::Find(samples, sampleSize_, channels, current, direction, target)) {
    // no other zero crossing: the end of the sample on that side
    target = (direction > 0) ? sampleSize_ - 1 : 0;
  }
  if (target == current) {
    return;
  }

  // Moving to the right the instrument pushes the slice points behind it along (SetSlicePoint). To the left the
  // slice points before it that it passes pile up on the new position as well. They are lowered from the first one
  // that is passed, so every one stays behind the one before it.
  if (direction < 0) {
    const size_t index = static_cast<size_t>(sliceIndexVar_.GetInt());
    size_t first = index;
    while (first > 0 && instrument_->GetSlicePoint(first - 1) > target) {
      first--;
    }
    for (size_t i = first; i < index; ++i) {
      instrument_->SetSlicePoint(i, target);
    }
  }

  // as every other move of the slice point: the variable applies it (applySliceStart)
  sliceStartVar_.SetInt(static_cast<int32_t>(target));
}

uint32_t SampleSlicesView::selectedSliceStart() {
  int32_t start = sliceStartVar_.GetInt();
  if (start < 0) {
    return 0;
  }
  return static_cast<uint32_t>(start);
}

uint32_t SampleSlicesView::sliceEndForIndex(size_t index, uint32_t start) const {
  if (!instrument_ || sampleSize_ == 0) {
    return 0;
  }
  uint32_t end = sampleSize_ > 0 ? sampleSize_ - 1 : 0;
  for (size_t i = index + 1; i < SampleInstrument::MaxSlices; ++i) {
    if (!instrument_->IsSliceDefined(i)) {
      continue;
    }
    uint32_t nextStart = instrument_->GetSlicePoint(i);
    if (nextStart > start) {
      end = nextStart;
      break;
    }
  }
  return end;
}

bool SampleSlicesView::hasInstrumentSample() const {
  return instrument_ && instrument_->GetSampleIndex() >= 0 && sampleSize_ > 0;
}

int32_t SampleSlicesView::definedSliceCount() const {
  int32_t count = 0;
  if (instrument_) {
    for (size_t i = 0; i < SampleInstrument::MaxSlices; ++i) {
      if (instrument_->IsSliceDefined(i)) {
        count++;
      }
    }
  }
  // the count field starts at 1 (no slicing)
  return count < 1 ? 1 : count;
}

void SampleSlicesView::resetSlices() {
  if (!instrument_) {
    return;
  }

  instrument_->ClearSlices();
  sliceCountVar_.SetInt(1, false);
  sliceIndexVar_.SetInt(0, false);

  updateSliceSelectionFromInstrument();
  if (updateZoomWindow()) {
    graphField_.InvalidateWaveform();
  }
  updateSliceMarkers();
  graphField_.RequestFullRedraw();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}
