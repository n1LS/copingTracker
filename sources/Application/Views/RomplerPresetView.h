/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _ROMPLER_PRESET_VIEW_H_
#define _ROMPLER_PRESET_VIEW_H_

#include "Application/Views/BaseClasses/ListView.h"
#include "Application/Views/ViewData.h"

class RomplerInstrument;

// Lists the presets of the installed sample bank for the Rompler. ENTER loads the preset into the instrument (after
// asking when that overrides samples) and returns to the RomplerEditView, NAV+LEFT returns without a change.
class RomplerPresetView : public ListView, public ListView::DataSource, public ListView::Delegate {
public:
  RomplerPresetView(GUIWindow &w, ViewData *viewData);
  virtual ~RomplerPresetView();

  void OnFocus() override;
  void DrawView() override;
  bool NavigationDown(ButtonMask direction) override;

  // ListView::DataSource
  size_t GetItemCount() const override;
  void PrepareItemDrawing(int index, bool isSelected, Color *fg, Color *bg, char *buffer, size_t bufferSize) override;
  void DrawItem(int x, int y, int index, bool isSelected, Color fg, Color bg, const char *buffer) override;
  const char *GetEmptyStateMessage() const override;
  bool IsRowSelectable(int index) const override;

  // ListView::Delegate
  void OnItemSelected(int index, int selectedTab = 0) override;

  static void SetReturnView(ViewType type) {
    returnView_ = type;
  }

private:
  static void ConfirmCallback(View &v, ModalView &dialog);

  // The list shows each category as a header row followed by its presets, with an empty row between categories
  struct Row {
    enum Kind { Header, Blank, Preset } kind;
    int category;
    int preset; // for Preset rows
  };
  static Row rowAt(int row);
  static int rowForPreset(int preset);

  RomplerInstrument *currentInstrument();
  void applyPreset(int preset);
  void goBack();

  int pendingPreset_;
  size_t rowCount_;
  static ViewType returnView_;
};

#endif
