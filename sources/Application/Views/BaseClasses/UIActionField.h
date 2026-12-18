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

#ifndef _UI_ACTION_FIELD_
#define _UI_ACTION_FIELD_

#include "Foundation/Observable.h"
#include "UIField.h"

class UIActionField : public UIField, public Observable {
public:
  UIActionField(const char *name, unsigned int tocken, const GUIPoint &position);

  virtual ~UIActionField();
  virtual void Draw(GUIWindow &w, int offset = 0);
  virtual void ProcessArrow(ButtonMask mask) {};
  virtual void OnClick();
  const char *GetString();

  int GetFocusOffset();
  int GetFocusWidth();

protected:
  const char *name_;
  unsigned int token_;
};
#endif
