/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _ROMPLER_EDIT_VIEW_H_
#define _ROMPLER_EDIT_VIEW_H_

#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIHexVarField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UINoteVarField.h"
#include "FieldView.h"
#include "Foundation/Observable.h"
#include "Foundation/Variables/Variable.h"
#include "GraphField.h"
#include "ViewData.h"
#include <cstdint>

class RomplerInstrument;

// The row of the 8 slots: a used slot is white on light grey, an unused one black on dark grey, the one being edited
// black on yellow. LEFT / RIGHT (also ENTER + LEFT / RIGHT) pick the slot.
class RomplerSlotField : public UIField, public Observable {
public:
  RomplerSlotField(const GUIPoint &position, Variable &slot);
  void SetInstrument(RomplerInstrument *instrument) {
    instrument_ = instrument;
  }
  void Draw(GUIWindow &w, int offset = 0) override;
  // ENTER loads a sample into the active slot, the same as the Load button
  void OnClick() override;
  void ProcessArrow(ButtonMask mask) override;
  // the focus rect sits on the box of the active slot
  int GetFocusOffset() override;
  Variable *GetVariable() override {
    return &slot_;
  }
  // moves the selection by delta slots
  void Step(int delta);

private:
  Variable &slot_;
  RomplerInstrument *instrument_ = nullptr;
};

// A note of the range of a slot, "---" while the slot has no notes (above 0x7F). An arrow on "---" starts at C-5.
class RomplerNoteField : public UINoteVarField {
public:
  RomplerNoteField(const GUIPoint &position, Variable &v, const char *format);
  void Draw(GUIWindow &w, int offset = 0) override;
  void ProcessArrow(ButtonMask mask) override;
};

// Edits the sample slots of a Rompler: the waveform of the slot on top, the slot row, its settings in two columns and
// Load / Clear / Preset / Edit below. Modeled on the SampleSlicesView.
class RomplerEditView : public FieldView, public I_Observer {
public:
  RomplerEditView(GUIWindow &w, ViewData *data);
  ~RomplerEditView() override;
  void Reset();

  void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  bool NavigationDown(ButtonMask direction) override;
  void DrawView() override;
  void OnPlayerUpdate(PlayerEventType, unsigned int) override {};
  void OnFocus() override;
  void LoseFocus() override;
  void AnimationUpdate() override;
  void Update(Observable &o, I_ObservableData *d) override;
  // ALT held: the legend of the chords that can follow
  ContextLegend currentContextLegend() const override;

protected:
  void ConfirmedStop(Token source) override;

private:
  static void LoadConfirmCallback(View &v, ModalView &dialog);
  static void ClearCallback(View &v, ModalView &dialog);
  static void MessageCallback(View &v, ModalView &dialog);
  static void CloneCallback(View &v, ModalView &dialog);

  RomplerInstrument *currentInstrument();
  uint8_t activeSlot();
  void buildFieldLayout();
  // the variables of the fields from the slot that is edited
  void loadSlotVariables();
  // a field of the slot was changed: into the slot (the instrument may correct it)
  void applyField(Token token);
  void slotChanged();
  void instrumentChanged();

  void onLoad();
  void goToImport();
  void onClear();
  void onPreset();
  // ALT + ENTER: clone the settings of the active slot into other slots
  bool onClone(); // false when no dialog opened
  void applyClone(uint8_t targets, uint8_t fields);
  bool showSampleEditor();
  void showModal(ModalView *modal, ModalViewCallback callback);
  void clearAfterModal(View &view);

  void rebuildWaveform();
  void drawWaveform();
  void updateMarkers();
  void clearWaveformRegion();
  uint32_t zoomCenter();
  void adjustZoom(int32_t delta);
  void drawLabels();

  void startPreview();
  void stopPreview();

  Variable slotVar_;
  Variable lowVar_;
  Variable highVar_;
  Variable rootVar_;
  Variable fineVar_;
  Variable offsetVar_;
  Variable loopModeVar_;
  Variable loopStartVar_;
  Variable loopEndVar_;
  Variable attackVar_;
  Variable decayVar_;
  Variable sustainVar_;
  Variable releaseVar_;
  Variable volumeVar_;

  RomplerSlotField slotField_;
  etl::vector<RomplerNoteField, 2> rangeField_;
  etl::vector<UINoteVarField, 1> rootField_;
  etl::vector<UIIntVarField, 7> intVarField_;
  etl::vector<UIHexVarField, 3> hexVarField_;
  etl::vector<UIActionField, 4> actionField_;

  RomplerInstrument *instrument_;
  int32_t instrumentIndex_;
  uint32_t sampleSize_;
  GUIPoint graphFieldPos_;
  GraphField graphField_;
  bool initialDraw_;
  bool hadModal_;
  bool playKeyHeld_;
  bool swallowEnterUp_ = false; // the release of the ENTER of ALT + ENTER is not for the field
  bool previewActive_;
};

#endif
