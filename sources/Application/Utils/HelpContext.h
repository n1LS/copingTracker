/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef HELP_CONTEXT_H
#define HELP_CONTEXT_H

#include <stdint.h>

// Where a command is used: its help can have its own text there (the TBL / FLW blocks in Commands.copingDoc),
// otherwise the text of the phrase is shown.
enum class HelpContext : uint8_t { Phrase, Table, FlowTable };

#endif
