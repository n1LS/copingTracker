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

#include "DeviceView.h"
#include "Application/AppWindow.h"
#include "Application/Commands/EventDispatcher.h"
#include "Application/Model/Scale.h"
#include "Application/Persistency/PersistencyService.h"
#include "Application/Utils/char.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/SampleEditorView.h"
#include "BaseClasses/UIActionField.h"
#include "BaseClasses/UIIntVarField.h"
#include "BaseClasses/UITempoField.h"
#include "Foundation/Constants/Version.h"
#include "Services/Audio/Audio.h"
#include "Services/Midi/MidiService.h"
#include "System/System/System.h"
#include "UIFramework/SimpleBaseClasses/EventManager.h"
#include <nanoprintf.h>

static void BootselCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    System *sys = System::GetInstance();
    sys->SystemBootloader();
  }
}

static void MassStorageCallback(View &v, ModalView &dialog) {
  if (dialog.GetReturnCode() == MBL_YES) {
    System *sys = System::GetInstance();
    sys->SystemMassStorage();
  }
}

DeviceView::DeviceView(GUIWindow &w, ViewData *data) : FieldView(w, data) {
  GUIPoint position = GetAnchor();

  auto config = Config::GetInstance();

  Variable *v;
  MidiService *midi = MidiService::GetInstance();
  Variable *inPort = midi ? midi->PortVariable(MIDI_PORT_IN) : nullptr;
  Variable *outPort = midi ? midi->PortVariable(MIDI_PORT_OUT) : nullptr;
  if (inPort && outPort) {
    // the ports are the ones of the system: one to receive from, one to send to. The lists are filled in OnFocus.
    intVarField_.emplace_back(position, *inPort, "MIDI in      :%-12.12s", 0, 0, 1, 1);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    intVarField_.back().AddObserver(*this);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
    midiInField_ = &intVarField_.back();

    position.y_ += 1;
    intVarField_.emplace_back(position, *outPort, "MIDI out     :%-12.12s", 0, 0, 1, 1);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    intVarField_.back().AddObserver(*this);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
    midiOutField_ = &intVarField_.back();
  } else {
    v = config->FindVariable(Token::VarMidiDevice);
    intVarField_.emplace_back(position, *v, "MIDI device  :%-12s", 0, 3, 1, 1);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    intVarField_.back().AddObserver(*this);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
  }

  position.y_ += 1;
  v = config->FindVariable(Token::VarMidiSync);
  // just hardcode max of 1, as only settings are "off" & "send"
  intVarField_.emplace_back(position, *v, "MIDI sync    :%-12s", 0, 1, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  
#ifdef __PICO__
  position.y_ += 1;
  v = config->FindVariable(Token::VarLineOut);
  intVarField_.emplace_back(position, *v, "LineOut Level:%-12s", 0, 2, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  
  // TRS, USB (the device as a USB audio input of the host) or both. Applied at boot, so a change reboots the device.
  position.y_ += 1;
  v = config->FindVariable(Token::VarAudioOut);
  appliedAudioOut_ = v->GetInt();
  intVarField_.emplace_back(position, *v, "Audio out    :%-12s", 0, 2, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  audioOutField_ = &intVarField_.back();
  
#else
  position.y_ += 1;
#endif

  position.y_ += 1;
  v = config->FindVariable(Token::VarMirrorUI);
  intVarField_.emplace_back(position, *v, "mirrorUI     :%-12s", 0, 1, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = config->FindVariable(Token::VarKeyDelay);
  intVarField_.emplace_back(position, *v, "Key delay/rep:%3d", 250, 750, 1, 100);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  v = config->FindVariable(Token::VarKeyRepeat);
  intVarField_.emplace_back(position + GUIPoint(18, 0), *v, "/:%-6d", 10, 200, 1, 10);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = config->FindVariable(Token::VarMetronomeEnabled);
  intVarField_.emplace_back(position, *v, "Metronome    :%-12s", 0, 1, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 2;
  v = config->FindVariable(Token::VarPreviewVolume);
  intVarField_.emplace_back(position, *v, "Preview vol. :%-12d", 0, 99, 1, 10);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = config->FindVariable(Token::VarBacklightLevel);
  // MIN brightness is 0xF (15)
  intVarField_.emplace_back(position, *v, "Brightness   :%-12.2X", 0xF, 0xFF, 1, 16);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = config->FindVariable(Token::VarImportResampler);
  intVarField_.emplace_back(position, *v, "ImprtResample:%-12s", 0, v->GetListSize() - 1, 1, 1);
  intVarField_.back().AddObserver(*this);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = config->FindVariable(Token::VarConfigCommandPicker);
  intVarField_.emplace_back(position, *v, "Command input:%-12s", 0, v->GetListSize() - 1, 1, 1);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  intVarField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 2;
  actionField_.emplace_back("Theme settings", Token::ActionShowTheme, position);
  actionField_.back().AddObserver(*this);
  fieldList_.insert(fieldList_.end(), &actionField_.back());

#ifdef __PICO__
  position.y_ += 2;
  actionField_.emplace_back("Firmware update", Token::ActionBootSelect, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);

  position.y_ += 1;
  actionField_.emplace_back(char_symbols_usb_s " USB Storage", Token::ActionMassStorage, position);
  fieldList_.insert(fieldList_.end(), &actionField_.back());
  actionField_.back().AddObserver(*this);
#endif
}

DeviceView::~DeviceView() {
}

void DeviceView::OnFocus() {
  MidiService *midi = MidiService::GetInstance();
  if (!midi || !midiInField_ || !midiOutField_) {
    return;
  }

  // a port that was plugged in since the view was last shown is in the lists now
  midi->RefreshPorts();
  midiInField_->SetRange(0, midi->PortCount(MIDI_PORT_IN) - 1, 1, 1);
  midiOutField_->SetRange(0, midi->PortCount(MIDI_PORT_OUT) - 1, 1, 1);
}

bool DeviceView::NavigationDown(ButtonMask direction) {
  switch (direction) {
    case BM_DOWN:
      Navigate(VT_PROJECT, vtRevealFromBottom);
      return true;
    case BM_RIGHT:
      Navigate(VT_HELP, vtRevealFromRight);
      return true;
    default:
      break;
  }
  return false;
}

void DeviceView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  FieldView::ButtonDown(newButton, mask);

  if (IsChord(newButton, mask, BM_PLAY)) {
    Player *player = Player::GetInstance();
    player->OnStartButton(PM_SONG, viewData_->songX_, false, viewData_->songX_);
  };
}

void DeviceView::ButtonUp(ButtonMask button, ButtonMask mask) {
  FieldView::ButtonUp(button, mask);

  // the audio out is applied at boot: once ENTER is released on the field and the value is not the one the
  // device runs with, ask to reboot
  if (button == BM_ENTER && audioOutField_ && GetFocus() == audioOutField_ &&
      Config::GetInstance()->FindVariable(Token::VarAudioOut)->GetInt() != appliedAudioOut_) {
    ConfirmAudioOut();
  }
}

void DeviceView::DrawView() {
  Clear();

  // Draw title

  DrawTitle("Device");

  // redraw fields

  FieldView::Redraw();
  drawMap();

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::View::fg);
  DrawString(9, SCREEN_HEIGHT - 3, PRODUCT_VERSION_STRING);
  DrawString(9, SCREEN_HEIGHT - 2, "props-north.com/one");
  DrawString(9, SCREEN_HEIGHT - 1, "props-north.com/discord");

  // Draw Logo

  DrawString(5, SCREEN_HEIGHT - 3, char_logo_1);
  DrawString(5, SCREEN_HEIGHT - 2, char_logo_2);
  DrawString(5, SCREEN_HEIGHT - 1, char_logo_3);
}

void DeviceView::Update(Observable &, I_ObservableData *data) {
  if (!hasFocus_) {
    return;
  }

  uintptr_t token = (uintptr_t)data;

  UIField *focus = GetFocus();
  focus->ClearFocus();
  focus->Draw(w_);
  focus->SetFocus();

  // Handle brightness changes directly
  if (token == Token::VarBacklightLevel) {
    Config *config = Config::GetInstance();
    Variable *v = config->FindVariable(Token::VarBacklightLevel);
    if (v) {
      unsigned char brightness = (unsigned char)v->GetInt();
      System::GetInstance()->SetDisplayBrightness(brightness);
    }
    configDirty_ = true;
  }

  Config *config = Config::GetInstance();

  switch (token) {
    case Token::VarKeyRepeat:
    case Token::VarKeyDelay:
      {
        int repeat = config->FindVariable(Token::VarKeyRepeat)->GetInt();
        int delay = config->FindVariable(Token::VarKeyDelay)->GetInt();
        EventDispatcher::GetInstance()->SetKeyRepeatAndDelay(repeat, delay);
        EventManager::Instance()->SetKeyRepeatAndDelay(repeat, delay);
        Trace::Log("Settings", "Delay %d, Repeat %d", delay, repeat);
        break;
      }
    case Token::ActionBootSelect:
      ConfirmStopPlayback(Token::ActionBootSelect);
      return;
    case Token::ActionMassStorage:
      ConfirmStopPlayback(Token::ActionMassStorage);
      return;
    case Token::ActionShowTheme:
      Navigate(VT_THEME, vtRevealFromCenter);
      return;
    case Token::VarLineOut:
      {
        Variable *lv = config->FindVariable(Token::VarLineOut);
        if (lv) {
          Audio *audio = Audio::GetInstance();
          if (audio) {
            audio->SetAudioLevel(lv->GetInt());
          }
        }
        if (!config->Save()) {
          Trace::Error("DEVICEVIEW", "Failed to save device config after line out change");
          configDirty_ = true;
        } else {
          Trace::Log("DEVICEVIEW", "Saved device config after line out change");
          configDirty_ = false;
        }
        break;
      }
    case Token::VarAudioOut:
      // only redraws: the change is confirmed when ENTER is released on the field (ButtonUp), so the
      // value can be stepped through (0 to 2) without a dialog on every step
      break;
    case Token::VarMidiDevice:
    case Token::VarMidiInPort:
    case Token::VarMidiOutPort:
    case Token::VarMidiSync:
    case Token::VarMirrorUI:
    case Token::VarImportResampler:
    case Token::VarMetronomeEnabled:
      configDirty_ = true;
      break;
    case Token::VarOutputVolume:
      {
        Config *config = Config::GetInstance();
        Variable *v = config->FindVariable(Token::VarOutputVolume);
        if (v) {
          Audio *audio = Audio::GetInstance();
          if (audio) {
            // This unfortunate name may get confused with the actual audio pipeline
            // mixer. It's not, this sets the driver output volume
            audio->SetMixerVolume(v->GetInt());
          }
        }
        configDirty_ = true;
        break;
      }
    default:
      NInvalid;
      break;
  };
  focus->Draw(w_);
  isDirty_ = true;
}

void DeviceView::OnFocusLost() {
  if (configDirty_) {
    Config *config = Config::GetInstance();
    if (!config->Save()) {
      Trace::Error("DEVICEVIEW", "Failed to save device config on focus lost");
      return;
    }
    Trace::Log("DEVICEVIEW", "Saved device config on focus lost");
    configDirty_ = false;
  }
}

void DeviceView::ConfirmMassStorage() {
  MessageBox *mb = MessageBox::Create(*this, "USB", "Reboot to USB storage?", MBBF_YES | MBBF_NO);
  DoModal(mb, ModalViewCallback::create<&MassStorageCallback>());
}

void DeviceView::ConfirmReboot() {
  MessageBox *mb = MessageBox::Create(*this, "Reboot", "Reboot and lose changes?", MBBF_YES | MBBF_NO);
  DoModal(mb, ModalViewCallback::create<&BootselCallback>());
}

void DeviceView::ConfirmAudioOut() {
  MessageBox *mb = MessageBox::Create(*this, "Audio out", "Reboot and lose changes?", MBBF_YES | MBBF_NO);
  DoModal(mb, ModalViewCallback::create<DeviceView, &DeviceView::OnAudioOutDialog>(*this));
}

void DeviceView::OnAudioOutDialog(View &v, ModalView &dialog) {
  Config *config = Config::GetInstance();
  if (dialog.GetReturnCode() == MBL_YES) {
    // the device reads the audio out from the config file when it boots
    if (config->Save()) {
      configDirty_ = false;
      System::GetInstance()->SystemReboot();
      return;
    }
    Trace::Error("DEVICEVIEW", "Failed to save device config for the audio out change");
  }

  // not rebooting: back to the audio out the device runs with
  config->FindVariable(Token::VarAudioOut)->SetInt(appliedAudioOut_);
  isDirty_ = true;
}

void DeviceView::ConfirmedStop(Token sender) {
  switch (sender) {
    case Token::ActionBootSelect:
      ConfirmReboot();
      return;
    case Token::ActionMassStorage:
      ConfirmMassStorage();
      return;
  }
}
