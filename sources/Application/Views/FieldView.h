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

#ifndef _FIELD_VIEW_H_
#define _FIELD_VIEW_H_

#include "BaseClasses/UIField.h"
#include "BaseClasses/UIStaticField.h"
#include "ScreenView.h"

class FieldView : public ScreenView {
public:
  FieldView(GUIWindow &w, ViewData *viewData);

  virtual void Redraw();
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  virtual void ButtonUp(ButtonMask button, ButtonMask mask) override;

  virtual void SetFocus(UIField *field);
  UIField *GetFocus() const;
  // Must be called together with fieldList_.clear() when a view rebuilds its fields: the focus points to a
  // field that is gone otherwise, and the fields of the next layout are built in the same places, so the next
  // release of ENTER clicks whatever is there now (for the sample editor that was the Discard button).
  void ForgetFocus() {
    focus_ = nullptr;
  }
  void ClearFocus();
  void UpdateFocusRect();
  int GetFocusIndex();
  const GUIRect GetFocusRect() override;
  void SetSize(int size);

  etl::list<UIField *, 64> fieldList_; // adjust to maximum fields on one screen
  // ThemeView currently biggest user: uses 64 (12 colors * 5 + font + theme
  // name + buttons)

  void addTitleLabel(const char *title, uint8_t line, bool left = true);
  // must be called together with fieldList_.clear() when a view rebuilds its
  // fields, otherwise the labels pile up
  void clearTitleLabels();

protected:
  void addIndexToLine(uint8_t index, uint8_t line, bool left = false);

private:
  void ensureFocus();
  // the title labels and index labels of the views (a page has up to 17)
  etl::vector<UIStaticField, 20> staticField_;
  UIField *focus_ = nullptr;
  UIField *findAdjacentField(bool vertical, int8_t direction);

  // On screen keyboard: the field awaiting the modal's result.
  UIField *editingField_ = nullptr;
  void openTextEditor(UIField *field);
  static void TextEditorCallback(View &v, ModalView &modal);
};

#endif
