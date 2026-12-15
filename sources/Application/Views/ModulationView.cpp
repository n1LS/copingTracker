/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "ModulationView.h"
#include "Application/Instruments/I_Instrument.h"
#include "Application/Model/Project.h"
#include "Application/Player/Player.h"
#include "Foundation/Constants/GraphicCharacters.h"
#include "Foundation/Constants/SpecialCharacters.h"

typedef struct param_format_t {
  Token token;
  const char *format;
} param_format_t;

ModulationView::ModulationView(GUIWindow &w, ViewData *data) : FieldView(w, data) {
  // the defaults are what a field's clear button resets to
  filter_params_t filter;
  eq_params_t eq;
  comp_params_t comp;
  effectVars_.emplace_back(Token::SampleInstrumentFilterCutOff, (int)filter.cutoff);
  effectVars_.emplace_back(Token::SampleInstrumentFilterResonance, (int)filter.resonance);
  effectVars_.emplace_back(Token::SampleInstrumentFilterType, (int)filter.mix);
  effectVars_.emplace_back(Token::SampleInstrumentFilterMode, FilterModeNames, FM_LAST, (int)filter.mode);
  effectVars_.emplace_back(Token::InstrumentParameterEqOn, (bool)eq.on);
  effectVars_.emplace_back(Token::InstrumentParameterEqLow, (int)eq.low);
  effectVars_.emplace_back(Token::InstrumentParameterEqMid, (int)eq.mid);
  effectVars_.emplace_back(Token::InstrumentParameterEqHigh, (int)eq.high);
  effectVars_.emplace_back(Token::InstrumentParameterCompOn, (bool)comp.on);
  effectVars_.emplace_back(Token::InstrumentParameterCompThreshold, (int)comp.threshold);
  effectVars_.emplace_back(Token::InstrumentParameterCompRatio, (int)comp.ratio);
  effectVars_.emplace_back(Token::InstrumentParameterCompRelease, (int)comp.release);
}

ModulationView::~ModulationView() {
}

void ModulationView::Reset() {
  fieldList_.clear();
  clearTitleLabels();
  intVarField_.clear();
}

I_Instrument *ModulationView::getInstrument() {
  InstrumentBank *bank = viewData_->project_->GetInstrumentBank();
  return bank->GetInstrument(viewData_->currentInstrumentID_);
}

Variable *ModulationView::effectVariable(Token token) {
  for (Variable &v : effectVars_) {
    if (v.GetToken() == token) {
      return &v;
    }
  }
  return nullptr;
}

void ModulationView::loadEffectVariables(I_Instrument *instr) {
  for (Variable &v : effectVars_) {
    v.SetInt(*instr->EffectParameter(v.GetToken()), false);
  }
}

void ModulationView::storeEffectVariables(I_Instrument *instr) {
  for (Variable &v : effectVars_) {
    *instr->EffectParameter(v.GetToken()) = (uint8_t)v.GetInt();
  }
}

void ModulationView::buildFields() {
  // the fields point to the variables of the current instrument, so they need
  // to be rebuilt whenever the screen is entered
  ClearFocus();
  fieldList_.clear();
  clearTitleLabels();
  intVarField_.clear();

  I_Instrument *instr = getInstrument();
  if (!instr) {
    return;
  }
  loadEffectVariables(instr);

  addTitleLabel("Effects send", 2);

  GUIPoint position = GUIPoint(1, 3);
  Variable *v = instr->FindVariable(Token::InstrumentParameterOutput);
  intVarField_.emplace_back(position, *v, "Output  :%-19.19s", 0, OE_LAST - 1, 1, 1);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // low pass filter, runs before the equalizer and compressor. Mode is a FilterMode
  addTitleLabel("Filter", 4);

  position.y_ = 5;
  param_format_t filterParams[] = {
      {Token::SampleInstrumentFilterCutOff, "Cutoff  : %2.2X"},
      {Token::SampleInstrumentFilterResonance, "Reso    : %2.2X"},
      {Token::SampleInstrumentFilterType, "Type    : %2.2X"},
  };

  for (const auto &param : filterParams) {
    v = effectVariable(param.token);
    intVarField_.emplace_back(position, *v, param.format, 0, 0xFF, 1, 0x10);
    intVarField_.back().SetLabelColor(Theme::SemanticColors::filter);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
    position.y_ += 1;
  }

  v = effectVariable(Token::SampleInstrumentFilterMode);
  intVarField_.emplace_back(position, *v, "Mode    :%-7.7s", 0, FM_LAST - 1, 1, 1);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::filter);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  // 3 band equalizer of the instrument, gains are 0..2x with 0x80 being flat
  addTitleLabel("Equalizer", 9);

  position.y_ = 10;
  v = effectVariable(Token::InstrumentParameterEqOn);
  intVarField_.emplace_back(position, *v, "Enabled : %1s ", 0, 1, 1, 1);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::filter);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  param_format_t eqBands[] = {
      {Token::InstrumentParameterEqLow, "Low     : %2.2X"},
      {Token::InstrumentParameterEqMid, "Mid     : %2.2X"},
      {Token::InstrumentParameterEqHigh, "High    : %2.2X"},
  };

  for (const auto &band : eqBands) {
    position.y_ += 1;
    v = effectVariable(band.token);
    intVarField_.emplace_back(position, *v, band.format, 0, 0xFF, 1, 0x10);
    intVarField_.back().SetLabelColor(Theme::SemanticColors::filter);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
  }

  // compressor of the instrument, runs after the equalizer
  addTitleLabel("Compressor", 14);

  position.y_ = 15;
  v = effectVariable(Token::InstrumentParameterCompOn);
  intVarField_.emplace_back(position, *v, "Enabled : %1s ", 0, 1, 1, 1);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  param_format_t compParams[] = {
      {Token::InstrumentParameterCompThreshold, "Thresh  : %2.2X"},
      {Token::InstrumentParameterCompRatio, "Ratio   : %2.2X"},
      {Token::InstrumentParameterCompRelease, "Release : %2.2X"},
  };

  for (const auto &param : compParams) {
    position.y_ += 1;
    v = effectVariable(param.token);
    intVarField_.emplace_back(position, *v, param.format, 0, 0xFF, 1, 0x10);
    intVarField_.back().SetLabelColor(Theme::SemanticColors::volume);
    intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
    fieldList_.insert(fieldList_.end(), &intVarField_.back());
  }

  // Delay send effect, time is in ticks. The range is what fits the delay
  // line at the fastest tempo, at slower tempos it gets clamped further
  Project *project = viewData_->project_;

  addTitleLabel("Global Delay", 19);

  position.y_ = 20;
  v = project->FindVariable(Token::VarDelayTime);
  constexpr int maxDelayTicks = DelayEffect::MaxTicks(MAX_TEMPO);
  static_assert(maxDelayTicks >= 1 && maxDelayTicks <= 0xFF, "delay time does not fit the 2 digit field");
  intVarField_.emplace_back(position, *v, "Time    : %2.2X", 1, maxDelayTicks, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = project->FindVariable(Token::VarDelayFeedback);
  intVarField_.emplace_back(position, *v, "Feedback: %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  position.y_ += 1;
  v = project->FindVariable(Token::VarDelayWet);
  intVarField_.emplace_back(position, *v, "Wet mix : %2.2X", 0, 0xFF, 1, 0x10);
  intVarField_.back().SetLabelColor(Theme::SemanticColors::pitch);
  intVarField_.back().SetFieldConfiguration(instrumentFieldConfiguration);
  fieldList_.insert(fieldList_.end(), &intVarField_.back());

  SetFocus(&intVarField_.back());
}

void ModulationView::OnFocus() {
  buildFields();
}

bool ModulationView::NavigationDown(ButtonMask direction) {
  if (direction == BM_LEFT) {
    Navigate(VT_INSTRUMENT, vtCollapse);
    return true;
  }
  return false;
}

void ModulationView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  if (mask & BM_NAV || newButton == BM_NAV) {
    return;
  }

  FieldView::ButtonDown(newButton, mask);

  if (I_Instrument *instr = getInstrument()) {
    storeEffectVariables(instr);
  }

  if (IsChord(newButton, mask, BM_PLAY)) {
    Player *player = Player::GetInstance();
    player->OnStartButton(PM_PHRASE, viewData_->songX_, false, viewData_->chainRow_);
  }
}

void ModulationView::DrawView() {
  Clear();

  DrawTitle(char_back_s " Modulation %2.2X", viewData_->currentInstrumentID_);

  FieldView::Redraw();

  GUIPoint p = GetAnchor();
  p.y_ += 2;

#define _color(x) (focused == x) ? Theme::View::fg : Theme::View::inactive

  Token focused = GetFocus()->GetVariable()->GetToken();
  char buffer[16];
  I_Instrument *instrument = getInstrument();

  // bar graph of a parameter, drawn on the row (offset from p) of its field
  auto drawBar = [&](Token token, int row) {
    SetColor(_color(token));
    horizontal_bar_graph_6(buffer, map_255_to_bargraph6(*instrument->EffectParameter(token)));
    DrawString(p.x_ + 10, p.y_ + row, buffer, fGraphic);
  };

  // the filter, equalizer and compressor visualization for good measure
  drawBar(Token::SampleInstrumentFilterCutOff, 0);
  drawBar(Token::SampleInstrumentFilterResonance, 1);
  drawBar(Token::SampleInstrumentFilterType, 2);

  drawBar(Token::InstrumentParameterEqLow, 6);
  drawBar(Token::InstrumentParameterEqMid, 7);
  drawBar(Token::InstrumentParameterEqHigh, 8);

  drawBar(Token::InstrumentParameterCompThreshold, 11);
  drawBar(Token::InstrumentParameterCompRatio, 12);
  drawBar(Token::InstrumentParameterCompRelease, 13);
}
