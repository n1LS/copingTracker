/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "RomplerEditView.h"

#include "Application/AppWindow.h"
#include "Application/Instruments/GMBank.h"
#include "Application/Instruments/InstrumentBank.h"
#include "Application/Instruments/RomplerInstrument/RomplerInstrument.h"
#include "Application/Instruments/SamplePool.h"
#include "Application/Model/Project.h"
#include "Application/Persistency/PersistenceConstants.h"
#include "Application/Player/Player.h"
#include "Application/Utils/ContextLegend.generated.h"
#include "Application/Utils/char.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/ModalDialogs/RomplerCloneModal.h"
#include "Application/Views/SampleEditorView.h"
#include "Application/Views/SampleImportView.h"
#include "Application/Views/ToastView.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "System/FileSystem/FileSystem.h"
#include <algorithm>
#include <nanoprintf.h>

namespace {
constexpr uint16_t PreviewChannel = SONG_CHANNEL_COUNT - 1;
constexpr int32_t GraphXOffset = 0;
constexpr int32_t GraphYOffset = 2 * CHAR_HEIGHT;
// the rows below the graph
constexpr int SlotRow = 11;
constexpr int NameRow = 12;
constexpr int FirstFieldRow = 14;
constexpr int LegendRow = 22;
constexpr int ActionRow = 23;
constexpr int LeftColumn = 1;
constexpr int RightColumn = 17;
// the slot boxes start here, 3 characters each
constexpr int SlotBoxX = 8;
// markers: offset, loop start, loop end
constexpr size_t MarkerCount = 3;
} // namespace

/******************************************************************************
 * fields                                                                     *
 ******************************************************************************/

RomplerSlotField::RomplerSlotField(const GUIPoint &position, Variable &slot) : UIField(position), slot_(slot) {
  focusWidth_ = 1;
}

void RomplerSlotField::Draw(GUIWindow &w, int offset) {
  GUIPoint position = GetPosition();
  position.y_ += offset;

  const int active = slot_.GetInt();

  for (uint8_t i = 0; i < RomplerInstrument::SlotCount; i++) {
    const bool used = instrument_ && instrument_->IsSlotUsed(i);
    if (i == active) {
      // red on white while the selector is the focused field, black on yellow otherwise
      w.SetColor(HasFocus() ? Theme::SlotSelector::focusFg : Theme::SlotSelector::activeFg);
      w.SetBackgroundColor(HasFocus() ? Theme::SlotSelector::focusBg : Theme::SlotSelector::activeBg);
    } else {
      w.SetColor(Theme::SlotSelector::fg(used));
      w.SetBackgroundColor(Theme::SlotSelector::bg(used));
    }

    w.DrawChar(position.x_ + 1, position.y_, '1' + i);

    ((AppWindow &)w).SwapColors();
    w.SetBackgroundColor(Theme::View::bg);
    w.DrawChar(position.x_, position.y_, char_button_left(active == i && pressed_));
    w.DrawChar(position.x_ + 2, position.y_, char_button_right(active == i && pressed_));

    position.x_ += 3;
  }
}

void RomplerSlotField::Step(int delta) {
  const int value = std::clamp(slot_.GetInt() + delta, 0, RomplerInstrument::SlotCount - 1);
  if (value == slot_.GetInt()) {
    return;
  }
  slot_.SetInt(value);
  SetChanged();
  NotifyObservers(reinterpret_cast<I_ObservableData *>(static_cast<uintptr_t>(slot_.GetToken())));
}

void RomplerSlotField::ProcessArrow(ButtonMask mask) {
  if (mask == BM_LEFT) {
    Step(-1);
  } else if (mask == BM_RIGHT) {
    Step(+1);
  }
}

void RomplerSlotField::OnClick() {
  SetChanged();
  NotifyObservers(reinterpret_cast<I_ObservableData *>(static_cast<uintptr_t>(Token::ActionRomplerLoad)));
}

int RomplerSlotField::GetFocusOffset() {
  // each slot box is 3 characters wide
  return 1 + 3 * std::clamp(slot_.GetInt(), 0, RomplerInstrument::SlotCount - 1);
}

RomplerNoteField::RomplerNoteField(const GUIPoint &position, Variable &v, const char *format)
    : UINoteVarField(position, v, format, 0, 0x7F, 1, 0x0C) {
}

void RomplerNoteField::Draw(GUIWindow &w, int offset) {
  if (src_.GetInt() <= 0x7F) {
    UINoteVarField::Draw(w, offset);
    return;
  }

  GUIPoint position = GetPosition();
  position.y_ += offset;
  char buffer[MAX_FIELD_WIDTH + 1];
  npf_snprintf(buffer, sizeof(buffer), format_, "---");
  focusWidth_ = DrawLabeledField(w, position, buffer);
}

void RomplerNoteField::ProcessArrow(ButtonMask mask) {
  if (src_.GetInt() <= 0x7F) {
    UINoteVarField::ProcessArrow(mask);
    return;
  }
  // no notes yet: start in the middle of the keyboard
  src_.SetInt(60);
  SetChanged();
  NotifyObservers(reinterpret_cast<I_ObservableData *>(static_cast<uintptr_t>(src_.GetToken())));
}

/******************************************************************************
 * view                                                                       *
 ******************************************************************************/

RomplerEditView::RomplerEditView(GUIWindow &w, ViewData *data)
    : FieldView(w, data), slotVar_(Token::VarRomplerSlot, 0), lowVar_(Token::VarRomplerNoteLow, 0),
      highVar_(Token::VarRomplerNoteHigh, 0), rootVar_(Token::SampleInstrumentRootNote, 60),
      fineVar_(Token::SampleInstrumentFineTune, 0), offsetVar_(Token::SampleInstrumentStart, 0),
      loopModeVar_(Token::SampleInstrumentLoopMode, SampledLoopModeNames, SILM_LAST, 0),
      loopStartVar_(Token::SampleInstrumentLoopStart, 0), loopEndVar_(Token::SampleInstrumentEnd, 0),
      attackVar_(Token::SampleInstrumentAttack, 0), decayVar_(Token::SampleInstrumentDecay, 0),
      sustainVar_(Token::SampleInstrumentSustain, 0xFF), releaseVar_(Token::SampleInstrumentRelease, 0),
      volumeVar_(Token::VarRomplerVolume, 0xFF), slotField_(GUIPoint(SlotBoxX, SlotRow), slotVar_),
      instrument_(nullptr), instrumentIndex_(0), sampleSize_(0), graphFieldPos_(GraphXOffset, GraphYOffset),
      graphField_(graphFieldPos_, GraphField::BitmapWidth, GraphField::BitmapHeight), initialDraw_(false),
      hadModal_(false), playKeyHeld_(false), previewActive_(false) {
  graphField_.SetShowBaseline(true);
}

RomplerEditView::~RomplerEditView() {
  stopPreview();
}

void RomplerEditView::Reset() {
  stopPreview();
  instrument_ = nullptr;
  instrumentIndex_ = 0;
  sampleSize_ = 0;
  hadModal_ = false;
  playKeyHeld_ = false;
  slotVar_.SetInt(0, false);
  graphField_.Reset();
  graphField_.SetShowBaseline(true);
}

RomplerInstrument *RomplerEditView::currentInstrument() {
  if (!viewData_ || !viewData_->project_) {
    return nullptr;
  }
  InstrumentBank *bank = viewData_->project_->GetInstrumentBank();
  return bank ? AsRompler(bank->GetInstrument(viewData_->currentInstrumentID_)) : nullptr;
}

uint8_t RomplerEditView::activeSlot() {
  return static_cast<uint8_t>(std::clamp(slotVar_.GetInt(), 0, RomplerInstrument::SlotCount - 1));
}

void RomplerEditView::OnFocus() {
  stopPreview();
  // coming back from the sample editor, which was opened on the project pool
  viewData_->isShowingSampleEditorProjectPool = false;
  instrumentIndex_ = static_cast<int32_t>(viewData_->currentInstrumentID_);
  instrument_ = currentInstrument();
  playKeyHeld_ = false;
  initialDraw_ = true;
  hadModal_ = false;

  // back from the preset list with a preset loaded: the first slot is edited
  if (viewData_->romplerPresetApplied) {
    slotVar_.SetInt(0, false);
    viewData_->romplerPresetApplied = false;
  }

  // back from Load: the sample goes into the slot that is edited
  if (viewData_->shouldAssignImportedSample && viewData_->lastImportedSampleIndex >= 0) {
    if (instrument_) {
      instrument_->AssignSampleToSlot(activeSlot(), viewData_->lastImportedSampleIndex);
    }
    viewData_->shouldAssignImportedSample = false;
    viewData_->lastImportedSampleIndex = -1;
  }

  clearWaveformRegion();
  graphField_.Reset();
  graphField_.SetShowBaseline(true);
  instrumentChanged();
}

void RomplerEditView::LoseFocus() {
  stopPreview();
  clearWaveformRegion();
}

void RomplerEditView::loadSlotVariables() {
  if (!instrument_) {
    return;
  }
  const rompler_slot_t &s = instrument_->GetSlot(activeSlot());
  lowVar_.SetInt(s.hasRange() ? s.low : RomplerInstrument::NoNote, false);
  highVar_.SetInt(s.hasRange() ? s.high : RomplerInstrument::NoNote, false);
  rootVar_.SetInt(s.rootNote, false);
  fineVar_.SetInt(s.fineTune, false);
  offsetVar_.SetInt(s.offset, false);
  loopModeVar_.SetInt(s.loopMode, false);
  loopStartVar_.SetInt(s.loopStart, false);
  loopEndVar_.SetInt(s.loopEnd, false);
  attackVar_.SetInt(s.attack, false);
  decayVar_.SetInt(s.decay, false);
  sustainVar_.SetInt(s.sustain, false);
  releaseVar_.SetInt(s.release, false);
  volumeVar_.SetInt(s.volume, false);
}

void RomplerEditView::buildFieldLayout() {
  for (auto &f : rangeField_) {
    f.RemoveObserver(*this);
  }
  for (auto &f : rootField_) {
    f.RemoveObserver(*this);
  }
  for (auto &f : intVarField_) {
    f.RemoveObserver(*this);
  }
  for (auto &f : hexVarField_) {
    f.RemoveObserver(*this);
  }
  for (auto &f : actionField_) {
    f.RemoveObserver(*this);
  }
  slotField_.RemoveObserver(*this);

  UIField *focus = GetFocus();
  int focusIndex = 0;
  int index = 0;
  for (auto field : fieldList_) {
    if (field == focus) {
      focusIndex = index;
    }
    index++;
  }

  ForgetFocus();
  fieldList_.clear();
  clearTitleLabels();
  rangeField_.clear();
  rootField_.clear();
  intVarField_.clear();
  hexVarField_.clear();
  actionField_.clear();

  slotField_.SetInstrument(instrument_);
  fieldList_.insert(fieldList_.end(), &slotField_);

  const int32_t length = static_cast<int32_t>(sampleSize_);
  const int32_t lastFrame = std::max<int32_t>(0, length - 1);
  const bool editable = instrument_ && !instrument_->IsReadOnly();
  etl::vector<UIField *, 16> slotFields;

  auto styled = [&](UIField &field, Color color) {
    field.SetLabelColor(color);
    field.SetFieldConfiguration(instrumentFieldConfiguration);
    field.SetActive(editable);
    fieldList_.insert(fieldList_.end(), &field);
  };

  GUIPoint position(LeftColumn, FirstFieldRow);
  const Color sample = Theme::SemanticColors::sample(true);

  // rows, left column: fine tune, root, top, bottom, "Volume" label, attack, decay, volume
  //                    right column: loop, offset, start, end, -, sustain, release
  position = GUIPoint(LeftColumn, FirstFieldRow);
  rootField_.emplace_back(position, rootVar_, "Root    :%-3.3s", 0, 0x7F, 1, 0x0C);
  styled(rootField_.back(), sample);
  addIndexToLine(5, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow);
  intVarField_.emplace_back(position, loopModeVar_, "Loop:%-7.7s", 0, SILM_LAST - 1, 1, 1);
  styled(intVarField_.back(), sample);
  addIndexToLine(6, position.y_);

  position = GUIPoint(LeftColumn, FirstFieldRow + 1);
  rangeField_.emplace_back(position, highVar_, "Top     :%-3.3s");
  styled(rangeField_.back(), sample);
  addIndexToLine(7, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow + 1);
  hexVarField_.emplace_back(position, offsetVar_, 7, "Offs:%7.7X", 0, lastFrame, 16);
  styled(hexVarField_.back(), GraphField::ColorForIndex(0));
  addIndexToLine(8, position.y_);

  position = GUIPoint(LeftColumn, FirstFieldRow + 2);
  rangeField_.emplace_back(position, lowVar_, "Bottom  :%-3.3s");
  styled(rangeField_.back(), sample);
  addIndexToLine(9, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow + 2);
  hexVarField_.emplace_back(position, loopStartVar_, 7, "Strt:%7.7X", 0, length, 16);
  styled(hexVarField_.back(), GraphField::ColorForIndex(1));
  addIndexToLine(10, position.y_);

  position = GUIPoint(LeftColumn, FirstFieldRow + 3);
  intVarField_.emplace_back(position, fineVar_, "Finetune:%3d", -50, 50, 1, 10);
  styled(intVarField_.back(), sample);
  addIndexToLine(11, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow + 3);
  hexVarField_.emplace_back(position, loopEndVar_, 7, "End :%7.7X", 0, length, 16);
  styled(hexVarField_.back(), GraphField::ColorForIndex(2));
  addIndexToLine(12, position.y_);

  // FirstFieldRow + 4: the "Volume" label, drawn in drawLabels()

  position = GUIPoint(LeftColumn, FirstFieldRow + 5);
  intVarField_.emplace_back(position, attackVar_, "Attack  : %2.2X", 0, 0xFF, 1, 0x10);
  styled(intVarField_.back(), Theme::SemanticColors::volume);
  addIndexToLine(13, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow + 5);
  intVarField_.emplace_back(position, sustainVar_, "Sustain : %2.2X", 0, 0xFF, 1, 0x10);
  styled(intVarField_.back(), Theme::SemanticColors::volume);
  addIndexToLine(14, position.y_);

  position = GUIPoint(LeftColumn, FirstFieldRow + 6);
  intVarField_.emplace_back(position, decayVar_, "Decay   : %2.2X", 0, 0xFF, 1, 0x10);
  styled(intVarField_.back(), Theme::SemanticColors::volume);
  addIndexToLine(15, position.y_, true);

  position = GUIPoint(RightColumn, FirstFieldRow + 6);
  intVarField_.emplace_back(position, releaseVar_, "Release : %2.2X", 0, 0xFF, 1, 0x10);
  styled(intVarField_.back(), Theme::SemanticColors::volume);
  addIndexToLine(16, position.y_);

  position = GUIPoint(LeftColumn, FirstFieldRow + 7);
  intVarField_.emplace_back(position, volumeVar_, "Volume  : %2.2X", 0, 0xFF, 1, 0x10);
  styled(intVarField_.back(), Theme::SemanticColors::volume);
  addIndexToLine(17, position.y_, true);

  // the actions
  position = GUIPoint(1, ActionRow);
  actionField_.emplace_back("Load", Token::ActionRomplerLoad, position);
  position.x_ += 6;
  actionField_.emplace_back("Edit", Token::ActionShowSampleEditor, position);
  position.x_ += 6;
  actionField_.emplace_back("Preset", Token::ActionRomplerPreset, position);
  position.x_ += 8;
  actionField_.emplace_back("Clear", Token::ActionRomplerClear, position);

  for (auto &action : actionField_) {
    fieldList_.insert(fieldList_.end(), &action);
  }

  for (auto &f : rangeField_) {
    f.AddObserver(*this);
  }
  for (auto &f : rootField_) {
    f.AddObserver(*this);
  }
  for (auto &f : intVarField_) {
    f.AddObserver(*this);
  }
  for (auto &f : hexVarField_) {
    f.AddObserver(*this);
  }
  for (auto &f : actionField_) {
    f.AddObserver(*this);
  }
  slotField_.AddObserver(*this);

  // the focus stays on the same row of the list
  index = 0;
  UIField *target = &slotField_;
  for (auto field : fieldList_) {
    if (index == focusIndex) {
      target = field;
    }
    index++;
  }
  SetFocus(target);
}

// what the instrument shows changed (other slot, load, clear, preset): everything is set up again
void RomplerEditView::instrumentChanged() {
  sampleSize_ = instrument_ ? static_cast<uint32_t>(instrument_->SlotLength(activeSlot())) : 0;
  loadSlotVariables();
  buildFieldLayout();
  graphField_.SetSampleSize(sampleSize_);
  graphField_.UpdateZoomWindow(zoomCenter());
  rebuildWaveform();
  graphField_.RequestFullRedraw();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void RomplerEditView::slotChanged() {
  stopPreview();
  instrumentChanged();
}

void RomplerEditView::applyField(Token token) {
  if (!instrument_) {
    return;
  }
  const uint8_t slot = activeSlot();
  rompler_slot_t s = instrument_->GetSlot(slot);

  switch (token) {
    case Token::VarRomplerNoteLow:
      s.low = static_cast<uint8_t>(lowVar_.GetInt());
      // a slot without notes gets a range of one note, a low note above the high one takes it along
      if (s.high > 0x7F || s.high < s.low) {
        s.high = s.low;
      }
      break;
    case Token::VarRomplerNoteHigh:
      s.high = static_cast<uint8_t>(highVar_.GetInt());
      if (s.low > 0x7F || s.low > s.high) {
        s.low = s.high;
      }
      break;
    case Token::SampleInstrumentRootNote:
      s.rootNote = static_cast<uint8_t>(rootVar_.GetInt());
      break;
    case Token::SampleInstrumentFineTune:
      s.fineTune = static_cast<int8_t>(fineVar_.GetInt());
      break;
    case Token::SampleInstrumentStart:
      s.offset = offsetVar_.GetInt();
      break;
    case Token::SampleInstrumentLoopMode:
      s.loopMode = static_cast<uint8_t>(loopModeVar_.GetInt());
      break;
    case Token::SampleInstrumentLoopStart:
      s.loopStart = loopStartVar_.GetInt();
      break;
    case Token::SampleInstrumentEnd:
      s.loopEnd = loopEndVar_.GetInt();
      break;
    case Token::SampleInstrumentAttack:
      s.attack = static_cast<uint8_t>(attackVar_.GetInt());
      break;
    case Token::SampleInstrumentDecay:
      s.decay = static_cast<uint8_t>(decayVar_.GetInt());
      break;
    case Token::SampleInstrumentSustain:
      s.sustain = static_cast<uint8_t>(sustainVar_.GetInt());
      break;
    case Token::SampleInstrumentRelease:
      s.release = static_cast<uint8_t>(releaseVar_.GetInt());
      break;
    case Token::VarRomplerVolume:
      s.volume = static_cast<uint8_t>(volumeVar_.GetInt());
      break;
    default:
      return;
  }

  // refused when read-only, corrected when out of range: the fields show what the slot has
  instrument_->UpdateSlot(slot, s);
  loadSlotVariables();

  updateMarkers();
  if (graphField_.UpdateZoomWindow(zoomCenter())) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
  } else {
    graphField_.DrawMarkers(*this);
  }
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void RomplerEditView::Update(Observable &o, I_ObservableData *d) {
  if (!hasFocus_) {
    return;
  }

  const uintptr_t token = (uintptr_t)d;
  switch (token) {
    case Token::VarRomplerSlot:
      slotChanged();
      break;
    case Token::ActionRomplerLoad:
      onLoad();
      break;
    case Token::ActionRomplerClear:
      onClear();
      break;
    case Token::ActionRomplerPreset:
      onPreset();
      break;
    case Token::ActionShowSampleEditor:
      showSampleEditor();
      break;
    default:
      applyField(static_cast<Token::enum_type>(token));
      break;
  }
}

/******************************************************************************
 * actions                                                                    *
 ******************************************************************************/

void RomplerEditView::showModal(ModalView *modal, ModalViewCallback callback) {
  stopPreview();
  // a modal can't draw over the waveform graphics
  clearWaveformRegion();
  DoModal(modal, callback);
}

void RomplerEditView::clearAfterModal(View &view) {
  view.ClearTextRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
  graphField_.RequestFullRedraw();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

void RomplerEditView::MessageCallback(View &v, ModalView &) {
  static_cast<RomplerEditView &>(v).clearAfterModal(v);
}

// ALT + ENTER: the settings of the active slot go to other slots, the modal picks the slots and the fields
bool RomplerEditView::onClone() {
  if (!instrument_ || instrument_->IsReadOnly()) {
    ToastView::GetInstance()->Show("Read only", &ttInfo, ToastDuration::regular);
    return false;
  }
  const uint8_t source = activeSlot();
  if (!instrument_->IsSlotUsed(source)) {
    ToastView::GetInstance()->Show("Nothing to clone", &ttInfo, ToastDuration::regular);
    return false;
  }

  RomplerCloneModal *modal = RomplerCloneModal::Create(*this, instrument_, source);
  showModal(modal, ModalViewCallback::create<&RomplerEditView::CloneCallback>());
  return true;
}

void RomplerEditView::CloneCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<RomplerEditView &>(v);
  self.clearAfterModal(v);
  if (dialog.GetReturnCode() != RomplerCloneModal::RCM_COPY) {
    return;
  }
  auto &modal = static_cast<RomplerCloneModal &>(dialog);
  self.applyClone(modal.GetTargetMask(), modal.GetFieldMask());
}

// the checked fields of the active slot are copied into the target slots, the range and the sample never are
void RomplerEditView::applyClone(uint8_t targets, uint8_t fields) {
  if (!instrument_ || instrument_->IsReadOnly()) {
    return;
  }
  const uint8_t source = activeSlot();
  const rompler_slot_t src = instrument_->GetSlot(source);

  for (uint8_t t = 0; t < RomplerInstrument::SlotCount; t++) {
    if (t == source || !(targets & (1 << t))) {
      continue;
    }
    rompler_slot_t s = instrument_->GetSlot(t);
    if (fields & RomplerCloneModal::F_ROOT) {
      s.rootNote = src.rootNote;
    }
    if (fields & RomplerCloneModal::F_FINETUNE) {
      s.fineTune = src.fineTune;
    }
    if (fields & RomplerCloneModal::F_SETTINGS) {
      // the sample with how it is played, the offsets are clamped to the sample by UpdateSlot
      s.sample = src.sample;
      s.gmEntry = src.gmEntry;
      s.loopMode = src.loopMode;
      s.offset = src.offset;
      s.loopStart = src.loopStart;
      s.loopEnd = src.loopEnd;
    }
    if (fields & RomplerCloneModal::F_ATTACK) {
      s.attack = src.attack;
    }
    if (fields & RomplerCloneModal::F_DECAY) {
      s.decay = src.decay;
    }
    if (fields & RomplerCloneModal::F_SUSTAIN) {
      s.sustain = src.sustain;
    }
    if (fields & RomplerCloneModal::F_RELEASE) {
      s.release = src.release;
    }
    if (fields & RomplerCloneModal::F_VOLUME) {
      s.volume = src.volume;
    }
    instrument_->UpdateSlot(t, s);
  }

  // the edited slot itself is unchanged, its fields are read back as they are
  loadSlotVariables();
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
  ToastView::GetInstance()->Show("Copied", &ttSuccess, ToastDuration::regular);
}

void RomplerEditView::onLoad() {
  if (!instrument_) {
    return;
  }
  // a read-only preset goes when a sample is loaded
  if (instrument_->IsReadOnly()) {
    MessageBox *mb = MessageBox::Create(*this, "Load", "All samples will be", "overridden, continue?", MBBF_YES_NO);
    showModal(mb, ModalViewCallback::create<&RomplerEditView::LoadConfirmCallback>());
    return;
  }
  ConfirmStopPlayback(Token::ActionRomplerLoad);
}

void RomplerEditView::LoadConfirmCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<RomplerEditView &>(v);
  self.clearAfterModal(v);
  if (dialog.GetReturnCode() == MBL_YES) {
    self.ConfirmStopPlayback(Token::ActionRomplerLoad);
  }
}

void RomplerEditView::ConfirmedStop(Token source) {
  if (source == Token::ActionRomplerLoad) {
    goToImport();
  }
}

// as ENTER twice on the sample of the instrument page: the sample browser, the sample goes into the edited slot
void RomplerEditView::goToImport() {
  if (!FileSystem::GetInstance()->exists(SAMPLES_LIB_DIR)) {
    MessageBox *mb = MessageBox::Create(*this, "Error", "Can't access the samplelib", MBBF_OK);
    showModal(mb, ModalViewCallback::create<&RomplerEditView::MessageCallback>());
    return;
  }
  stopPreview();
  SampleImportView::SetSourceViewType(VT_ROMPLER_EDIT);
  viewData_->importViewStartDir = SAMPLES_LIB_DIR;
  viewData_->shouldAssignImportedSample = true;
  Navigate(VT_IMPORT, vtRevealFromCenter);
}

void RomplerEditView::onClear() {
  if (!instrument_ || !instrument_->HasData()) {
    return;
  }
  MessageBox *mb = MessageBox::Create(*this, "Clear", "Clear ALL samples or", "only the ACTIVE one?",
                                      MBBF_ALL | MBBF_ACTIVE | MBBF_NO, MBBF_ACTIVE);
  showModal(mb, ModalViewCallback::create<&RomplerEditView::ClearCallback>());
}

void RomplerEditView::ClearCallback(View &v, ModalView &dialog) {
  auto &self = static_cast<RomplerEditView &>(v);
  self.clearAfterModal(v);
  if (!self.instrument_) {
    return;
  }
  const int code = dialog.GetReturnCode();
  // a read-only preset has no slots of its own, clearing the active one clears it all the same
  if (code == MBL_ALL || (code == MBL_ACTIVE && self.instrument_->IsReadOnly())) {
    self.instrument_->ClearAllSlots();
  } else if (code == MBL_ACTIVE) {
    self.instrument_->ClearSlot(self.activeSlot());
  } else {
    return;
  }
  self.instrumentChanged();
}

// the list of presets is a view of its own, it loads the preset and returns here
void RomplerEditView::onPreset() {
  if (!instrument_) {
    return;
  }
  stopPreview();
  Navigate(VT_ROMPLER_PRESET, vtRevealFromCenter);
}

// NAV + RIGHT and Edit: the sample editor with the sample of the slot, the GM bank samples are in the flash
bool RomplerEditView::showSampleEditor() {
  SamplePool *pool = SamplePool::GetInstance();
  if (!instrument_ || !pool) {
    return false;
  }
  const rompler_slot_t &s = instrument_->GetSlot(activeSlot());
  if (s.sample < 0 || s.sample >= pool->GetNameListSize()) {
    if (s.gmEntry >= 0 || instrument_->IsReadOnly()) {
      MessageBox *mb = MessageBox::Create(*this, "Edit", "The GM samples can't", "be edited", MBBF_OK);
      showModal(mb, ModalViewCallback::create<&RomplerEditView::MessageCallback>());
    }
    return false;
  }

  stopPreview();
  viewData_->sampleEditorFilename = pool->GetNameList()[s.sample];
  viewData_->isShowingSampleEditorProjectPool = true;
  SampleEditorView::SetSourceViewType(VT_ROMPLER_EDIT);
  Navigate(VT_SAMPLE_EDITOR, vtRevealFromCenter);
  return true;
}

/******************************************************************************
 * keys                                                                       *
 ******************************************************************************/

bool RomplerEditView::NavigationDown(ButtonMask direction) {
  if (direction == BM_LEFT) {
    stopPreview();
    Navigate(VT_INSTRUMENT, vtCollapse);
    return true;
  }
  if (direction == BM_RIGHT) {
    return showSampleEditor();
  }
  return false;
}

void RomplerEditView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  if (newButton == BM_NAV || (mask & BM_NAV)) {
    FieldView::ButtonDown(newButton, mask);
    return;
  }

  // EDIT + UP / DOWN: zoom
  if (mask == BM_EDIT && (newButton == BM_UP || newButton == BM_DOWN)) {
    adjustZoom(newButton == BM_UP ? +1 : -1);
    return;
  }

  if (IsChord(newButton, mask, BM_PLAY)) {
    if (!playKeyHeld_) {
      startPreview();
      playKeyHeld_ = true;
    }
    return;
  }

  // ALT + ENTER: clone the active slot
  if (IsChord(newButton, mask, BM_ENTER, BM_ALT)) {
    // when no dialog opened the release of ENTER must not reach the field below (it would open the import)
    swallowEnterUp_ = !onClone();
    return;
  }

  // on the slot row LEFT / RIGHT pick the slot
  if (GetFocus() == &slotField_ && mask == 0 && (newButton == BM_LEFT || newButton == BM_RIGHT)) {
    slotField_.Step(newButton == BM_RIGHT ? +1 : -1);
    return;
  }

  FieldView::ButtonDown(newButton, mask);
}

void RomplerEditView::ButtonUp(ButtonMask button, ButtonMask mask) {
  if (swallowEnterUp_ && button == BM_ENTER) {
    swallowEnterUp_ = false;
    return;
  }
  if (playKeyHeld_ && button == BM_PLAY) {
    playKeyHeld_ = false;
    stopPreview();
  }
  FieldView::ButtonUp(button, mask);
}

ContextLegend RomplerEditView::currentContextLegend() const {
  // a single button that is down (not an arrow): the chords that can follow
  if (chordHintButtons() == BM_ALT) {
    return ContextLegend::RomplerChordsAlt;
  }
  return ContextLegend::None;
}

void RomplerEditView::startPreview() {
  if (!instrument_) {
    return;
  }
  stopPreview();

  uint8_t note = 60;
  if (!instrument_->IsReadOnly()) {
    const rompler_slot_t &s = instrument_->GetSlot(activeSlot());
    if (!s.used() || !s.hasRange()) {
      return;
    }
    // the root note when the slot plays it, its lowest note otherwise
    note = (s.rootNote >= s.low && s.rootNote <= s.high) ? s.rootNote : s.low;
  }
  Player::GetInstance()->PlayNote(static_cast<uint16_t>(instrumentIndex_), PreviewChannel, note, 0x7F);
  previewActive_ = true;
}

void RomplerEditView::stopPreview() {
  if (!previewActive_) {
    return;
  }
  Player::GetInstance()->StopNote(static_cast<unsigned short>(instrumentIndex_), PreviewChannel);
  previewActive_ = false;
}

/******************************************************************************
 * drawing                                                                    *
 ******************************************************************************/

void RomplerEditView::rebuildWaveform() {
  graphField_.InvalidateWaveform();
  graphField_.BeginWaveformBuild();

  const int16_t *samples = instrument_ ? instrument_->SlotBuffer(activeSlot()) : nullptr;
  const int32_t channels = instrument_ ? std::max<int32_t>(1, instrument_->SlotChannelCount(activeSlot())) : 1;
  if (!samples || sampleSize_ == 0 || graphField_.ViewEnd() <= graphField_.ViewStart()) {
    graphField_.FinalizeWaveformBuild();
    return;
  }

  const uint32_t viewStart = graphField_.ViewStart();
  const uint32_t viewEnd = std::min(graphField_.ViewEnd(), sampleSize_);
  for (uint32_t i = viewStart; i < viewEnd; ++i) {
    graphField_.AccumulateSample(i, samples[i * channels]);
  }
  graphField_.FinalizeWaveformBuild();
}

void RomplerEditView::updateMarkers() {
  graphField_.SetMarkerCount(MarkerCount);
  if (!instrument_ || sampleSize_ == 0) {
    for (size_t i = 0; i < MarkerCount; i++) {
      graphField_.SetMarker(i, 0, false);
    }
    return;
  }
  const rompler_slot_t &s = instrument_->GetSlot(activeSlot());
  const bool loops = s.loopMode != SILM_ONESHOT;
  graphField_.SetMarker(0, static_cast<uint32_t>(s.offset), true);
  graphField_.SetMarker(1, static_cast<uint32_t>(s.loopStart), loops);
  graphField_.SetMarker(2, static_cast<uint32_t>(s.loopEnd), loops);
}

void RomplerEditView::drawWaveform() {
  if (!graphField_.WaveformValid()) {
    rebuildWaveform();
  }
  updateMarkers();
  graphField_.DrawGraph(*this);
}

void RomplerEditView::clearWaveformRegion() {
  GUIRect rect(graphFieldPos_.x_, graphFieldPos_.y_, GraphField::BitmapWidth, GraphField::BitmapHeight);
  DrawRect(rect, Theme::View::bg);
  isDirty_ = true;
  ((AppWindow &)w_).SetDirty();
}

// the zoom follows the offset that is edited
uint32_t RomplerEditView::zoomCenter() {
  UIField *focus = GetFocus();
  Variable *var = focus ? focus->GetVariable() : nullptr;
  int32_t center = offsetVar_.GetInt();
  if (var == &loopStartVar_) {
    center = loopStartVar_.GetInt();
  } else if (var == &loopEndVar_) {
    center = loopEndVar_.GetInt();
  }
  return static_cast<uint32_t>(std::max<int32_t>(0, center));
}

void RomplerEditView::adjustZoom(int32_t delta) {
  if (sampleSize_ == 0) {
    return;
  }
  if (graphField_.AdjustZoom(delta, zoomCenter())) {
    graphField_.InvalidateWaveform();
    graphField_.RequestFullRedraw();
    isDirty_ = true;
    ((AppWindow &)w_).SetDirty();
  }
}

void RomplerEditView::drawLabels() {
  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::SemanticColors::sample(true));
  DrawString(1, SlotRow, "Sample");

  char buffer[SCREEN_WIDTH + 1];
  char name[MAX_INSTRUMENT_FILENAME_LENGTH + 1] = {0};
  SetColor(Theme::View::fg);
  if (instrument_ && instrument_->IsReadOnly()) {
    // the preset is played as it is, the slots can't be edited
    npf_snprintf(buffer, sizeof(buffer), "Preset " char_symbol_lock_s " %-18.18s",
                 GMBank::nameForPreset(instrument_->GetPreset()));
  } else {
    if (instrument_) {
      instrument_->SlotSampleName(activeSlot(), name, sizeof(name));
    }
    npf_snprintf(buffer, sizeof(buffer), "%-30.30s", name[0] ? name : "No sample");
  }
  DrawString(1, NameRow, buffer);

  SetColor(Theme::View::inactive);
  DrawString(LeftColumn, FirstFieldRow + 4, "Volume");

  SetColor(Theme::View::inactive);
  DrawString(23, LegendRow, "Zoom " char_button_edit_s "+" char_button_up_s char_button_down_s);
}

void RomplerEditView::DrawView() {
  DrawTitle(char_back_s " Rompler Samples");

  const bool hasModal = HasModalView();
  if (!hasModal) {
    // only the text below the graph, clearing the rows of the graph wipes its pixels
    const int firstRowBelowGraph = (GraphYOffset + GraphField::BitmapHeight) / CHAR_HEIGHT;
    ClearTextRect(0, firstRowBelowGraph, SCREEN_WIDTH, SCREEN_HEIGHT - firstRowBelowGraph);
  }

  drawLabels();

  if (hasModal) {
    if (GetFocus() == 0 && !fieldList_.empty()) {
      SetFocus(*fieldList_.begin());
    }
    for (auto it = fieldList_.begin(); it != fieldList_.end(); ++it) {
      (*it)->Draw(w_);
    }
  } else {
    FieldView::Redraw();
    // ALT held: the legend over the bottom rows, drawn after the fields so it is not overwritten
    if (drawContextLegendInfoArea()) {
      // the spot of the map next to the legend stays black
      SetColor(Theme::View::fg);
      SetBackgroundColor(Theme::View::bg);
      for (int y = SCREEN_HEIGHT - 5; y < SCREEN_HEIGHT; y++) {
        DrawString(0, y, "     ");
      }
    }
  }

  // the waveform last: everything else is flushed first, so the text can't overwrite the graphics
  if (!hasModal) {
    ((AppWindow &)w_).Flush();
    drawWaveform();
  }
}

void RomplerEditView::AnimationUpdate() {
  ScreenView::AnimationUpdate();

  const bool hasModal = HasModalView();
  if (hadModal_ && !hasModal) {
    graphField_.RequestFullRedraw();
    isDirty_ = true;
  }
  if (initialDraw_) {
    graphField_.RequestFullRedraw();
    isDirty_ = true;
    initialDraw_ = false;
  }
  hadModal_ = hasModal;
}
