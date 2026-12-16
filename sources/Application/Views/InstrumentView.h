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

#ifndef _INSTRUMENT_VIEW_H_
#define _INSTRUMENT_VIEW_H_

#include "Application/AppWindow.h"
#include "Application/Instruments/InstrumentNameVariable.h"
#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIBitmaskVarField.h"
#include "BaseClasses/UIHexVarField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UIIntVarOffField.h"
#include "BaseClasses/UINoteVarField.h"
#include "BaseClasses/UIStaticField.h"
#include "BaseClasses/UITabField.h"
#include "BaseClasses/UITextField.h"
#include "Externals/etl/include/etl/string.h"
#include "Externals/etl/include/etl/vector.h"
#include "FieldView.h"
#include "Foundation/Observable.h"
#include "Foundation/Variables/Variable.h"
#include "Foundation/Variables/WatchedVariable.h"
#include "ViewData.h"
#include <cstddef>

class SampleBaseInstrument;

class InstrumentView : public FieldView, public I_Observer {
public:
  InstrumentView(GUIWindow &w, ViewData *data);
  virtual ~InstrumentView();
  void Reset();

  void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  bool NavigationDown(ButtonMask direction) override;
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  virtual void DrawView();
  void DrawViewDrum();
  void DrawViewChiptune();
  void DrawViewMIDI();
  void DrawViewSample();
  void DrawViewSample_GMInstrument();
  void DrawViewStack();
  void DrawViewLSDJKit();
  void AnimationUpdateSample();
  virtual void AnimationUpdate() override;
  ContextLegend currentContextLegend() const override;
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int) {};
  virtual void OnFocus();
  void onInstrumentTypeChange(bool updateUI = false);
  bool checkInstrumentModified();
  void resetInstrumentToDefaults();
  void applyProposedTypeChangeUI();
  virtual void SetFocus(UIField *field) override;

protected:
  void addIndexToLine(uint8_t index, uint8_t line, bool left = false);
  void warpToNext(int offset);
  void onInstrumentChange();
  void fillRomplerParameters();
  void fillMidiParameters();
  void fillChiptuneParameters();
  void fillDrumParameters();
  void fillStackParameters();
  void fillNoneParameters();
  void fillLSDJKitParameters();
  I_Instrument *getInstrument();
  void Update(Observable &o, I_ObservableData *d);
  void refreshInstrumentFields();
  void addNameTextField(I_Instrument *instr, const GUIPoint &position);
  void handleInstrumentExport();

  const GUIRect GetFocusRect() override;
  virtual void ConfirmedStop(Token source);

private:
  void updateSliceCount(SampleBaseInstrument *instrument);

  void onConfirmInstrumentTypeChange(View &view, ModalView &dialog);
  void onConfirmResetInstrument(View &view, ModalView &dialog);
  void onConfirmSampleChange(View &view, ModalView &dialog);
  void onConfirmGMInstrumentChange(View &view, ModalView &dialog);
  void onConfirmExportOverwrite(View &view, ModalView &dialog);

  void AddVolumeRow(int y = SCREEN_HEIGHT - 3);
  void AddTableRow(int y = SCREEN_HEIGHT - 1);

  void goToModulationPage();
  void goToInstrumentPage();
  void goToImport();
  void changeInstrumentType();
  void startDrumPreview();
  void stopDrumPreview();

  bool drumPreviewActive_ = false;
  int previewInstrument_ = 0;

  size_t sliceCount_ = 0;
  Project *project_;
  UIField *lastFocus_ = nullptr;
  WatchedVariable instrumentType_;
  int lastSampleIndex_;
  bool suppressSampleChangeWarning_;
  int lastGMInstrument_ = -1; // NO_GM_INSTRUMENT
  bool suppressGMChangeWarning_ = false;
  unsigned int scrollStartTime_ = 0;

  bool mapVisible_ = false;

  // Variables for export confirmation dialog
  I_Instrument *pendingPurgeInstrument_ = nullptr;
  SampleBaseInstrument *pendingSampleChangeInstrument_ = nullptr;
  int pendingSampleChangeNewIndex_ = -1;
  SampleBaseInstrument *pendingGMChangeInstrument_ = nullptr;
  int pendingGMChangeNewValue_ = -1; // NO_GM_INSTRUMENT
  I_Instrument *exportInstrument_ = nullptr;
  etl::string<MAX_INSTRUMENT_NAME_LENGTH> exportName_;
  InstrumentType pendingInstrumentType_ = IT_NONE;

  UIField *gmInputField_ = nullptr;
  UIField *sampleInputField_ = nullptr;
  UIField *loopField_ = nullptr;
  UIField *offsetField_ = nullptr;
  UIField *fromField_ = nullptr;
  UIField *toField_ = nullptr;

  // the GM instrument and the sample are exclusive sources: marks the fields of the one in use as active
  void setSampleState();

  etl::vector<UITabField, 1> typeVarField_;
  etl::vector<UIActionField, 3> persistentActionField_;
  etl::vector<UIIntVarField, 40> intVarField_;
  etl::vector<UINoteVarField, 1> noteVarField_;
  etl::vector<UIStaticField, 32> staticField_;
  etl::vector<UIHexVarField, 12> hexVarField_;
  etl::vector<UIIntVarOffField, 3> intVarOffField_;
  etl::vector<UIActionField, 1> sampleActionField_;
  etl::vector<UIBitmaskVarField, 3> bitmaskVarField_;
  etl::vector<UITextField<MAX_INSTRUMENT_NAME_LENGTH>, 1> nameTextField_;
  etl::vector<InstrumentNameVariable, 1> nameVariables_;
};
#endif
