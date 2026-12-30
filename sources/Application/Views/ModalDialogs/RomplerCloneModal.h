/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _ROMPLER_CLONE_MODAL_H_
#define _ROMPLER_CLONE_MODAL_H_

#include "Application/Views/BaseClasses/ModalView.h"
#include <stdint.h>

class RomplerInstrument;

// Dialog that copies the settings of one Rompler slot (the source) to other slots.
//
//   - the source slot is shown in a yellow field, the other slots in a row below it, joined to the source by a tree
//     of lines. Unused slots are dimmed but can be picked too. ENTER on a slot toggles it as a copy target.
//   - below are the fields to copy, in two columns: Pitch (Root, Finetune), Sample (Settings) and Volume (Attack,
//   Decay,
//     Sustain, Release, Volume). ENTER toggles one.
//   - the bottom row has Cancel and Copy. Copy needs at least one target and one field.
//
// Nothing is selected when the dialog opens. Controls: LEFT/RIGHT move inside a row, UP/DOWN between the rows. ENTER is
// acted on when released. Cancel, NAV+LEFT and the Cancel button end with RCM_CANCEL, Copy with RCM_COPY.
//
// The dialog is placed higher than the wizards, so the bottom rows of the screen stay free.
class RomplerCloneModal : public ModalView {
public:
  enum ReturnCode { RCM_CANCEL = 0, RCM_COPY = 1 };
  // fieldMask bits
  enum Field : uint8_t {
    F_ROOT = 1 << 0,
    F_FINETUNE = 1 << 1,
    F_SETTINGS = 1 << 2, // sample, loop mode, offset, loop start and end
    F_ATTACK = 1 << 3,
    F_DECAY = 1 << 4,
    F_SUSTAIN = 1 << 5,
    F_RELEASE = 1 << 6,
    F_VOLUME = 1 << 7
  };

  static RomplerCloneModal *Create(View &view, RomplerInstrument *instrument, uint8_t sourceSlot);
  virtual ~RomplerCloneModal();

  virtual void Destroy() override;

  // bit n = slot n is a copy target
  uint8_t GetTargetMask() const {
    return targetMask_;
  }
  // Field bits
  uint8_t GetFieldMask() const {
    return fieldMask_;
  }

  virtual void DrawView() override;
  virtual void OnPlayerUpdate(PlayerEventType, unsigned int) override {
  }
  virtual void OnFocus() override {
  }
  virtual void ButtonDown(ButtonMask newButton, ButtonMask mask) override;
  virtual void ButtonUp(ButtonMask button, ButtonMask mask) override;
  virtual void AnimationUpdate() override {
  }

private:
  RomplerCloneModal(View &view, RomplerInstrument *instrument, uint8_t sourceSlot);

  bool used(uint8_t slot) const;
  bool slotSelectable(uint8_t slot) const;
  bool selectable(uint8_t cell) const;
  bool canCopy() const;
  void moveFocus(int dx, int dy);
  void activate();

  void drawSlots();
  void drawTree();
  void drawFields();
  void drawButtons();

  RomplerInstrument *instrument_;
  uint8_t sourceSlot_;
  uint8_t targetMask_ = 0;
  uint8_t fieldMask_ = 0;
  // focused cell: 0..7 slot columns, 8..15 field checkboxes, 16 Cancel, 17 Copy
  uint8_t focus_ = 0;
  bool enterDown_ = false;
};

#endif // _ROMPLER_CLONE_MODAL_H_
