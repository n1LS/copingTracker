/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

// the sample page: DrawViewSample() draws the slice count next to the fields
void InstrumentView::fillSlicerParameters() {
  int i = viewData_->currentInstrumentID_;
  InstrumentBank *bank = viewData_->project_->GetInstrumentBank();
  I_Instrument *instr = bank->GetInstrument(i);
  SlicerInstrument *instrument = (SlicerInstrument *)instr;
  lastSampleIndex_ = instrument->GetSampleIndex();
  // slices are edited on another view, so recount whenever the page is rebuilt
  updateSliceCount(instrument);

  // the sample row stays where it was next to the slice count (row 8)
  GUIPoint position = GUIPoint(1, 6);

  SamplePool *sp = SamplePool::GetInstance();
  Variable *v;

  v = instrument->FindVariable(Token::SampleInstrumentSample);
  intVarField_.emplace_back(position, *v, "Sample  :%-19.19s", 0, sp->GetNameListSize() - 1, 1, 0x10);
  intVarField_.back().SetLabelColors(Theme::SemanticColors::sample(true), Theme::SemanticColors::sample(false));
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  sampleInputField_ = &intVarField_.back();
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(5, position.y_);

  position.y_++;
  position.x_ = 23;
  GUIPoint actionPos = position;
  sampleActionField_.emplace_back("Adjust", Token::ActionShowSampleSlices, actionPos);
  fieldList_.insert(fieldList_.end(), &sampleActionField_.back());
  sampleActionField_.back().AddObserver(*this);

  // row loop mode / From
  
  position.y_++;
  position.x_ = 1;
  v = instrument->FindVariable(Token::SampleInstrumentLoopMode);
  intVarField_.emplace_back(position, *v, "Loop:%-7.7s", 0, SILM_LAST - 1, 1, 1);
  loopField_ = &intVarField_.back();
  intVarField_.back().SetLabelColors(Theme::SemanticColors::sample(true), Theme::SemanticColors::sample(false));
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(6, position.y_, true);

  position.x_ = 17;
  v = instrument->FindVariable(Token::SampleInstrumentLoopStart);
  hexVarField_.emplace_back(position, *v, 7, "From:%7.7X", 0, instrument->GetSampleSize() - 1, 16);
  fromField_ = &hexVarField_.back();
  hexVarField_.back().SetLabelColors(Theme::SemanticColors::sample(true), Theme::SemanticColors::sample(false));
  hexVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &hexVarField_.back());

  // offs / to

  position.y_++;
  position.x_ = 1;
  v = instrument->FindVariable(Token::SampleInstrumentStart);
  hexVarField_.emplace_back(position, *v, 7, "Offs:%7.7X", 0, instrument->GetSampleSize() - 1, 16);
  offsetField_ = &hexVarField_.back();
  hexVarField_.back().SetLabelColors(Theme::SemanticColors::sample(true), Theme::SemanticColors::sample(false));
  hexVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &hexVarField_.back());

  position.x_ = 17;
  v = instrument->FindVariable(Token::SampleInstrumentEnd);
  hexVarField_.emplace_back(position, *v, 7, "To  :%7.7X", 0, instrument->GetSampleSize() - 1, 16);
  toField_ = &hexVarField_.back();
  hexVarField_.back().SetLabelColors(Theme::SemanticColors::sample(true), Theme::SemanticColors::sample(false));
  hexVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &hexVarField_.back());

  // Root Note / Detune
  
  position.y_ += 2;
  position.x_ = 1;
  addTitleLabel("Pitch", position.y_);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentRootNote);
  noteVarField_.emplace_back(position, *v, "RootNote:%-3.3s", 0, 0x7F, 1, 0x0C);
  noteVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  noteVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &noteVarField_.back());
  addIndexToLine(7, position.y_, true);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentFineTune);
  intVarField_.emplace_back(position, *v, "Detune  : %2.2X", 0, 255, 1, 0x10); // TODO signed int
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(8, position.y_, true);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentInterpolation);
  intVarField_.emplace_back(position, *v, "Interpol:%-3.3s", 0, 1, 1, 1);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(9, position.y_, true);

  // --------------------------------------------------------------------------

  position.y_ += 2;
  addTitleLabel("Volume", position.y_);

  position.y_++;
  position.x_ = 1;
  v = instrument->FindVariable(Token::SampleInstrumentAttack);
  intVarField_.emplace_back(position, *v, "Attack  : %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(10, position.y_, true);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentSustain);
  intVarField_.emplace_back(position, *v, "Sustain : %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(11, position.y_, true);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentDecay);
  intVarField_.emplace_back(position, *v, "Decay   : %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(12, position.y_, true);

  position.y_++;
  v = instrument->FindVariable(Token::SampleInstrumentRelease);
  intVarField_.emplace_back(position, *v, "Release : %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());
  addIndexToLine(13, position.y_, true);

  // row Table / Automate

  addTitleLabel("Automation", 22);
  AddTableRow();

  addTitleLabel("Volume", 20);
  AddVolumeRow();
}


void InstrumentView::DrawViewSample() {
  // slice count

  SetBackgroundColor(Theme::View::bg);
  SetColor(Theme::SemanticColors::sample(sampleInputField_->IsActive()));
  DrawString(1, 7, "Slices"); 

  // draw borders first
  SetColor(Theme::InstrumentInput::bg(false));
  DrawChar(9, 7, CHAR(char_block_left_s));
  DrawChar(13, 7, CHAR(char_block_right_s));

  // content 
  SetBackgroundColor(Theme::InstrumentInput::bg(false));
  SetColor(Theme::InstrumentInput::placeholder);
  
  if (sliceCount_ <= 1) {
    DrawString(10, 7, "off");
  } else {
    char label[4]; // 3 characters + terminator
    npf_snprintf(label, sizeof(label), " %2d", static_cast<int>(sliceCount_));
    DrawString(10, 7, label);
  }

}
