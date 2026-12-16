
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

#ifndef _SAMPLE_EDITOR_VIEW_H_
#define _SAMPLE_EDITOR_VIEW_H_

#include "Application/Instruments/InstrumentNameVariable.h"
#include "Application/Instruments/SampleBaseInstrument.h"
#include "Application/Instruments/SampleEditAction.h"
#include "Application/Instruments/WavHeader.h"
#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UIStaticField.h"
#include "BaseClasses/UITextField.h"
#include "FieldView.h"
#include "Foundation/Observable.h"
#include "Foundation/Variables/StringVariable.h"
#include "GraphField.h"
#include "ViewData.h"

class SampleEditorView : public FieldView, public I_Observer {
public:
  enum SampleEditOperation { Trim = 0, Normalize };

  SampleEditorView(GUIWindow &w, ViewData *data);
  virtual ~SampleEditorView();
  void Reset();

  void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  bool NavigationDown(ButtonMask direction) override;
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  virtual void DrawView();
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int) {};
  virtual void OnFocus();

  // Observer for action callback
  void Update(Observable &, I_ObservableData *);

  void AnimationUpdate() override;

  // Static method to set which view will open the SampleImportView
  static void SetSourceViewType(ViewType vt);

  // Track which view opened the SampleImportView (default to project view)
  static ViewType sourceViewType_;

protected:
private:
  void onConfirmApplyOperation(View &view, ModalView &dialog);
  void onConfirmOverwriteSave(View &view, ModalView &dialog);
  void onOperationFailedAck(View &view, ModalView &dialog);
  void onEditActionFinished(View &view, ModalView &dialog);
  void onSimpleModalDismiss(View &view, ModalView &dialog);

  // Helper methods
  void addAllFields();
  void addNameTextField(I_Instrument *instr, GUIPoint &position);
  void updateSampleParameters();
  uint32_t selectionCenterSample() const;
  // the marker of the field below the graph is the current one
  void updateSelectedMarkerFromFocus();
  const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &activeFilename() const;
  bool prepareWorkingCopyTarget();
  bool beginWorkingCopy();
  void removePartialWorkingCopy();
  bool beginEditAction(bool clearRegion);
  void discardWorkingCopy();
  bool commitWorkingCopy(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &targetFilename);
  void assignWorkingFilename();
  bool buildSiblingPath(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &srcFilename, etl::string_view siblingName,
                        etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &outFilename) const;
  bool resolveSaveFilename(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &filename);
  bool fileExists(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &filename);
  void attemptSave(bool loadToPool);
  void confirmSave(bool loadToPool);
  void showSaveFailedDialog();
  void showLoadToPoolFailedDialog();
  void loadSample(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> path, bool isProjectSampleFile);
  bool reloadEditedSample();
  bool saveSample(etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &savedFilename);
  bool loadSampleToPool(const etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> &savedFilename);
  bool startSelectedOperation();
  bool finishActiveAction();
  bool finishTrim();
  bool finishNormalize();
  void showOperationFailed();
  void repaintAfterModal();
  void navigateToView(ViewType vt);
  SampleBaseInstrument *getCurrentSampleInstrument();
  void clearWaveformRegion();
  void rebuildWaveform();
  void updateGraphMarkers();
  void updateZoomWindow();
  void adjustZoom(int32_t delta);
  // asks to apply an operation to the selection, the buttons of the operations call it
  void confirmOperation(SampleEditOperation operation);
  // EDIT + LEFT / RIGHT: moves the current marker (start or end), one sample at the last zoom level
  void moveMarker(int direction);
  // EDIT + ENTER + LEFT / RIGHT: the current marker moves to the next zero crossing of the left channel, the end of
  // the sample if there is none. It does not pass the other marker.
  void moveMarkerToZeroCrossing(int direction);
  bool findZeroCrossing(uint32_t from, int direction, uint32_t &found);
  // the labels and the legend around the graph, as in the sample slicer
  void drawStatusLabels();
  void drawHelpLegend();

  // UI fields
  etl::vector<UIIntVarField, 1> intVarField_;
  etl::vector<UIActionField, 5> actionField_;
  etl::vector<UIStaticField, 4> staticField_;
  etl::vector<UITextField<MAX_INSTRUMENT_NAME_LENGTH>, 1> nameTextField_;

  // Flag to force redraw of waveform
  // This is required because we try to not redraw the full waveform as doing so
  // is quite slow
  bool fullWaveformRedraw_;

  // Playback state
  bool isPlaying_;
  bool isSingleCycle_; // Whether the sample is a single cycle waveform
  bool playKeyHeld_;   // Flag to track when the play key is being held down

  // Cached sample parameters
  uint32_t start_ = 0;
  uint32_t end_ = 0;

  void DrawWaveForm();

  float playbackPosition_;      // Current playback position as normalized value (0.0
                                // - 1.0)
  uint32_t playbackStartFrame_; // Animation frame when playback started
  uint32_t lastAnimationTime_;  // Timestamp of the last animation frame
  System *sys_;
  uint32_t tempSampleSize_ = 0;
  WavHeaderInfo headerInfo_{};
  bool headerValid_ = false;
  static int16_t chunkBuffer_[512 * 2];
  // Use an empty default name - we don't want to populate with sample
  // filename The display name will still be shown on the phrase screen via
  // GetDisplayName()
  etl::string<MAX_INSTRUMENT_NAME_LENGTH> filename;

  // Variables to back the UI fields
  Variable startVar_;
  Variable endVar_;
  StringVariable<MAX_INSTRUMENT_FILENAME_LENGTH> filenameVar_;
  Variable operationVar_;
  // the marker that is moved, start or end
  Variable markerVar_;
  UIIntVarField *markerField_ = nullptr;
  // the ENTER that opened the view is released in it, that is not a click
  bool ignoreEnterRelease_ = false;

  GUIWindow &win;

  GUIPoint graphFieldPos_;
  GraphField graphField_;

  enum SelectedMarker { MarkerStart = 0, MarkerEnd };
  SelectedMarker selectedMarker_ = MarkerStart;

  etl::string<MAX_INSTRUMENT_FILENAME_LENGTH> workingFilename_;
  bool hasWorkingCopy_ = false;
  // the edit that is running in the progress dialog
  CopyAction copyAction_;
  TrimAction trimAction_;
  NormalizeAction normalizeAction_;
  SampleEditAction *activeAction_ = nullptr;
  SampleEditOperation activeOperation_ = SampleEditOperation::Trim;
  bool pendingOverwriteLoadToPool_ = false;
  bool hadModal_ = false;
};
#endif
