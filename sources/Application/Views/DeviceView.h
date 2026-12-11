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

#ifndef _DEVICE_VIEW_H_
#define _DEVICE_VIEW_H_

#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIHexVarField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UISwatchField.h"
#include "FieldView.h"
#include "Foundation/Observable.h"
#include "ViewData.h"

class DeviceView : public FieldView, public I_Observer {
public:
  DeviceView(GUIWindow &w, ViewData *data);
  virtual ~DeviceView();

  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask);
  void ButtonUp(ButtonMask button, ButtonMask mask) override;
  bool NavigationDown(ButtonMask direction) override;
  virtual void DrawView();
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int) {};
  virtual void OnFocus();
  void OnFocusLost() override;

  // Observer for action callback

  void Update(Observable &, I_ObservableData *);

protected:
  virtual void ConfirmedStop(Token sender) override;
  void ConfirmReboot();
  void ConfirmMassStorage();
  // the audio out is applied at boot: asks to reboot (when ENTER is released on the field with a changed
  // value), and reboots or takes the change back
  void ConfirmAudioOut();
  void OnAudioOutDialog(View &v, ModalView &dialog);

private:
  etl::vector<UIIntVarField, 13> intVarField_;
  // the fields for the midi ports, only where the ports are the ones of the system
  UIIntVarField *midiInField_ = nullptr;
  UIIntVarField *midiOutField_ = nullptr;
  // the audio out field, not on the pico build
  UIIntVarField *audioOutField_ = nullptr;
  etl::vector<UIActionField, 3> actionField_;
  etl::vector<UIHexVarField, 16> hexVarField_;
  bool configDirty_ = false;
  // the audio out the device runs with, the value of the config when the view was created
  int appliedAudioOut_ = 0;
};
#endif
