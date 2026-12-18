/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

// the Rompler page: only the settings of the instrument, the samples are edited on the RomplerEditView.
// DrawViewRompler() draws the preset and which slots are used next to the fields
void InstrumentView::fillRomplerParameters() {
  sampleActionField_.emplace_back("Edit", Token::ActionShowRomplerEdit, GUIPoint(26, 6));
  fieldList_.insert(fieldList_.end(), &sampleActionField_.back());
  sampleActionField_.back().AddObserver(*this);

  sampleActionField_.emplace_back("Preset", Token::ActionRomplerPreset, GUIPoint(24, 7));
  fieldList_.insert(fieldList_.end(), &sampleActionField_.back());
  sampleActionField_.back().AddObserver(*this);

  // the pitch of the whole instrument, the same field as the chiptune's
  addTitleLabel("Pitch", 18);
  Variable *transpose = getInstrument()->FindVariable(Token::RomplerInstrumentTranspose);
  intVarField_.emplace_back(GUIPoint(1, 19), *transpose, "Transpos:%+03d", -24, 24, 1, 12);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(4, 19, true);

  // row Table / Automate

  addTitleLabel("Volume", 20);
  AddTableRow();

  addTitleLabel("Automation", 22);
  AddVolumeRow();
}

void InstrumentView::DrawViewRompler() {
  RomplerInstrument *instrument = AsRompler(getInstrument());
  if (!instrument) {
    return;
  }

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::SemanticColors::sample(true));
  DrawString(1, 6, "Samples");

  char name[MAX_INSTRUMENT_FILENAME_LENGTH + 1] = {0};

  // the slots, a used one is shown with its number
  for (uint8_t i = 0; i < RomplerInstrument::SlotCount; i++) {
    const bool used = instrument->IsSlotUsed(i);
    instrument->SlotSampleName(i, name, sizeof(name));
    SetColor(used ? Theme::View::fg : Theme::View::inactive);
    DrawChar(9 + i * 2, 6, used ? char('1' + i) : '-');

    DrawString(1, 9 + i, used ? name : "-");
  }

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::SemanticColors::sample(true));
  DrawString(1, 7, "Preset");

  SetColor(Theme::View::fg);
  const int preset = instrument->GetPreset();
  char buffer[24];

  if (preset >= 0) {
    npf_snprintf(buffer, sizeof(buffer), "%s%-14.14s", instrument->IsReadOnly() ? char_symbol_lock_s " " : "", GMBank::nameForPreset(preset));
  } else {
    npf_snprintf(buffer, sizeof(buffer), "--");
  }
  DrawString(9, 7, buffer);
}
