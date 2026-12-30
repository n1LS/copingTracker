/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef VIEW_TYPE_H
#define VIEW_TYPE_H

enum ViewType {
  // first layer screens
  VT_BOOT,
  VT_SONG,
  VT_CHAIN,
  VT_HELP,
  VT_PHRASE,
  VT_PIANOROLL, // alternative view for VT_PHRASE, toggled with NAV + NAV
  VT_PROJECT,
  VT_DEVICE,
  VT_INSTRUMENT,
  VT_TABLE,      // Table screen under phrase
  VT_TABLE2,     // Table screen under instrument
  VT_TABLE_FLOW, // Table screen of the flow track of the song view (a flag column before each command)
  VT_GROOVE,
  VT_MIXER,
  VT_REGISTER, // the registers of all tracks, under the flow table
  // second layer screens
  VT_IMPORT,            // Sample file import
  VT_INSTRUMENT_IMPORT, // Instrument file import
  VT_SELECTPROJECT,     // Select project
  VT_THEME,             // Theme settings
  VT_SELECTTHEME,       // Theme selection
  VT_THEME_IMPORT,      // Theme file import
  VT_SAMPLE_EDITOR,     // Sample Editor
  VT_SAMPLE_SLICES,     // Sample slice editor
  VT_MODULATION,        // Instrument modulation & routing
  VT_MASTER,            // Master out effects
  VT_ROMPLER_EDIT,      // Rompler sample slots
  VT_ROMPLER_PRESET,    // Rompler preset list
};

#endif