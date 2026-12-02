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

#include "UIBitmaskVarField.h"
#include "Application/AppWindow.h"
#include "ViewUtils.h"
#include <System/Console/nanoprintf.h>
#include <string.h>

UIBitmaskVarField::UIBitmaskVarField(const GUIPoint &position, Variable &v, const char *format, int len)
    : UIIntVarField(position, v, format, 0, 0xffff, 0, 0, 0) {
  len_ = len;
  format_ = format;
}

void UIBitmaskVarField::Draw(GUIWindow &w, int offset) {

  GUIPoint position = GetPosition();
  position.y_ += offset;

  char buffer[MAX_FIELD_WIDTH + 1];
  int value = src_.GetInt();
  npf_snprintf(buffer, sizeof(buffer), format_, value);

  int subSelectionOffset = -1;
  int valueOffset = FindFormatValueOffset(format_);
  if (valueOffset >= 0) {
    subSelectionOffset = valueOffset + (len_ - position_);
  }

  focusWidth_ = DrawLabeledField(w, position, buffer, focus_, subSelectionOffset);
}

void UIBitmaskVarField::ProcessArrow(ButtonMask mask) {

  int value = src_.GetInt();

  switch (mask) {
    case BM_LEFT:
      if (position_ < len_) {
        position_++;
      };
      break;
    case BM_RIGHT:
      if (position_ > 0) {
        position_--;
      };
      break;
    case BM_UP:
      value = value ^ (1 << (position_ - 1));
      break;

    case BM_DOWN:
      value = value ^ (1 << (position_ - 1));
      break;
              default:
        break;

  };

  src_.SetInt(value);

  SetChanged();
  NotifyObservers(reinterpret_cast<I_ObservableData *>(static_cast<uintptr_t>(src_.GetID())));
}
