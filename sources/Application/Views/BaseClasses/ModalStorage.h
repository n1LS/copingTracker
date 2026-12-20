/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _MODAL_STORAGE_H_
#define _MODAL_STORAGE_H_

#include "Application/Views/BaseClasses/ModalSlots.h"
#include "Application/Views/CommandView.h"
#include "Application/Views/ModalDialogs/DeleteProjectConfirmModal.h"
#include "Application/Views/ModalDialogs/FullScreenBox.h"
#include "Application/Views/ModalDialogs/GeneratorWizardModal.h"
#include "Application/Views/ModalDialogs/MessageBox.h"
#include "Application/Views/ModalDialogs/RenderProgressModal.h"
#include "Application/Views/ModalDialogs/RomplerCloneModal.h"
#include "Application/Views/ModalDialogs/SampleEditProgressModal.h"
#include "Application/Views/ModalDialogs/TextInputModal.h"
#include "System/Console/Trace.h"
#include <algorithm>
#include <new>

// The memory of all modal dialogs. A dialog class keeps its static Create() (the constructors are protected):
//
//   MessageBox *MessageBox::Create(...) { return new (ModalStorage::Acquire<MessageBox>()) MessageBox(...); }
//   void MessageBox::Destroy() { ModalStorage::Destroy(this); }
//
// Every dialog class has to be in kSlotBytes, a missing one is caught by the static_assert in Acquire().
class ModalStorage {
public:
  // a dialog that is being dismissed (its callback runs) and the one the callback opens, plus one spare
  static constexpr size_t kSlots = 3;
  static constexpr size_t kSlotBytes =
      std::max({sizeof(MessageBox), sizeof(FullScreenBox), sizeof(CommandView), sizeof(DeleteProjectConfirmModal),
                sizeof(GeneratorWizardModal), sizeof(RenderProgressModal), sizeof(RomplerCloneModal),
                sizeof(SampleEditProgressModal), sizeof(TextInputModal)});

  using Slots = ModalSlots<kSlots, kSlotBytes>;

  template <typename T> static void *Acquire() {
    static_assert(sizeof(T) <= kSlotBytes, "add the dialog to kSlotBytes");
    static_assert(alignof(T) <= Slots::kAlign, "the slots are aligned to max_align_t");
    bool evicted = false;
    void *memory = slots_.Acquire(kindOf<T>(), &opsOf<T>, &evicted);
    if (evicted) {
      Trace::Error("Modal storage full: a dialog was removed");
    }
    return memory;
  }

  // runs the destructor of the dialog and frees its slot
  template <typename T> static void Destroy(T *dialog) {
    dialog->~T();
    slots_.Release(dialog);
  }

private:
  template <typename T> static const void *kindOf() {
    static const char tag = 0;
    return &tag;
  }

  template <typename T>
  static inline const Slots::Ops opsOf = {
      [](void *object) { static_cast<T *>(object)->~T(); },
      [](void *object) { return static_cast<T *>(object)->IsFinished(); },
  };

  static inline Slots slots_;
};

#endif
