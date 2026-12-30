/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#pragma once

#define SWITCHABLE(Y, A, B)                                                                                            \
  static constexpr Color Y(bool selected) {                                                                            \
    return selected ? A : B;                                                                                           \
  }

#define FIXED(Y, A) static constexpr Color Y = A;

#define KEY(x) (x ? LIGHT_BLUE : BLUE)
#define INPUT(x) (x ? LIGHT_RED : WHITE)
#define BUTTON(x) (x ? BLUE : BLUE)
struct Theme {

  struct VU {
    FIXED(clip, LIGHT_RED)
    FIXED(warn, LIGHT_YELLOW)
    FIXED(normal, GREEN)
  };

  struct Data {
    FIXED(negative, LIGHT_RED)
    FIXED(positive, LIGHT_GREEN)
  };

  struct Waveform {
    FIXED(normal, LIGHT_GRAY)
    FIXED(baseline, GRAY)
    SWITCHABLE(marker, LIGHT_CYAN, CYAN)
    SWITCHABLE(border, LIGHT_BLUE, BLUE)
  };

  struct Input {
    FIXED(cursor, LIGHT_RED)
    FIXED(placeholder, LIGHT_GRAY)
    SWITCHABLE(bg, INPUT(1), BLACK)
    SWITCHABLE(fg, BLACK, INPUT(0))
  };

  struct InstrumentInput {
    FIXED(cursor, BLACK)
    FIXED(placeholder, LIGHT_GRAY)
    SWITCHABLE(bg, WHITE, GRAY)
    SWITCHABLE(fg, LIGHT_RED, WHITE)
  };

  struct PanelInput {
    FIXED(cursor, LIGHT_YELLOW)
    FIXED(placeholder, GRAY)
    SWITCHABLE(bg, WHITE, LIGHT_GRAY)
    SWITCHABLE(fg, LIGHT_RED, GRAY)
  };

  struct SemanticColors {
    FIXED(offScale, LIGHT_YELLOW)
    FIXED(pitch, MAGENTA)
    FIXED(filter, LIGHT_RED)
    FIXED(volume, LIGHT_YELLOW)
    SWITCHABLE(sample, LIGHT_CYAN, CYAN)
    FIXED(effect, LIGHT_BLUE)
    FIXED(table, LIGHT_GRAY)
  };

  struct Button {
    SWITCHABLE(bg, BUTTON(0), BLACK)
    SWITCHABLE(fg, WHITE, BUTTON(1))
  };

  struct PanelButton {
    SWITCHABLE(bg, BUTTON(0), LIGHT_GRAY)
    SWITCHABLE(fg, WHITE, BUTTON(1))
  };

  struct Notes {
    SWITCHABLE(bg, KEY(1), KEY(0))
    SWITCHABLE(fg, BLACK, BLACK)
  };

  struct View {
    struct Title {
      FIXED(bg, KEY(0))
      FIXED(fg, WHITE)
    };

    struct Map {
      SWITCHABLE(bg, KEY(1), Theme::View::bg)
      SWITCHABLE(fg, BLACK, Theme::View::fg)
      FIXED(unreachable, LIGHT_GRAY);
    };

    FIXED(bg, BLACK)
    FIXED(fg, WHITE)
    FIXED(legend, LIGHT_GRAY)
    SWITCHABLE(empty, LIGHT_RED, LIGHT_BLUE)
    SWITCHABLE(scrollbar, LIGHT_GRAY, GRAY)

    FIXED(inactive, GRAY)
    FIXED(uiLoad, LIGHT_GRAY)
    FIXED(separator, GRAY)

    SWITCHABLE(index, LIGHT_CYAN, CYAN)
    SWITCHABLE(help, WHITE, LIGHT_GRAY)

    // states
    FIXED(warning, LIGHT_YELLOW)
    FIXED(error, LIGHT_RED)
    FIXED(info, YELLOW)
    FIXED(charging, GREEN)

    struct PianoRoll {
      FIXED(fg, WHITE)
    };

    struct Selection {
      SWITCHABLE(bg, WHITE, Theme::View::bg)
      SWITCHABLE(fg, RED, Theme::View::fg)
    };

    struct Button {
      SWITCHABLE(fg, BLACK, WHITE)
      SWITCHABLE(bg, LIGHT_GREEN, GRAY)
    };

    struct Tab {
      SWITCHABLE(fg, BLACK, LIGHT_GRAY)
      SWITCHABLE(bg, LIGHT_YELLOW, BLACK)
    };
  };

  // the sample slots of the Rompler
  struct SlotSelector {
    SWITCHABLE(fg, WHITE, BLACK)
    SWITCHABLE(bg, LIGHT_GRAY, GRAY)
    // the slot that is edited, and the same while the slot selector has the focus
    FIXED(activeFg, BLACK)
    FIXED(activeBg, LIGHT_YELLOW)
    FIXED(focusFg, LIGHT_RED)
    FIXED(focusBg, WHITE)
  };

  struct FileList {
    FIXED(directory, LIGHT_YELLOW)
    FIXED(file, Theme::View::fg)
    FIXED(icon, LIGHT_GRAY)
  };

  struct Dialog {
    FIXED(bg, LIGHT_GRAY)
    FIXED(fg, BLACK)
    FIXED(inactive, GRAY)

    struct Panel {
      FIXED(bg, BLACK);
      FIXED(fg, LIGHT_GRAY);
      FIXED(sub, GRAY);

      struct Input {
        SWITCHABLE(fg, LIGHT_RED, WHITE)
        SWITCHABLE(bg, WHITE, Theme::Dialog::Panel::bg)
      };
    };

    struct SubPanel {
      struct Input {
        SWITCHABLE(fg, LIGHT_RED, WHITE)
        SWITCHABLE(bg, WHITE, Theme::Dialog::Panel::bg)
      };
    };

    struct Icon {
      FIXED(info, LIGHT_YELLOW);
      FIXED(error, LIGHT_RED)
      FIXED(success, LIGHT_GREEN)
      FIXED(warning, YELLOW)
    };

    struct Title {
      FIXED(fg, WHITE)
      FIXED(bg, LIGHT_BLUE)
    };

    struct Button {
      SWITCHABLE(fg, WHITE, WHITE)
      SWITCHABLE(bg, BLUE, GRAY)
      FIXED(down, LIGHT_BLUE)
    };

    struct Selectable {
      SWITCHABLE(fg, WHITE, BLACK)
      SWITCHABLE(bg, LIGHT_BLUE, LIGHT_GRAY)
    };
  };

  struct Phrase {
    SWITCHABLE(note, WHITE, LIGHT_GRAY)
    SWITCHABLE(instrument, LIGHT_BLUE, BLUE)
    SWITCHABLE(volume, LIGHT_RED, RED)
    SWITCHABLE(command1, LIGHT_YELLOW, YELLOW)
    SWITCHABLE(command2, LIGHT_GREEN, GREEN)
    SWITCHABLE(command3, LIGHT_CYAN, CYAN)
  };

  struct Song {
    struct Playback {
      FIXED(active, LIGHT_GREEN)
      FIXED(muted, LIGHT_RED)
      FIXED(live, LIGHT_YELLOW)
    };

    FIXED(placeholder, GRAY)
    SWITCHABLE(fg, WHITE, LIGHT_GRAY)
    SWITCHABLE(preview, LIGHT_GRAY, GRAY)
  };
};
