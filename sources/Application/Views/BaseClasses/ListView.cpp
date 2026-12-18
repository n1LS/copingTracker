/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#include "ListView.h"
#include "Application/AppWindow.h"
#include "Application/Model/ThemeConstants.h"
#include "Foundation/Constants/SpecialCharacters.h"
#include "ViewUtils.h"
#include <cstdio>

ListView::ListView(GUIWindow &w, ViewData *viewData, DataSource *dataSource, Delegate *delegate, size_t pageSize,
                   int initialTab)
    : ScreenView(w, viewData), dataSource_(dataSource), delegate_(delegate), pageSize_(pageSize),
      selectedTab_(initialTab) {
}

ListView::~ListView() {
}

void ListView::OnFocus() {
  // an ENTER that went down in the view before is not ours
  enterHeld_ = false;
}

void ListView::ButtonDown(ButtonMask newButton, ButtonMask mask) {
  // another button while ENTER is held makes ENTER part of a chord, it does not select
  if (mask & BM_ENTER) {
    enterHeld_ = false;
  }
  if (mask != 0 && mask != BM_ALT) {
    return;
  }
  bool page = (mask == BM_ALT);

  if (newButton == BM_UP) {
    HandleUp(page);
  } else if (newButton == BM_DOWN) {
    HandleDown(page);
  } else if (!page && newButton == BM_ENTER) {
    // selects when it is released here (see ButtonUp): the view that is shown next must not get the release of an
    // ENTER it has not seen pressed, a field there would click on it
    enterHeld_ = true;
  } else if (!page && newButton == BM_EDIT) {
    HandleEdit();
  }
}

void ListView::ButtonUp(ButtonMask button, ButtonMask mask) {
  if (button != BM_ENTER || !enterHeld_) {
    return;
  }
  enterHeld_ = false;
  if (mask == 0) {
    HandleEnter();
  }
}

void ListView::DrawView() {
  size_t itemCount = dataSource_->GetItemCount();

  if (itemCount == 0) {
    DrawEmptyState();
    return;
  }

  DrawListItems();
  DrawScrollBar();
}

void ListView::DrawListItems() {
  int x = 1;
  int y = 2;

  EnsureVisible();

  size_t itemCount = dataSource_->GetItemCount();

  char buffer[SCREEN_WIDTH + 1];

  for (size_t i = topIndex_; i < topIndex_ + pageSize_ && i < itemCount; i++) {
    bool isSelected = (i == currentIndex_);

    Color bg = Theme::View::Selection::bg(isSelected);
    Color fg = Theme::View::Selection::fg(isSelected);

    dataSource_->PrepareItemDrawing((int)i, isSelected, &fg, &bg, buffer, sizeof(buffer));

    SetColor(fg);
    SetBackgroundColor(bg);
    dataSource_->DrawItem(x, y, (int)i, isSelected, fg, bg, buffer);

    if (isSelected) {
      SetColor(bg);
      SetBackgroundColor(Theme::View::Selection::bg(false));

      DrawString(0, y, char_button_border_left_s);
      DrawString(SCREEN_WIDTH - 2, y, char_button_border_right_s);

      focusRect_ = GUIRect(0, y, SCREEN_WIDTH - 1, 1);
    }

    y++;
  }
}

void ListView::DrawScrollBar() {
  size_t itemCount = dataSource_->GetItemCount();

  if (itemCount == 0) {
    return;
  }

  drawScrollBar(SCREEN_WIDTH - 1, 2, pageSize_, topIndex_, itemCount);
}

void ListView::DrawEmptyState() {
  drawEmptyState();
}

// UP / DOWN stop at the ends of the list (no wrap around), a page (ALT) moves by the page size and stops there too
void ListView::HandleUp(bool page) {
  const size_t itemCount = dataSource_->GetItemCount();

  if (itemCount == 0) {
    return;
  }

  const size_t step = page ? pageSize_ : 1;
  moveTo(findSelectable(currentIndex_ > step ? currentIndex_ - step : 0, false));
}

void ListView::HandleDown(bool page) {
  const size_t itemCount = dataSource_->GetItemCount();

  if (itemCount == 0) {
    return;
  }

  const size_t step = page ? pageSize_ : 1;
  const size_t last = itemCount - 1;
  moveTo(findSelectable(currentIndex_ + step < last ? currentIndex_ + step : last, true));
}

size_t ListView::findSelectable(size_t index, bool down) const {
  const size_t itemCount = dataSource_->GetItemCount();
  if (index >= itemCount) {
    return currentIndex_;
  }
  // in the direction of the move first, then back towards where we came from
  for (int pass = 0; pass < 2; pass++) {
    const bool forward = (pass == 0) ? down : !down;
    for (size_t i = index; i < itemCount; forward ? i++ : i--) {
      if (i == currentIndex_) {
        break;
      }
      if (dataSource_->IsRowSelectable((int)i)) {
        return i;
      }
      if (!forward && i == 0) {
        break;
      }
    }
  }
  return currentIndex_;
}

void ListView::moveTo(size_t index) {
  // at an end of the list: nothing moved, nothing to redraw or to tell the delegate
  if (index == currentIndex_) {
    return;
  }
  currentIndex_ = index;

  EnsureVisible();

  if (delegate_) {
    delegate_->OnItemNavigated((int)currentIndex_);
  }

  isDirty_ = true;
}

void ListView::HandleEnter() {
  if (delegate_ && dataSource_->IsRowSelectable((int)currentIndex_)) {
    delegate_->OnItemSelected((int)currentIndex_, selectedTab_);
  }
}

void ListView::HandleEdit() {
  if (delegate_) {
    delegate_->OnItemEdit((int)currentIndex_, selectedTab_);
  }
}

void ListView::EnsureVisible() {
  if (currentIndex_ < topIndex_) {
    topIndex_ = currentIndex_;
  } else if (currentIndex_ >= topIndex_ + pageSize_) {
    topIndex_ = currentIndex_ - pageSize_ + 1;
  }
  // at the top edge the rows above that cannot be selected (a header) are shown with the row
  if (currentIndex_ == topIndex_) {
    while (topIndex_ > 0 && currentIndex_ - topIndex_ + 1 < pageSize_ &&
           !dataSource_->IsRowSelectable((int)topIndex_ - 1)) {
      topIndex_--;
    }
  }
}

void ListView::SetCurrentIndex(size_t index) {
  size_t itemCount = dataSource_->GetItemCount();

  if (itemCount > 0 && index < itemCount) {
    // a row that cannot be selected moves on to the next one that can
    while (index < itemCount && !dataSource_->IsRowSelectable((int)index)) {
      index++;
    }
    if (index >= itemCount) {
      return;
    }
    currentIndex_ = index;
    EnsureVisible();
    isDirty_ = true;
  }
}
