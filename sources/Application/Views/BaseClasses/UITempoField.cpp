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

#include "UITempoField.h"
#include "Application/Commands/ApplicationCommandDispatcher.h"
#include "Application/Player/Player.h"
#include "System/System/System.h"

UITempoField::UITempoField(Token action, const GUIPoint &position, Variable &v, const char *format, int min, int max,
                           int xOffset, int yOffset)
    : UIIntVarField(position, v, format, min, max, xOffset, yOffset) {
  action_ = action;
  ((WatchedVariable &)v).AddObserver(*this);
}

/*void UITempoField::OffsetValue(int offset) {
        int oldVal=*src_ ;
        UIIntField::OffsetValue(offset) ;
        if (*src_!=oldVal) {
                Player *player=Player::GetInstance() ;
                player->SetTempo(*src_) ;
        } ;
} ;
*/

void UITempoField::OnEditClick() {
  ApplicationCommandDispatcher::GetInstance()->OnTempoTap();
}

void UITempoField::Update(Observable &, I_ObservableData *data) {
  SetChanged();
  NotifyObservers(reinterpret_cast<I_ObservableData *>(static_cast<uintptr_t>(action_)));
}

void UITempoField::ProcessArrow(ButtonMask mask) {
  int value = src_.GetInt();

  switch (mask) {
    case BM_UP:
      value += yOffset_;
      break;
    case BM_DOWN:
      value -= yOffset_;
      break;
    case BM_LEFT:
      value -= xOffset_;
      break;
    case BM_RIGHT:
      value += xOffset_;
      break;
              default:
        break;

  }
  if (value < min_) {
    value = min_;
  }
  if (value > max_) {
    value = max_;
  }

  src_.SetInt(value);
}

void UITempoField::ProcessEditArrow(ButtonMask mask) {

  ApplicationCommandDispatcher *dispatcher = ApplicationCommandDispatcher::GetInstance();
  switch (mask) {
    case BM_UP:
      break;
    case BM_DOWN:
      break;
    case BM_LEFT:
      dispatcher->OnNudgeDown();
      break;
    case BM_RIGHT:
      dispatcher->OnNudgeUp();
      break;
              default:
        break;

  };
}
