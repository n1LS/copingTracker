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

#ifndef _I_GUIGRAPHICS_H_
#define _I_GUIGRAPHICS_H_

#include "Foundation/Types/Colors.h"
#include "Foundation/Types/GraphicTypes.h"
#include "UIFramework/BasicDatas/GUIRect.h"

// Interface definition for a graphical port.

class I_GUIGraphics {
public:
  virtual ~I_GUIGraphics() {};
  virtual void Clear() = 0;
  virtual void SetColor(Color color) = 0;
  virtual void SetBackgroundColor(Color color) = 0;
  virtual void ClearTextRect(GUIRect) = 0;
  // The cells (not pixels) are set to blank cells in these colors in the text layer without drawing anything: pixels
  // that are drawn over them directly are not painted over later when the cells change
  virtual void ForgetTextRect(GUIRect, Color fg, Color bg) = 0;
  virtual void DrawString(int x, int y, const char *string, Font font = fRegular) = 0;
  virtual void DrawChar(int x, int y, char c, Font font = fRegular, bool transparent = false) = 0;

  virtual GUIRect GetRect() = 0;
  virtual const GUIRect GetFocusRect() const = 0;
  virtual void Invalidate() = 0;
  virtual void Lock() = 0;
  virtual void Unlock() = 0;
  virtual void Flush() = 0;
};

#endif
