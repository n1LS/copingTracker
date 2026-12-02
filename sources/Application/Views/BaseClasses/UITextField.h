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

#ifndef _UI_TEXT_FIELD_
#define _UI_TEXT_FIELD_

#include "Foundation/Observable.h"
#include "UIField.h"
#include "stdint.h"

#define MAX_UITEXTFIELD_LABEL_LENGTH 9

template <uint8_t MaxLength> class UITextField : public UIField, public Observable {
public:
  UITextField(Variable &v, const GUIPoint &position, const etl::string<MAX_UITEXTFIELD_LABEL_LENGTH> &label,
              uint8_t token, etl::string<MaxLength> &defaultValue_);

  virtual ~UITextField();
  void Draw(GUIWindow &w, int offset = 0);
  void ProcessArrow(ButtonMask mask);
  void OnClick();
  void OnEditClick();
  etl::string<MaxLength> GetString();

  // On screen keyboard support, see UIField::WantsTextEditor().
  bool WantsTextEditor() override {
    return true;
  }
  const char *GetEditorLabel() override;
  const char *GetEditorValue() override;
  uint8_t GetEditorMaxLength() override {
    return MaxLength;
  }
  void ApplyEditedValue(const char *value) override;

  int GetFocusOffset();
  int GetFocusWidth();

  // Set the variable this UITextField is bound to
  void SetVariable(Variable &v);

private:
  int selected_;
  uint8_t currentChar_ = 0;
  uint8_t lastUsedChar_ = 'A';
  Variable *src_; // Pointer instead of reference
  const etl::string<MAX_UITEXTFIELD_LABEL_LENGTH> label_;
  uint8_t token_;
  etl::string<MaxLength> defaultValue_;
  // Backing storage for GetEditorValue(): Variable::GetString() returns by
  // value, so we need somewhere to keep the string alive for the caller.
  etl::string<MaxLength> editorValue_;
};

#endif
