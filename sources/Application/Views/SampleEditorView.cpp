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

#include "SampleEditorView.h"
#include "Application/AppWindow.h"
#include "Application/Instruments/SampleEditAction.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Instruments/WavFileWriter.h"
#include "Application/Instruments/WavHeader.h"
#include "Application/Model/Config.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Player/Player.h"
#include "Application/Utils/ZeroCrossing.h"
#include "Application/Utils/char.h"
#include "BaseClasses/UIHexVarField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UIStaticField.h"
#include "Foundation/Types/Types.h"
#include "ModalDialogs/MessageBox.h"
#include "ModalDialogs/SampleEditProgressModal.h"
#include "Services/Midi/MidiService.h"
#include "System/Console/Trace.h"
#include "System/FileSystem/FileSystem.h"
#include "System/Profiler/Profiler.h"
#include "UIController.h"
#include "ViewUtils.h"
#include "config/AudioConstants.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <nanoprintf.h>

// Initialize static member
ViewType SampleEditorView::sourceViewType_ = VT_SONG;

constexpr const char *const sampleEditOperationNames[] = {"Trim", "Peak Normalize"};
constexpr const char *const sampleEditMarkerNames[] = {"Start", "End"};
constexpr uint32_t sampleEditOperationCount = sizeof(sampleEditOperationNames) / sizeof(sampleEditOperationNames[0]);
constexpr etl::string_view kSampleEditTempLeafName = ".sample_tmp.wav";
constexpr etl::string_view kSampleEditBackupLeafName = ".sample_tmp_bak.wav";

constexpr int32_t GraphXOffset = 0;
constexpr int32_t GraphYOffset = 2 * CHAR_HEIGHT;

SampleEditorView::SampleEditorView(GUIWindow &w, ViewData *data)
    : FieldView(w, data), fullWaveformRedraw_(false), isPlaying_(false), isSingleCycle_(false), playKeyHeld_(false),
      playbackPosition_(0.0f), playbackStartFrame_(0), lastAnimationTime_(0), sys_(System::GetInstance()),
      startVar_(Token::VarSampleEditStart, 0), endVar_(Token::VarSampleEditEnd, 0),
      // bit of a hack to use InstrumentName but we never actually persist this
      // in any config file here
      filenameVar_(Token::InstrumentName, ""),
      operationVar_(Token::VarSampleEditOperation, sampleEditOperationNames, sampleEditOperationCount,
                    static_cast<int>(SampleEditOperation::Trim)),
      markerVar_(Token::VarSampleEditMarker, sampleEditMarkerNames, 2, 0), win(w),
      graphFieldPos_(GraphXOffset, GraphYOffset),
      graphField_(graphFieldPos_, GraphField::BitmapWidth, GraphField::BitmapHeight) {
  assignWorkingFilename();
  graphField_.SetShowBaseline(true);
  // the start, the end and the playhead
  graphField_.SetMarkerCount(3);
}

SampleEditorView::~SampleEditorView() {
}

void SampleEditorView::Reset() {
  fullWaveformRedraw_ = false;
  isPlaying_ = false;
  isSingleCycle_ = false;
  playKeyHeld_ = false;
  playbackPosition_ = 0.0f;
  playbackStartFrame_ = 0;
  lastAnimationTime_ = 0;
  start_ = 0;
  end_ = 0;
  tempSampleSize_ = 0;
  headerInfo_ = WavHeaderInfo{};
  headerValid_ = false;
  filename.clear();
  filenameVar_.SetString("", false);
  workingFilename_.clear();
  hasWorkingCopy_ = false;
  graphField_.Reset();
  graphField_.SetShowBaseline(true);
  graphField_.SetMarkerCount(3);
  selectedMarker_ = MarkerStart;
  markerVar_.SetInt(0, false);

  ForgetFocus();
  fieldList_.clear();
  intVarField_.clear();
  actionField_.clear();
  nameTextField_.clear();
}

// Static method to set the source view type before opening SampleEditorView
void SampleEditorView::SetSourceViewType(ViewType vt) {
  sourceViewType_ = vt;
}

void SampleEditorView::assignWorkingFilename() {
  if (!buildSiblingPath(viewData_->sampleEditorFilename, kSampleEditTempLeafName, workingFilename_)) {
    Trace::Error("SampleEditorView: Failed creating temp filename from %s", viewData_->sampleEditorFilename.c_str());
  }
}

bool SampleEditorView::buildSiblingPath(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &srcFilename,
                                        etl::string_view siblingName,
                                        etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &outFilename) const {
  outFilename.clear();
  if (srcFilename.empty() || siblingName.empty()) {
    return false;
  }

  size_t slashPos = srcFilename.size();
  for (size_t i = srcFilename.size(); i > 0; --i) {
    if (srcFilename[i - 1] == '/') {
      slashPos = i - 1;
      break;
    }
  }

  if (slashPos == srcFilename.size()) {
    outFilename.append(siblingName.data(), siblingName.size());
  } else if (slashPos == 0) {
    outFilename.append("/");
    outFilename.append(siblingName.data(), siblingName.size());
  } else {
    outFilename = srcFilename.substr(0, slashPos);
    outFilename.append("/");
    outFilename.append(siblingName.data(), siblingName.size());
  }

  if (outFilename.is_truncated()) {
    outFilename.clear();
    return false;
  }
  return true;
}

const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &SampleEditorView::activeFilename() const {
  return hasWorkingCopy_ ? workingFilename_ : viewData_->sampleEditorFilename;
}

// Checks the names and clears a stale temp file; the copy itself is a CopyAction run by a progress dialog
bool SampleEditorView::prepareWorkingCopyTarget() {
  auto fs = FileSystem::GetInstance();

  if (viewData_->sampleEditorFilename.empty()) {
    Trace::Error("SampleEditorView: No source file available");
    return false;
  }

  if (workingFilename_.empty()) {
    assignWorkingFilename();
  }
  if (workingFilename_.empty()) {
    Trace::Error("SampleEditorView: Could not prepare temp filename");
    return false;
  }
  if (workingFilename_ == viewData_->sampleEditorFilename) {
    Trace::Error("SampleEditorView: Temp filename conflicts with source file %s", workingFilename_.c_str());
    return false;
  }

  if (fs->exists(workingFilename_.c_str()) && !fs->DeleteFile(workingFilename_.c_str())) {
    Trace::Error("SampleEditorView: Failed deleting stale temp file %s", workingFilename_.c_str());
    return false;
  }
  return true;
}

void SampleEditorView::discardWorkingCopy() {
  auto fs = FileSystem::GetInstance();
  if (!fs || workingFilename_.empty()) {
    hasWorkingCopy_ = false;
    return;
  }

  if (fs->exists(workingFilename_.c_str()) && !fs->DeleteFile(workingFilename_.c_str())) {
    Trace::Error("SampleEditorView: Failed deleting temp file %s", workingFilename_.c_str());
  }

  hasWorkingCopy_ = false;
}

bool SampleEditorView::commitWorkingCopy(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &targetFilename) {
  auto fs = FileSystem::GetInstance();

  if (!hasWorkingCopy_) {
    return true;
  }

  const bool commitToOriginal = (targetFilename == viewData_->sampleEditorFilename);
  if (commitToOriginal) {
    etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> backupFilename;
    if (!buildSiblingPath(targetFilename, kSampleEditBackupLeafName, backupFilename)) {
      Trace::Error("SampleEditorView: Failed creating backup filename for %s", targetFilename.c_str());
      return false;
    }
    if (backupFilename == targetFilename || backupFilename == workingFilename_) {
      Trace::Error("SampleEditorView: Backup filename conflicts for %s", targetFilename.c_str());
      return false;
    }
    if (fs->exists(backupFilename.c_str()) && !fs->DeleteFile(backupFilename.c_str())) {
      Trace::Error("SampleEditorView: Failed deleting stale backup file %s", backupFilename.c_str());
      return false;
    }

    bool movedOriginalToBackup = false;
    if (fs->exists(targetFilename.c_str())) {
      if (!fs->MoveFile(targetFilename.c_str(), backupFilename.c_str())) {
        Trace::Error("SampleEditorView: Failed moving original file to backup %s"
                     " -> %s",
                     targetFilename.c_str(), backupFilename.c_str());
        return false;
      }
      movedOriginalToBackup = true;
    }

    if (!fs->MoveFile(workingFilename_.c_str(), targetFilename.c_str())) {
      Trace::Error("SampleEditorView: Failed moving temp file %s -> %s", workingFilename_.c_str(),
                   targetFilename.c_str());
      if (movedOriginalToBackup && !fs->MoveFile(backupFilename.c_str(), targetFilename.c_str())) {
        Trace::Error("SampleEditorView: Failed restoring original file from %s", backupFilename.c_str());
      }
      return false;
    }

    if (movedOriginalToBackup && fs->exists(backupFilename.c_str()) && !fs->DeleteFile(backupFilename.c_str())) {
      Trace::Error("SampleEditorView: Failed deleting backup file %s", backupFilename.c_str());
    }
    hasWorkingCopy_ = false;
    return true;
  } else {
    if (fs->exists(targetFilename.c_str()) && !fs->DeleteFile(targetFilename.c_str())) {
      Trace::Error("SampleEditorView: Failed deleting destination file %s", targetFilename.c_str());
      return false;
    }

    if (!fs->CopyFile(workingFilename_.c_str(), targetFilename.c_str())) {
      Trace::Error("SampleEditorView: Failed committing temp file %s -> %s", workingFilename_.c_str(),
                   targetFilename.c_str());
      return false;
    }
  }

  discardWorkingCopy();
  return true;
}

void SampleEditorView::OnFocus() {
  assignWorkingFilename();
  discardWorkingCopy();

  const auto newSampleFile = viewData_->sampleEditorFilename;
  // Use the passed in filename to fill in our filename variable with the last 4
  // chars (".wav") removed
  filenameVar_.SetString(newSampleFile.substr(0, newSampleFile.length() - 4).c_str());

  // NOTE: we rely on the prior view to have set the current working dir to the
  // one containing the sampleEditorFilename file

  // Load the sample using this filename and will fill in the wave data cache
  loadSample(newSampleFile, viewData_->isShowingSampleEditorProjectPool);

  // Update cached sample parameters
  updateSampleParameters();
  selectedMarker_ = MarkerStart;
  markerVar_.SetInt(0, false);
  updateZoomWindow();

  // Force redraw of waveform
  fullWaveformRedraw_ = true;

  // the ENTER that opened this view is released here
  ignoreEnterRelease_ = true;

  addAllFields();
}

void SampleEditorView::addAllFields() {
  // We currently have no way to update fields with the variable they are
  // assigned so instead we need to first clear out all the previous fields
  // and then re-add them just like we do on the InstrumentView
  ForgetFocus();
  fieldList_.clear();
  intVarField_.clear();
  actionField_.clear();
  nameTextField_.clear();
  // no need to clear staticField_  as its not added to fieldList_

  GUIPoint position = GetAnchor();

  position.y_ = 10; // offset enough for waveform display
  position.x_ = 0;

  const uint16_t baseX = position.x_;

  // The marker that is moved with EDIT + LEFT / RIGHT. The start, the end and the zoom are shown below it
  // (drawStatusLabels), as in the sample slicer.
  position.y_ += 1;
  intVarField_.emplace_back(position, markerVar_, "Marker    :%s", 0, 1, 1, 1);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  intVarField_.back().AddObserver(*this);
  markerField_ = &intVarField_.back();

  // the start, the end and the zoom take the next three rows, then the title of the operations (drawStatusLabels)
  // one row below the zoom, and the buttons of the operations below it
  position.y_ += 6;

  // The operations are buttons in a row, pressing one asks to apply it. The buttons start at x = 1, the cap of a
  // button is left of it.
  position.x_ = baseX + 1;
  actionField_.emplace_back(sampleEditOperationNames[Trim], Token::ActionSampleTrim, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);
  position.x_ += static_cast<int>(strlen(sampleEditOperationNames[Trim])) + 2;

  actionField_.emplace_back(sampleEditOperationNames[Normalize], Token::ActionSampleNormalize, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);

  // the buttons of the file are in the bottom row
  position.y_ = SCREEN_HEIGHT - 1;
  position.x_ = baseX + 1;
  actionField_.emplace_back("Save", Token::ActionSave, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);
  position.x_ += 4 + 2;

  // load & save button
  if (!viewData_->isShowingSampleEditorProjectPool) {
    actionField_.emplace_back("Save & Load", Token::ActionLoadAndSave, position);
    fieldList_.insert(fieldList_.end(), &actionField_.back());
    actionField_.back().AddObserver(*this);
    position.x_ += 11 + 2;
  }

  // discard button
  actionField_.emplace_back("Discard", Token::ActionCancel, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);

  // The graph is drawn by the view and is not in the list of fields: its position is in pixels, the navigation
  // would take it for a field in row 20, between the buttons, and focus something that has nothing to show.
  SetFocus(markerField_);
}

void SampleEditorView::ButtonUp(ButtonMask button, ButtonMask mask) {
  // The sample browser opens this view when ENTER is pressed, so its release comes here. It must not click the
  // field that has the focus.
  if (button == BM_ENTER && ignoreEnterRelease_) {
    ignoreEnterRelease_ = false;
    return;
  }

  updateSelectedMarkerFromFocus();

  {
    // Check if play key was released (exactly like SampleImportView approach)
    if (playKeyHeld_ && button == BM_PLAY) {
      // Play key no longer pressed so should stop playback
      playKeyHeld_ = false;

      if (Player::GetInstance()->IsPlaying()) {
        // Stop playback regardless of whether it's regular or looping
        Player::GetInstance()->StopStreaming();
        isPlaying_ = false;
        isDirty_ = true;
      }
      return;
    }
  }

  // let parent handle it
  FieldView::ButtonUp(button, mask);
}

bool SampleEditorView::NavigationDown(ButtonMask direction) {
  if (direction == BM_LEFT) {
    navigateToView(SampleEditorView::sourceViewType_);
    return true;
  }
  return false;
}

void SampleEditorView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  if (newButton == BM_ENTER) {
    // a press in this view: its release is a click
    ignoreEnterRelease_ = false;
  }
  updateSelectedMarkerFromFocus();

  if (newButton == BM_NAV || (mask & BM_NAV)) {
    // For other NAV combinations, let parent handle it
    FieldView::ButtonDown(newButton, mask);
    return;
  } else if (IsChord(newButton, mask, BM_PLAY)) {
    // Set flag to track that play key is being held down (like in SampleImportView)
    playKeyHeld_ = true;

    // Start sample playback if no already playing
    if (!isPlaying_) {
      // Get the sample file name
      const auto &sampleFileName = activeFilename();
      isSingleCycle_ = (tempSampleSize_ <= SINGLE_CYCLE_MAX_SAMPLE_SIZE);

      Trace::Debug("DEBUG: Starting playback of sample '%s' (size=%d, singleCycle=%s)\n", sampleFileName.c_str(),
                   tempSampleSize_, isSingleCycle_ ? "true" : "false");

      // Reset playback state
      isPlaying_ = true;

      // Get the start position which is where playback will begin
      uint32_t startSample = startVar_.GetInt();
      if (startSample < tempSampleSize_) {
        // Initialize normalized playback position (0.0 - 1.0)
        playbackPosition_ = (float)startSample / tempSampleSize_;
      } else {
        playbackPosition_ = 0.0f;
      }

      // Store the current animation frame as our start frame
      playbackStartFrame_ = AppWindow::GetAnimationFrameCounter();
      lastAnimationTime_ = sys_->Millis();

      // If something is already playing, stop it first
      if (Player::GetInstance()->IsPlaying()) {
        Player::GetInstance()->StopStreaming();
      }

      // Start playing the sample with just the filename
      if (isSingleCycle_) {
        Player::GetInstance()->StartLoopingStreaming(sampleFileName.c_str());
      } else {
        // Start playback from the specified start position
        Player::GetInstance()->StartStreaming(sampleFileName.c_str(), startSample);
        isDirty_ = true;
      }
    }
    return;
  }

  // EDIT + ENTER + LEFT / RIGHT move the current marker to the next zero crossing
  if ((newButton == BM_LEFT || newButton == BM_RIGHT) && mask == (BM_EDIT | BM_ENTER)) {
    moveMarkerToZeroCrossing(newButton == BM_RIGHT ? +1 : -1);
    return;
  }

  // EDIT + LEFT / RIGHT move the current marker, from any place of the screen
  if (mask == BM_EDIT && (newButton == BM_LEFT || newButton == BM_RIGHT)) {
    moveMarker(newButton == BM_RIGHT ? +1 : -1);
    return;
  }

  // We allow zooming from any place of the screen
  if (IsChord(newButton, mask, BM_UP, BM_EDIT)) {
    adjustZoom(1);
    return;
  }
  if (IsChord(newButton, mask, BM_DOWN, BM_EDIT)) {
    adjustZoom(-1);
    return;
  }

  // For all other button presses, let the parent class handle navigation
  const SelectedMarker markerBefore = selectedMarker_;
  FieldView::ButtonDown(newButton, mask);
  updateSelectedMarkerFromFocus();
  if (selectedMarker_ != markerBefore) {
    // the other marker is current: the waveform jumps so that it is visible
    updateZoomWindow();
    isDirty_ = true;
    ((AppWindow &)w_).SetDirty();
  }
}

void SampleEditorView::moveMarker(int direction) {
  uint32_t viewStart = graphField_.ViewStart();
  uint32_t viewEnd = graphField_.ViewEnd();
  uint32_t viewSpan = (viewEnd > viewStart) ? (viewEnd - viewStart) : 0;
  if (viewSpan == 0) {
    updateZoomWindow();
    viewStart = graphField_.ViewStart();
    viewEnd = graphField_.ViewEnd();
    viewSpan = (viewEnd > viewStart) ? (viewEnd - viewStart) : 0;
  }
  if (viewSpan == 0 || tempSampleSize_ == 0) {
    return;
  }

  // a single sample at the last zoom level (one sample per pixel), as in the sample slicer
  int32_t delta;
  if (graphField_.ZoomLevel() >= graphField_.MaxZoomLevel()) {
    delta = 1;
  } else {
    delta = static_cast<int32_t>(std::max<uint32_t>(1, viewSpan / 64));
  }
  if (direction < 0) {
    delta = -delta;
  }

  const int32_t last = static_cast<int32_t>(tempSampleSize_ - 1);
  if (selectedMarker_ == MarkerStart) {
    // the start stays before the end
    startVar_.SetInt(std::clamp<int32_t>(startVar_.GetInt() + delta, 0, std::min<int32_t>(last, endVar_.GetInt())));
  } else {
    // ... and the end behind the start
    endVar_.SetInt(std::clamp<int32_t>(endVar_.GetInt() + delta, std::min<int32_t>(last, startVar_.GetInt()), last));
  }

  updateSampleParameters();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void SampleEditorView::moveMarkerToZeroCrossing(int direction) {
  if (!headerValid_ || tempSampleSize_ == 0) {
    return;
  }

  const uint32_t current = (selectedMarker_ == MarkerStart) ? start_ : end_;
  uint32_t target = 0;
  if (!findZeroCrossing(current, direction, target)) {
    // no other zero crossing: the end of the sample on that side
    target = (direction > 0) ? tempSampleSize_ - 1 : 0;
  }

  // the start stays before the end, and the end behind the start
  if (selectedMarker_ == MarkerStart) {
    startVar_.SetInt(static_cast<int32_t>(std::min<uint32_t>(target, end_)));
  } else {
    endVar_.SetInt(static_cast<int32_t>(std::max<uint32_t>(target, start_)));
  }

  updateSampleParameters();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

bool SampleEditorView::findZeroCrossing(uint32_t from, int direction, uint32_t &found) {
  if (viewData_->isShowingSampleEditorProjectPool) {
    if (!goProjectSamplesDir(viewData_)) {
      return false;
    }
  }
  auto file = FileSystem::GetInstance()->Open(activeFilename().c_str(), "r");
  if (!file) {
    return false;
  }

  const uint32_t channels = headerInfo_.numChannels;
  const uint32_t bytesPerFrame = channels * static_cast<uint32_t>(headerInfo_.bytesPerSample);
  if (bytesPerFrame == 0) {
    return false;
  }
  const bool eightBit = (headerInfo_.bitsPerSample == 8);
  static constexpr uint32_t ChunkFrames = 512;

  // Reads the left channel of frames from the file as 16 bit samples, in the chunk buffer, which also is where
  // the samples go: 16 bit is converted in place (a sample is never written before it is read), 8 bit is read
  // into the second half.
  auto read = [&](uint32_t first, uint32_t count, int16_t *out) -> uint32_t {
    const uint32_t frames = std::min(count, ChunkFrames);
    uint8_t *raw = reinterpret_cast<uint8_t *>(chunkBuffer_);
    if (eightBit) {
      raw += sizeof(chunkBuffer_) / 2;
    }
    file->Seek(static_cast<uint32_t>(headerInfo_.dataOffset + static_cast<uint64_t>(first) * bytesPerFrame), SEEK_SET);
    const uint32_t framesRead = file->Read(raw, frames * bytesPerFrame) / bytesPerFrame;
    if (eightBit) {
      for (uint32_t k = 0; k < framesRead; ++k) {
        out[k] = static_cast<int16_t>((static_cast<int>(raw[k * bytesPerFrame]) - 128) << 8);
      }
    } else {
      const int16_t *source = reinterpret_cast<const int16_t *>(raw);
      for (uint32_t k = 0; k < framesRead; ++k) {
        out[k] = source[k * channels];
      }
    }
    return framesRead;
  };

  return ZeroCrossing::FindStreaming(tempSampleSize_, from, direction, found, chunkBuffer_, ChunkFrames, read);
}

void SampleEditorView::DrawView() {
  // No Clear() here: it blanks the whole screen, graph included, on every redraw of the view, which flashed.
  // Like the SampleSlicesView the text is drawn over what is there and the graph is left alone.

  // Draw title

  DrawTitle(char_back_s " Sample Editor");

  drawStatusLabels();
  drawHelpLegend();

  if (HasModalView()) {
    // Modal rendering only clears text cells. Avoid redrawing the graph field
    // border behind the modal while it is active.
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
    // Let the base class draw all fields, including graph frame.
    FieldView::Redraw();
  }
  isDirty_ = true;
}

void SampleEditorView::drawStatusLabels() {
  char buffer[32];

  SetColor(Theme::View::fg);
  SetBackgroundColor(Theme::View::bg);

  // the markers, in the rows between the marker field and the operation
  npf_snprintf(buffer, sizeof(buffer), "Start     %7.7X", static_cast<unsigned>(start_));
  DrawString(0, 12, buffer);
  npf_snprintf(buffer, sizeof(buffer), "End       %7.7X", static_cast<unsigned>(end_));
  DrawString(0, 13, buffer);

  npf_snprintf(buffer, sizeof(buffer), "Zoom      %02dx/%02dx", graphField_.ZoomLevel() + 1,
               graphField_.MaxZoomLevel() + 1);
  DrawString(0, 14, buffer);

  // the title of the buttons below it
  SetColor(Theme::View::legend);
  DrawString(0, 16, "Operations");
}

void SampleEditorView::drawHelpLegend() {
  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::inactive);

  // right of the markers and the zoom
  DrawString(18, 10, "Play         " char_button_play_s);
  DrawString(18, 11, "Zoom     " char_button_edit_s "+" char_button_up_s "/" char_button_down_s);
  DrawString(18, 12, "Move     " char_button_edit_s "+" char_button_left_s "/" char_button_right_s);
  DrawString(18, 13,
             "Zero   " char_button_enter_s "+" char_button_edit_s "+" char_button_left_s "/" char_button_right_s);
  DrawString(18, 14, "Exit       " char_button_nav_s "+" char_button_left_s);
}

void SampleEditorView::DrawWaveForm() {
  // Avoid drawing markers while a modal is on-screen; the modal redraw logic
  // only clears the text grid so we must not repaint the pixel buffer behind
  // it.
  if (HasModalView()) {
    return;
  }
  if (fullWaveformRedraw_) {
    fullWaveformRedraw_ = false;
    graphField_.RequestFullRedraw();
  }
  if (!graphField_.WaveformValid()) {
    rebuildWaveform();
  }
  updateGraphMarkers();
  graphField_.DrawGraph(*this);
}

void SampleEditorView::updateSelectedMarkerFromFocus() {
  selectedMarker_ = (markerVar_.GetInt() == MarkerEnd) ? MarkerEnd : MarkerStart;
}

uint32_t SampleEditorView::selectionCenterSample() const {
  if (tempSampleSize_ == 0) {
    return 0;
  }
  uint32_t center = (selectedMarker_ == MarkerEnd) ? end_ : start_;
  if (center >= tempSampleSize_) {
    center = tempSampleSize_ - 1;
  }
  return center;
}

void SampleEditorView::updateZoomWindow() {
  if (tempSampleSize_ == 0) {
    graphField_.SetSampleSize(0);
    return;
  }
  graphField_.SetSampleSize(tempSampleSize_);
  if (graphField_.UpdateZoomWindow(selectionCenterSample())) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
  }
}

void SampleEditorView::adjustZoom(int32_t delta) {
  if (graphField_.AdjustZoom(delta, selectionCenterSample())) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
    isDirty_ = true;
    ((AppWindow &)w_).SetDirty();
  }
}

void SampleEditorView::updateGraphMarkers() {
  bool hasSample = tempSampleSize_ > 0;

  if (hasSample) {
    graphField_.SetMarker(0, start_, true);
    graphField_.SetMarker(1, end_, true);
  } else {
    graphField_.SetMarker(0, 0, false);
    graphField_.SetMarker(1, 0, false);
  }

  uint32_t playheadSample = 0;
  bool playheadVisible = false;
  if (isPlaying_ && tempSampleSize_ > 0) {
    playheadSample = static_cast<uint32_t>(playbackPosition_ * tempSampleSize_);
    if (playheadSample >= tempSampleSize_) {
      playheadSample = tempSampleSize_ - 1;
    }
    playheadVisible = true;
  }
  graphField_.SetMarker(2, playheadSample, playheadVisible);
}

void SampleEditorView::rebuildWaveform() {
  graphField_.InvalidateWaveform();
  graphField_.BeginWaveformBuild();

  if (!headerValid_ || tempSampleSize_ == 0) {
    graphField_.FinalizeWaveformBuild();
    return;
  }
  if (graphField_.ViewEnd() <= graphField_.ViewStart()) {
    graphField_.FinalizeWaveformBuild();
    return;
  }

  if (viewData_->isShowingSampleEditorProjectPool) {
    if (!goProjectSamplesDir(viewData_)) {
      Trace::Error("SampleEditorView: Failed to chdir for waveform rebuild");
      graphField_.FinalizeWaveformBuild();
      return;
    }
  }

  auto file = FileSystem::GetInstance()->Open(activeFilename().c_str(), "r");
  if (!file) {
    Trace::Error("SampleEditorView: Failed to open file for waveform rebuild");
    graphField_.FinalizeWaveformBuild();
    return;
  }

  uint32_t bytesPerFrame =
      static_cast<uint32_t>(headerInfo_.numChannels) * static_cast<uint32_t>(headerInfo_.bytesPerSample);
  if (bytesPerFrame == 0) {
    Trace::Error("SampleEditorView: Invalid WAV header for waveform rebuild");
    graphField_.FinalizeWaveformBuild();
    return;
  }

  uint32_t viewStart = graphField_.ViewStart();
  uint32_t viewEnd = graphField_.ViewEnd();
  uint32_t totalFrames = viewEnd - viewStart;
  uint64_t startOffset = headerInfo_.dataOffset + static_cast<uint64_t>(viewStart) * bytesPerFrame;
  file->Seek(static_cast<uint32_t>(startOffset), SEEK_SET);

  static constexpr uint32_t ChunkFrames = 512;
  uint32_t framesRemaining = totalFrames;
  uint32_t currentFrame = 0;
  while (framesRemaining > 0) {
    uint32_t framesToRead = std::min(ChunkFrames, framesRemaining);
    uint32_t bytesToRead = framesToRead * bytesPerFrame;
    uint32_t bytesRead = file->Read(chunkBuffer_, bytesToRead);
    uint32_t framesRead = (bytesPerFrame > 0) ? bytesRead / bytesPerFrame : 0;
    if (framesRead == 0) {
      break;
    }

    const uint8_t *byteBuffer = reinterpret_cast<const uint8_t *>(chunkBuffer_);
    for (uint32_t i = 0; i < framesRead; ++i) {
      uint32_t frameOffset = i * bytesPerFrame;
      int16_t sampleValue = 0;
      if (headerInfo_.bitsPerSample == 8) {
        if (frameOffset >= bytesRead) {
          break;
        }
        int16_t centered = static_cast<int16_t>(byteBuffer[frameOffset]) - 128;
        sampleValue = centered << 8;
      } else {
        const int16_t *frameSamples = reinterpret_cast<const int16_t *>(byteBuffer + frameOffset);
        sampleValue = frameSamples[0];
      }
      int16_t clampedSample = std::clamp<int16_t>(sampleValue, -32768, 32767);
      uint32_t sampleIndex = viewStart + currentFrame + i;
      graphField_.AccumulateSample(sampleIndex, clampedSample);
    }

    currentFrame += framesRead;
    framesRemaining -= framesRead;

    if (bytesRead < bytesToRead) {
      break;
    }
  }

  graphField_.FinalizeWaveformBuild();
}

void SampleEditorView::AnimationUpdate() {
  // Update playhead position if sample is playing
  if (isPlaying_) {
    // Check if the Player is still playing the sample
    if (!Player::GetInstance()->IsPlaying()) {
      // Playback has stopped (reached the end of non-looping sample)
      Player::GetInstance()->StopStreaming();
      isPlaying_ = false;
      playbackPosition_ = 0;
      // forceRedraw_ = true;
      Trace::Debug("DEBUG: Playback stopped, resetting playhead\n");
    } else {
      // Calculate the time elapsed since the last animation frame
      uint32_t currentTime = sys_->Millis();
      uint32_t elapsedTime = currentTime - lastAnimationTime_;
      lastAnimationTime_ = currentTime;

      // Get the sample duration in milliseconds at the engine sample rate
      float durationMs = (float)tempSampleSize_ / SAMPLE_RATE_F * 1000.0f;

      // Calculate the normalized playback position increment
      float positionIncrement = (float)elapsedTime / durationMs;

      // Update the playback position
      playbackPosition_ += positionIncrement;

      // Calculate the position in the sample
      float samplePos = playbackPosition_ * tempSampleSize_;

      // Check if we've reached the end
      if (samplePos >= end_ || samplePos >= tempSampleSize_) {
        samplePos = end_;
        Trace::Debug("Playback stopped at end!");
      }

      // Update position (normalized to full sample range)
      playbackPosition_ = samplePos / tempSampleSize_;
    }
  }

  // Check if we need to update the waveform display
  DrawWaveForm();

  // we need this hack because Modal Dialogs text buffer gets repainted after
  // the dialog is dismissed by "clearing" the text grid where it was, ie.
  // setting every grid position to a space char with its background set to
  // background color but this means we need to have the waveform, which draws
  // directly to pixel buffer repaint itself for *2* frames to ensure it paints
  // over the space chars that are drawn in the first frame after the dialog is
  // dismissed
  if (hadModal_) {
    fullWaveformRedraw_ = true;
    // Redraw full fields for two frames as well so GraphField border pixels
    // that got cleared by modal text cleanup are restored.
    isDirty_ = true;
    ((AppWindow &)w_).SetDirty();
    DrawWaveForm();

    hadModal_ = false;
  }

  ScreenView::AnimationUpdate();
}

void SampleEditorView::Update(Observable &o, I_ObservableData *d) {
  // When any of our observed variables change, update the cached parameters
  updateSampleParameters();

  if (!hasFocus_) {
    return;
  }

  uintptr_t token = (uintptr_t)d;

  switch (token) {
    case Token::VarSampleEditMarker:
      // another marker: the zoom is centered on it
      updateSelectedMarkerFromFocus();
      updateZoomWindow();
      isDirty_ = true;
      ((AppWindow &)w_).SetDirty();
      return;
    case Token::ActionSampleTrim:
      confirmOperation(Trim);
      return;
    case Token::ActionSampleNormalize:
      confirmOperation(Normalize);
      return;
    case Token::ActionSave:
      {
        attemptSave(false);
        return;
      }
    case Token::ActionLoadAndSave:
      {
        attemptSave(true);
        return;
      }
    case Token::ActionCancel:
      {
        discardWorkingCopy();
        ViewType vt = SampleEditorView::sourceViewType_;
        navigateToView(vt);
        return;
      }
  }
}

void SampleEditorView::confirmOperation(SampleEditOperation operation) {
  // the operation that is applied when the dialog is confirmed (startSelectedOperation)
  operationVar_.SetInt(static_cast<int>(operation), false);

  // Stop playback if active before applying any destructive operation
  if (Player::GetInstance()->IsPlaying()) {
    Player::GetInstance()->StopStreaming();
  }
  isPlaying_ = false;
  playKeyHeld_ = false;

  auto opName = operationVar_.GetString();
  etl::string<SCREEN_WIDTH - 2> confirmLine("Apply ");
  confirmLine.append(opName.c_str());
  confirmLine.append("?");

  MessageBox *mb = MessageBox::Create(*this, "Edit", confirmLine.c_str(), "Saved only after Save", MBBF_YES | MBBF_NO);

  // Modal cannot properly draw over the waveform gfx area because text
  // drawing doesn't know the area because ClearTextRect() is not yet
  // implemented so we need to manually clear the waveform drawing
  clearWaveformRegion();

  DoModal(mb, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onConfirmApplyOperation>(*this));
}

void SampleEditorView::onConfirmApplyOperation(View &, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    if (!startSelectedOperation()) {
      showOperationFailed();
    }
  }
  repaintAfterModal();
}

void SampleEditorView::onConfirmOverwriteSave(View &, ModalView &dialog) {
  const bool loadToPool = pendingOverwriteLoadToPool_;
  pendingOverwriteLoadToPool_ = false;

  if (dialog.GetReturnCode() == MBL_OK) {
    confirmSave(loadToPool);
    return;
  }

  hadModal_ = true;
  isDirty_ = true;
}

void SampleEditorView::onOperationFailedAck(View &, ModalView &) {
  hadModal_ = true;
  isDirty_ = true;
}

void SampleEditorView::onSimpleModalDismiss(View &view, ModalView &) {
  hadModal_ = true;
  isDirty_ = true;
}

// The waveform draws straight to the pixel buffer, so it has to repaint after the last modal is gone (see
// AnimationUpdate). While another modal was opened right away that must not happen: it would paint over the new one.
void SampleEditorView::repaintAfterModal() {
  if (HasModalView()) {
    return;
  }
  
  Clear();
  hadModal_ = true;
  isDirty_ = true;
  graphField_.RequestFullRedraw();
}

void SampleEditorView::showOperationFailed() {
  MessageBox *error = MessageBox::Create(*this, "Error", "Operation failed", MBBF_OK);
  clearWaveformRegion();
  DoModal(error, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onOperationFailedAck>(*this));
}

// Prepares the selected operation and hands it to a progress dialog that runs it chunk by chunk. The part that
// follows the edit (reload, markers) happens in onEditActionFinished.
bool SampleEditorView::startSelectedOperation() {
  updateSampleParameters();

  uint8_t opIndex = operationVar_.GetInt();
  if (opIndex < 0 || opIndex > static_cast<int>(SampleEditOperation::Normalize)) {
    Trace::Error("SampleEditorView: Invalid operation index %d", opIndex);
    return false;
  }

  if (Player::GetInstance()->IsPlaying()) {
    Player::GetInstance()->StopStreaming();
  }
  isPlaying_ = false;
  playKeyHeld_ = false;

  if (!viewData_) {
    Trace::Error("SampleEditorView: View data unavailable");
    return false;
  }

  if (viewData_->sampleEditorFilename.empty()) {
    Trace::Error("SampleEditorView: No filename available for edit");
    return false;
  }

  if (tempSampleSize_ == 0) {
    Trace::Error("SampleEditorView: Cannot edit empty sample");
    return false;
  }

  activeOperation_ = static_cast<SampleEditOperation>(opIndex);

  // The first edit works on a temp copy of the sample, made in the background first
  if (!hasWorkingCopy_) {
    return beginWorkingCopy();
  }
  return beginEditAction(true);
}

bool SampleEditorView::beginWorkingCopy() {
  if (!prepareWorkingCopyTarget()) {
    return false;
  }
  if (!copyAction_.Begin(viewData_->sampleEditorFilename.c_str(), workingFilename_.c_str(),
                         static_cast<void *>(chunkBuffer_), sizeof(chunkBuffer_))) {
    removePartialWorkingCopy();
    return false;
  }
  activeAction_ = &copyAction_;

  SampleEditProgressModal *progress =
      SampleEditProgressModal::Create(*this, "Edit", "Preparing" char_indicator_ellipsis_s, copyAction_);
  clearWaveformRegion();
  DoModal(progress, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onEditActionFinished>(*this));
  return true;
}

void SampleEditorView::removePartialWorkingCopy() {
  auto fs = FileSystem::GetInstance();
  if (fs && !workingFilename_.empty() && fs->exists(workingFilename_.c_str())) {
    fs->DeleteFile(workingFilename_.c_str());
  }
}

// clearRegion: false when it follows another progress dialog. That one already cleared the waveform area and its
// pixels are still on the screen; clearing again would wipe them while the text grid thinks the cells are still drawn,
// so the identical frame of the next dialog would never be painted again.
bool SampleEditorView::beginEditAction(bool clearRegion) {
  const auto &workingFilename = activeFilename();
  if (workingFilename.empty()) {
    Trace::Error("SampleEditorView: No filename available for edit");
    return false;
  }
  void *scratch = static_cast<void *>(chunkBuffer_);
  const char *title = "";
  const char *status = "";

  switch (activeOperation_) {
    case SampleEditOperation::Trim:
      if (end_ < start_) {
        Trace::Error("SampleEditorView: Trim range invalid (%u < %u)", end_, start_);
        return false;
      }
      if (!trimAction_.Begin(workingFilename.c_str(), static_cast<uint32_t>(start_), static_cast<uint32_t>(end_),
                             scratch, sizeof(chunkBuffer_))) {
        return false;
      }
      activeAction_ = &trimAction_;
      title = "Trim";
      status = "Trimming" char_indicator_ellipsis_s;
      break;
    case SampleEditOperation::Normalize:
      if (!normalizeAction_.Begin(workingFilename.c_str(), scratch, sizeof(chunkBuffer_))) {
        return false;
      }
      activeAction_ = &normalizeAction_;
      title = "Normalize";
      status = "Normalizing" char_indicator_ellipsis_s;
      break;
    default:
      Trace::Error("SampleEditorView: Unsupported operation %d", static_cast<int>(activeOperation_));
      return false;
  }

  // Nothing to do (e.g. the trim spans the whole sample): no need for a dialog
  if (activeAction_->Done()) {
    const bool ok = finishActiveAction();
    activeAction_ = nullptr;
    return ok;
  }

  SampleEditProgressModal *progress = SampleEditProgressModal::Create(*this, title, status, *activeAction_);
  // Modal cannot properly draw over the waveform gfx area (see confirmOperation)
  if (clearRegion) {
    clearWaveformRegion();
  }
  DoModal(progress, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onEditActionFinished>(*this));
  return true;
}

void SampleEditorView::onEditActionFinished(View &, ModalView &) {
  if (activeAction_ == &copyAction_) {
    // the working copy is ready (or not): go on with the edit itself
    const bool copied = copyAction_.Success();
    activeAction_ = nullptr;
    bool ok = true;
    if (copied) {
      hasWorkingCopy_ = true;
      ok = beginEditAction(false);
    } else {
      removePartialWorkingCopy();
      ok = copyAction_.Cancelled();
    }
    if (!ok) {
      showOperationFailed();
    }
    fullWaveformRedraw_ = true;
    repaintAfterModal();
    return;
  }

  bool ok = true;
  if (activeAction_ && !activeAction_->Cancelled()) {
    ok = finishActiveAction();
  }
  activeAction_ = nullptr;

  if (!ok) {
    showOperationFailed();
  }
  fullWaveformRedraw_ = true;
  repaintAfterModal();
}

bool SampleEditorView::finishActiveAction() {
  if (!activeAction_ || !activeAction_->Success()) {
    return false;
  }
  switch (activeOperation_) {
    case SampleEditOperation::Trim:
      return finishTrim();
    case SampleEditOperation::Normalize:
      return finishNormalize();
    default:
      return false;
  }
}

bool SampleEditorView::finishTrim() {
  const WavTrimResult &trimResult = trimAction_.Result();
  const auto &workingFilename = activeFilename();

  if (!trimResult.trimmed) {
    startVar_.SetInt(0);
    endVar_.SetInt(trimResult.totalFrames > 0 ? static_cast<int>(trimResult.totalFrames - 1) : 0);
    updateSampleParameters();
    fullWaveformRedraw_ = true;
    Trace::Log("SAMPLEEDITOR", "Trim skipped because selection spans entire sample");
    return true;
  }

  loadSample(activeFilename(), viewData_->isShowingSampleEditorProjectPool);

  uint32_t refreshedSize = static_cast<uint32_t>(tempSampleSize_);
  uint32_t newEndValue = refreshedSize > 0 ? refreshedSize - 1 : 0;
  startVar_.SetInt(0);
  endVar_.SetInt(newEndValue);
  updateSampleParameters();
  addAllFields();
  fullWaveformRedraw_ = true;
  playbackPosition_ = 0.0f;

  Trace::Log("SAMPLEEDITOR", "Trimmed sample '%s' to %u frames (start=%u, end=%u)", workingFilename.c_str(),
             trimResult.framesKept, trimResult.clampedStart, trimResult.clampedEnd);
  return true;
}

bool SampleEditorView::finishNormalize() {
  const WavNormalizeResult &normalizeResult = normalizeAction_.Result();
  const auto &workingFilename = activeFilename();

  if (!normalizeResult.normalized) {
    updateSampleParameters();
    fullWaveformRedraw_ = true;
    Trace::Log("SAMPLEEDITOR", "Normalize skipped for '%s' (peak=%d, target=%d)", workingFilename.c_str(),
               normalizeResult.peakBefore, normalizeResult.targetPeak);
    return true;
  }

  loadSample(activeFilename(), viewData_->isShowingSampleEditorProjectPool);
  if (tempSampleSize_ == 0) {
    Trace::Error("SampleEditorView: Failed to reload normalized sample");
    return false;
  }

  uint32_t maxIndex = tempSampleSize_ - 1;
  uint32_t startVal = startVar_.GetInt();
  uint32_t endVal = endVar_.GetInt();
  if (startVal >= tempSampleSize_) {
    startVal = maxIndex;
  }
  if (endVal >= tempSampleSize_) {
    endVal = maxIndex;
  }
  if (startVal > endVal) {
    startVal = endVal;
  }
  startVar_.SetInt(startVal);
  endVar_.SetInt(endVal);

  updateSampleParameters();
  addAllFields();
  fullWaveformRedraw_ = true;
  playbackPosition_ = 0.0f;

  Trace::Log("SAMPLEEDITOR", "Normalized sample '%s' (gain=%.3f peak=%d target=%d)", workingFilename.c_str(),
             normalizeResult.gainApplied, normalizeResult.peakBefore, normalizeResult.targetPeak);
  return true;
}

bool SampleEditorView::reloadEditedSample() {
  loadSample(viewData_->sampleEditorFilename, viewData_->isShowingSampleEditorProjectPool);

  MessageBox *warning = MessageBox::Create(*this, "Reload", "Please reload project", "To apply changes", MBBF_OK);
  clearWaveformRegion();
  DoModal(warning, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onSimpleModalDismiss>(*this));
  return true;
}

bool SampleEditorView::resolveSaveFilename(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &filename) {
  filename = etl::string<MAX_INSTRUMENT_FILENAME_LENGTH>(filenameVar_.GetString());
  if (filename.empty()) {
    Trace::Error("SampleEditorView: Cannot save sample with empty name");
    return false;
  }

  filename.append(".wav");
  if (filename.is_truncated()) {
    Trace::Error("SampleEditorView: Filename too long");
    return false;
  }

  return true;
}

bool SampleEditorView::fileExists(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &filename) {
  auto fs = FileSystem::GetInstance();
  // on failures return true just in case
  if (viewData_->isShowingSampleEditorProjectPool && !goProjectSamplesDir(viewData_)) {
    Trace::Error("SampleEditorView: Overwrite check failed, couldn't chdir to "
                 "project samples dir");
    return true;
  }

  const auto &originalFilename = viewData_->sampleEditorFilename;
  if (filename == originalFilename) {
    return false;
  }

  return fs->exists(filename.c_str());
}

void SampleEditorView::attemptSave(bool loadToPool) {
  etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> filename;
  if (!resolveSaveFilename(filename)) {
    showSaveFailedDialog();
    return;
  }

  if (fileExists(filename)) {
    pendingOverwriteLoadToPool_ = loadToPool;
    MessageBox *confirmBox =
        MessageBox::Create(*this, "Save", "Overwrite existing sample?", filename.c_str(), MBBF_OK | MBBF_CANCEL);
    clearWaveformRegion();
    DoModal(confirmBox, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onConfirmOverwriteSave>(*this));
    return;
  }

  confirmSave(loadToPool);
}

void SampleEditorView::confirmSave(bool loadToPool) {
  etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> filename;
  if (!saveSample(filename)) {
    showSaveFailedDialog();
    Trace::Error("SampleEditorView: Failed to save file!");
    return;
  }

  if (loadToPool) {
    if (loadSampleToPool(filename)) {
      viewData_->isShowingSampleEditorProjectPool = true;
      navigateToView(VT_IMPORT);
    } else {
      showLoadToPoolFailedDialog();
    }
    return;
  }

  const auto &originalFilename = viewData_->sampleEditorFilename;
  ViewType vt = SampleEditorView::sourceViewType_;
  navigateToView(vt);
}

void SampleEditorView::showSaveFailedDialog() {
  MessageBox *errorBox = MessageBox::Create(*this, "Error", "Save Failed", "Unable to save sample", MBBF_OK);
  clearWaveformRegion();
  DoModal(errorBox, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onSimpleModalDismiss>(*this));
}

void SampleEditorView::showLoadToPoolFailedDialog() {
  MessageBox *errorBox = MessageBox::Create(*this, "Pool", "Sample saved", "Pool load failed", MBBF_OK);
  clearWaveformRegion();
  DoModal(errorBox, ModalViewCallback::create<SampleEditorView, &SampleEditorView::onSimpleModalDismiss>(*this));
}

bool SampleEditorView::saveSample(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &savedFilename) {
  auto fs = FileSystem::GetInstance();
  const auto &originalFilename = viewData_->sampleEditorFilename;

  if (!resolveSaveFilename(savedFilename)) {
    return false;
  }

  if (viewData_->isShowingSampleEditorProjectPool) {
    if (!goProjectSamplesDir(viewData_)) {
      Trace::Error("SampleEditorView: Save failed, couldn't chdir to project "
                   "samples dir!");
      return false;
    }
  }

  const bool commitToOriginal = (savedFilename == originalFilename);
  const bool committingWorkingCopy = hasWorkingCopy_;

  if (committingWorkingCopy) {
    if (!commitWorkingCopy(savedFilename)) {
      Trace::Error("SampleEditorView: Save failed committing temp to %s", savedFilename.c_str());
      return false;
    }
  } else if (originalFilename != savedFilename) {
    if (fs->exists(savedFilename.c_str()) && !fs->DeleteFile(savedFilename.c_str())) {
      Trace::Error("SampleEditorView: Save failed deleting existing %s", savedFilename.c_str());
      return false;
    }
    if (!fs->CopyFile(originalFilename.c_str(), savedFilename.c_str())) {
      Trace::Error("SampleEditorView: Save failed copying %s -> %s", originalFilename.c_str(), savedFilename.c_str());
      return false;
    }
  }

  if (viewData_->isShowingSampleEditorProjectPool && committingWorkingCopy && commitToOriginal &&
      !reloadEditedSample()) {
    Trace::Error("SampleEditorView: Save committed but failed pool refresh");
  }

  Trace::Log("SampleEditor", "Saved %s->%s", originalFilename.c_str(), savedFilename.c_str());

  return true;
}

bool SampleEditorView::loadSampleToPool(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &savedFilename) {
  if (!viewData_ || !viewData_->project_) {
    Trace::Error("SampleEditorView: Project context unavailable");
    return false;
  }

  auto pool = SamplePool::GetInstance();
  if (!pool) {
    Trace::Error("SampleEditorView: SamplePool unavailable");
    return false;
  }

  int16_t sampleId = -1;

  if (!viewData_->isShowingSampleEditorProjectPool) {
    char projectName[MAX_PROJECT_NAME_LENGTH + 1];
    viewData_->project_->GetProjectName(projectName);

    sampleId = pool->ImportSample(savedFilename.c_str(), projectName);
    if (sampleId < 0) {
      Trace::Error("SampleEditorView: Import failed for %s", savedFilename.c_str());
      return false;
    }
  } else {
    sampleId = pool->FindSampleIndexByName(savedFilename);
    if (sampleId < 0) {
      Trace::Error("SampleEditorView: Sample %s not found in pool", savedFilename.c_str());
      return false;
    }
  }
  return true;
}

SampleInstrument *SampleEditorView::getCurrentSampleInstrument() {
  if (!viewData_ || !viewData_->project_) {
    return nullptr;
  }

  auto instrumentBank = viewData_->project_->GetInstrumentBank();
  if (!instrumentBank) {
    return nullptr;
  }

  I_Instrument *instrument = instrumentBank->GetInstrument(viewData_->currentInstrumentID_);
  if (!instrument || instrument->GetType() != IT_SAMPLE) {
    return nullptr;
  }

  return static_cast<SampleInstrument *>(instrument);
}

void SampleEditorView::navigateToView(ViewType vt) {
  if (Player::GetInstance()->IsPlaying()) {
    Player::GetInstance()->StopStreaming();
  }
  // "clear" the prev screen by setting it to Song screen
  // now that we are leaving this screen
  isPlaying_ = false;
  playKeyHeld_ = false;
  discardWorkingCopy();
  clearWaveformRegion();

  Navigate(vt, vtCollapse);
}

void SampleEditorView::updateSampleParameters() {

  uint32_t sampleSize = 0;
  if (tempSampleSize_ > 0) {
    // --- use the temporary sample's size ---
    sampleSize = tempSampleSize_;
  }

  start_ = startVar_.GetInt();
  end_ = endVar_.GetInt();

  bool startAdjusted = false;
  bool endAdjusted = false;

  // Ensure parameters are within valid range to prevent end going before start
  if (start_ >= sampleSize) {
    start_ = sampleSize - 1;
    startAdjusted = true;
  }
  if (start_ < 0) {
    start_ = 0;
    startAdjusted = true;
  }
  if (end_ >= sampleSize) {
    end_ = sampleSize - 1;
    endAdjusted = true;
  }
  if (end_ < 0) {
    end_ = 0;
    endAdjusted = true;
  }
  if (start_ > end_) {
    end_ = start_;
    endAdjusted = true;
  }

  if (startAdjusted) {
    startVar_.SetInt(start_);
  }
  if (endAdjusted) {
    endVar_.SetInt(end_);
  }

  updateZoomWindow();
}

int16_t SampleEditorView::chunkBuffer_[512 * 2];

// Load sample from the current projects samples subdir
// ONLY filename for samples subidr (not full path!!) is supported for now
void SampleEditorView::loadSample(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> filename,
                                  bool isProjectSampleFile) {

  // Reset temporary sample state
  tempSampleSize_ = 0;
  headerInfo_ = WavHeaderInfo{};
  headerValid_ = false;
  graphField_.SetSampleSize(0);
  graphField_.InvalidateWaveform();

  if (filename.empty()) {
    Trace::Error("missing sample filename");
    return;
  }

  if (isProjectSampleFile) {
    // First, navigate to the root projects samples subdir directory
    if (!goProjectSamplesDir(viewData_)) {
      Trace::Error("couldn't change to project pool samples dir!");
      return;
    }
  } else {
    // do nothing, we rely on the current directory being correctly set for the
    // sample file we are trying to edit
  }

  auto file = FileSystem::GetInstance()->Open(filename.c_str(), "r");
  if (!file) {
    Trace::Error("SampleEditorView: Failed to open file: %s", filename.c_str());
    return;
  }
  Trace::Log("SAMPLEEDITOR", "Loaded for parsing: %s", filename.c_str());

  // --- 1. Read Header & Get Size ---
  auto headerResult = WavHeaderWriter::ReadHeader(file.get());
  if (!headerResult.has_value()) {
    Trace::Error("SampleEditorView: Failed to parse WAV header for %s (err=%d)", filename.c_str(),
                 static_cast<int>(headerResult.error()));
    return;
  }

  const WavHeaderInfo headerInfo = headerResult.value();
  headerInfo_ = headerInfo;
  headerValid_ = true;
  uint16_t numChannels = headerInfo.numChannels;
  uint16_t bitsPerSample = headerInfo.bitsPerSample;
  uint32_t dataChunkSize = headerInfo.dataChunkSize;

  // Added a check to ensure we don't try to use more channels than our buffer
  // supports
  if (numChannels > 2 || numChannels == 0 || bitsPerSample == 0 || dataChunkSize == 0) {
    Trace::Error("SampleEditorView: Invalid or unsupported WAV header in %s", filename.c_str());
    return;
  }
  // need to check as its possible for the user to copy an invalid file into the
  // projects pool ie. samples subdir
  if (bitsPerSample != 8 && bitsPerSample != 16) {
    Trace::Error("SampleEditorView: Unsupported bit depth (%u) in WAV header for %s", bitsPerSample, filename.c_str());
    return;
  }

  uint32_t bytesPerFrame = numChannels * headerInfo.bytesPerSample;
  tempSampleSize_ = bytesPerFrame > 0 ? dataChunkSize / bytesPerFrame : 0;
  if (tempSampleSize_ == 0) {
    Trace::Error("SampleEditorView: Sample has zero frames in %s", filename.c_str());
    return;
  }
  graphField_.SetSampleSize(tempSampleSize_);
  updateZoomWindow();

  // ensure we start streaming from the data chunk
  file->Seek(headerInfo.dataOffset, SEEK_SET);

  // --- 2. Prepare for Single-Pass Processing ---
  Trace::Log("SAMPLEEDITOR", "Parsing sample: %d frames, %d channels", tempSampleSize_, numChannels);

  // set start point variable to 0
  startVar_.SetInt(0);

  // set end point variable
  endVar_.SetInt(tempSampleSize_);

  Trace::Log("SAMPLEEDITOR", "Loaded %d frames from %s", tempSampleSize_, filename.c_str());
  fullWaveformRedraw_ = true;
}

void SampleEditorView::clearWaveformRegion() {
  // Clear the entire waveform area
  GUIRect rect = GUIRect(GraphXOffset, GraphYOffset, GraphField::BitmapWidth, GraphField::BitmapHeight);
  DrawRect(rect, Theme::View::bg);
}
