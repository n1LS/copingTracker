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

#ifndef _PROJECT_VIEW_H_
#define _PROJECT_VIEW_H_

#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UIStaticField.h"
#include "BaseClasses/UITempoField.h"
#include "BaseClasses/UITextField.h"
#include "FieldView.h"
#include "Foundation/Observable.h"
#include "ViewData.h"
#include <stdint.h>

template <uint8_t MaxLength> class UITextField;

class ProjectView : public FieldView, public I_Observer {
public:
  ProjectView(GUIWindow &w, ViewData *data);
  virtual ~ProjectView();
  void Reset();

  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  bool NavigationDown(ButtonMask direction) override;
  virtual void DrawView();
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int) {};
  virtual void OnFocus();

  etl::string<MAX_PROJECT_NAME_LENGTH> getProjectName() {
    return etl::string<MAX_PROJECT_NAME_LENGTH>(nameField_->GetString().c_str());
  };

  etl::string<MAX_PROJECT_NAME_LENGTH> getOldProjectName() {
    return oldProjName_;
  };

  Project *getProject() {
    return viewData_->GetProject();
  }

  void clearSaveAsFlag() {
    saveAsFlag_ = false;
    oldProjName_ = getProjectName();
  };

  // Observer for action callback

  void Update(Observable &, I_ObservableData *);

  void OnPurgeInstruments();
  void OnPurge();
  void OnQuit();

  virtual void ConfirmedStop(Token source) override;
  void goToSampleImport();

  // Leaving the view with an unsaved rename asks "Save project rename?" first, the navigation continues after the
  // answer
  void requestExit(ViewType target, ViewTransition transition);
  void finishExit();
  void cancelExit();
  void discardRename();

private:
  bool canRenderFromFirstSongRow() const;

  void drawTitleText();

  Project *project_;
  // Debug
  unsigned long lastTick_;
  unsigned long lastClock_;

  void AlertRenderFail(const char *title);

  // Statically allocated field vectors
  etl::vector<UITempoField, 1> tempoField_;
  etl::vector<UIIntVarField, 9> intVarField_;
  etl::vector<UIActionField, 10> actionField_;
  etl::vector<UIStaticField, 3> staticField_;
  etl::vector<UITextField<MAX_PROJECT_NAME_LENGTH>, 1> textField_;

  // References to specific fields that need direct access
  UITextField<MAX_PROJECT_NAME_LENGTH> *nameField_;
  bool saveAsFlag_ = false;
  // the slot of the animation that turns the old name into the random one, AnimationPool::InvalidSlot when none runs
  int nameAnimation_ = -1;
  void animateName(const char *from, const char *to);
  etl::string<MAX_PROJECT_NAME_LENGTH> oldProjName_;

  // navigation waiting for the answer of the rename dialog
  bool exitPending_ = false;
  ViewType exitTarget_ = VT_PROJECT;
  ViewTransition exitTransition_ = vtNone;
};
#endif
