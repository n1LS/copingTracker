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

#ifndef _UI_FIELD_H_
#define _UI_FIELD_H_

#include "System/Console/Trace.h"
#include "UIFramework/BasicDatas/GUIPoint.h"
#include "UIFramework/SimpleBaseClasses/GUIWindow.h"
#include "View.h"

struct FieldConfiguration {
  Color backgroundColor = Theme::Input::bg(false);
  Color color = Theme::Input::fg(false);
  Color activeBackgroundColor = Theme::Input::bg(true);
  Color activeColor = Theme::Input::fg(true);
  Color cursor = Theme::Input::cursor;
  Color inactiveColor = Theme::Input::placeholder;
};

static const FieldConfiguration actionFieldConfiguration = {.backgroundColor = Theme::Button::bg(false),
                                                            .color = Theme::Button::fg(false),
                                                            .activeBackgroundColor = Theme::Button::bg(true),
                                                            .activeColor = Theme::Button::fg(true),
                                                            .cursor = Theme::InstrumentInput::cursor,
                                                            .inactiveColor = Theme::Input::placeholder};

static const FieldConfiguration instrumentActionFieldConfiguration = {.backgroundColor = Theme::PanelButton::bg(false),
                                                                      .color = Theme::PanelButton::fg(false),
                                                                      .activeBackgroundColor =
                                                                          Theme::PanelButton::bg(true),
                                                                      .activeColor = Theme::PanelButton::fg(true),
                                                                      .cursor = Theme::InstrumentInput::cursor,
                                                                      .inactiveColor = Theme::Input::placeholder};

static const FieldConfiguration panelFieldConfiguration = {.backgroundColor = Theme::PanelInput::bg(false),
                                                           .color = Theme::PanelInput::fg(false),
                                                           .activeBackgroundColor = Theme::PanelInput::bg(true),
                                                           .activeColor = Theme::PanelInput::fg(true),
                                                           .cursor = Theme::PanelInput::cursor,
                                                           .inactiveColor = Theme::Input::placeholder};

static const FieldConfiguration instrumentFieldConfiguration = {.backgroundColor = Theme::InstrumentInput::bg(false),
                                                                .color = Theme::InstrumentInput::fg(false),
                                                                .activeBackgroundColor =
                                                                    Theme::InstrumentInput::bg(true),
                                                                .activeColor = Theme::InstrumentInput::fg(true),
                                                                .cursor = Theme::InstrumentInput::cursor,
                                                                .inactiveColor = Theme::Input::placeholder};

static const FieldConfiguration mixerFieldConfiguration = {.backgroundColor = Theme::View::bg,
                                                           .color = Theme::InstrumentInput::fg(false),
                                                           .activeBackgroundColor = Theme::InstrumentInput::bg(true),
                                                           .activeColor = Theme::InstrumentInput::fg(true),
                                                           .cursor = Theme::InstrumentInput::cursor,
                                                           .inactiveColor = Theme::Input::placeholder};

static FieldConfiguration commandConfiguration(Color main) {
  return {.backgroundColor = Theme::View::bg,
          .color = Theme::View::fg,
          .activeBackgroundColor = main,
          .activeColor = Theme::View::bg,
          .cursor = WHITE,
          .inactiveColor = Theme::Input::placeholder};
}

inline FieldConfiguration command1Configuration(bool highlighted) {
  return commandConfiguration(Theme::Phrase::command1(highlighted));
}

inline FieldConfiguration command2Configuration(bool highlighted) {
  return commandConfiguration(Theme::Phrase::command2(highlighted));
}

inline FieldConfiguration command3Configuration(bool highlighted) {
  return commandConfiguration(Theme::Phrase::command3(highlighted));
}

static const FieldConfiguration defaultFieldConfiguration = {.backgroundColor = Theme::View::bg,
                                                             .color = Theme::Input::fg(false),
                                                             .activeBackgroundColor = Theme::Input::fg(true),
                                                             .activeColor = Theme::Input::bg(true),
                                                             .cursor = Theme::Input::cursor,
                                                             .inactiveColor = Theme::Input::placeholder};

class UIField {
public:
  UIField(const GUIPoint &position);
  virtual ~UIField();
  virtual void Draw(GUIWindow &w, int offset = 0) = 0;
  virtual void OnClick() = 0; // ENTER pressed
  virtual void ProcessArrow(ButtonMask mask) = 0;
  virtual void OnEditClick() {}; // EDIT pressed
  virtual void ProcessEditArrow(ButtonMask mask) {};
  virtual void ProcessClear() {}; // EDIT+ENTER pressed

  // Text editing fields opt in to the on screen keyboard modal: FieldView
  // opens it on ENTER instead of firing OnClick(), then hands the accepted
  // string back through ApplyEditedValue().
  virtual bool WantsTextEditor() {
    return false;
  }
  virtual const char *GetEditorLabel() {
    return nullptr;
  }
  virtual const char *GetEditorValue() {
    return nullptr;
  }
  virtual uint8_t GetEditorMaxLength() {
    return 0;
  }
  virtual void ApplyEditedValue(const char *value) {
  }
  void SetFocus();
  void ClearFocus();
  void SetActive(bool active);
  bool IsActive();
  bool HasFocus();

  virtual Variable *GetVariable() {
    return nullptr;
  }

  void SetBackgroundColor(Color color) {
    backgroundColor_ = color;
  }

  void SetLabelColors(Color color, Color inactive) {
    labelColor_ = color;
    inactiveLabelColor_ = inactive;
  }

  void SetLabelColor(Color color) {
    labelColor_ = color;
    inactiveLabelColor_ = color;
  }

  void SetFieldConfiguration(const FieldConfiguration config) {
    fieldConfig_ = config;
  }

  virtual int GetFocusWidth() {
    return focusWidth_;
  }
  virtual int GetFocusOffset() = 0;

  void SetPosition(const GUIPoint &);
  GUIPoint GetPosition();

  virtual int GetColumn() {
    return -1;
  }
  virtual void SetColumn(uint8_t column) {
  }

  virtual bool IsStatic();

  int DrawLabeledField(GUIWindow &w, GUIPoint position, char *buffer, int subSelectionOffset = 0,
                       int subSelectionLength = 0);

  void SetPressed(bool pressed) {
    pressed_ = pressed;
  }

  void SetFont(Font font) {
    font_ = font;
  }

protected:
  Font font_ = fRegular;
  uint8_t x_;
  uint8_t y_;
  int focusWidth_;
  bool focus_;
  bool active_ = true;
  bool pressed_ = false;
  Color backgroundColor_ = Theme::View::bg;
  Color labelColor_ = Theme::View::fg;
  Color inactiveLabelColor_ = Theme::View::inactive;
  FieldConfiguration fieldConfig_ = defaultFieldConfiguration;
};
#endif
