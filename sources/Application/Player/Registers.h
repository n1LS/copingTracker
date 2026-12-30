/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright (c) 2026 nILS Podewski
 *
 * This file is part of the copingTracker firmware
 */

#ifndef _REGISTERS_H_
#define _REGISTERS_H_

#include "Foundation/Types/Types.h"
#include <stdint.h>

// Every track has a bank of 16 registers of 8 bits: bank 0 is the flow track, banks 1..8 are the tracks 1..8. They
// are cleared when playback starts and only the player (core1) changes them.
//
// The value ABCD of a register command: A is the bank (0 = the bank of the track that runs the command, 1..8 = the
// bank of that track, F = the flow track, 9..E = the command is ignored), B the register, CD a byte:
//   Add / Sub / Mul / Div  register B of bank A +, -, *, / CD (unsigned, wraps around, / 0 gives FF)
//   Set                    register B of bank A = CD
//   Cpy                    register B of bank A is copied to register D of bank C (C as A)
//   If> / If< / Eql / Neq  register B of bank A >, <, ==, != CD: the condition for the commands after it, see
//                          CommandGate
#define REGISTER_BANKS 9
#define REGISTERS_PER_BANK 16
#define REGISTER_BANK_FLOW 0

class Registers {
public:
  enum Result {
    NotRegisterCommand, // anything else, the caller runs it
    Done,               // a register command ran (or was ignored, it had a bank that is not there)
    ConditionTrue,
    ConditionFalse
  };

  static void Clear();
  static uint8_t Get(int bank, int reg);
  // the register viewer (core0) changes them as well, a byte at a time
  static void Set(int bank, int reg, uint8_t value);

  static bool IsRegisterCommand(Token command);
  static bool IsConditional(Token command);

  // runs the command for the track with the bank localBank (REGISTER_BANK_FLOW or 1..8)
  static Result Execute(Token command, uint16_t param, int localBank);

private:
  // the bank of the digit A / C of the value, -1 for one that is not there
  static int bank(int digit, int localBank);

  static uint8_t banks_[REGISTER_BANKS][REGISTERS_PER_BANK];
};

// Which of the command columns of a step run, the conditionals decide it as they run from left to right:
// - a conditional in the first column: true runs the second column and not the third, false the third and not the
//   second (with hasElse false, a phrase step with its two columns: false skips the second, there is no else)
// - a conditional in the second column: false skips the third
// - a conditional in the third column does nothing
// A column that is skipped does not run at all, also when it is a conditional itself.
class CommandGate {
public:
  CommandGate() {
    Reset();
  }
  void Reset() {
    skip_[0] = skip_[1] = skip_[2] = false;
  }
  bool Runs(int column) const {
    return !skip_[column];
  }
  // a skipped column runs after all (an instrument table: the column is not in the row of the conditional)
  void Unskip(int column) {
    skip_[column] = false;
  }
  void Conditional(int column, bool result, bool hasElse = true) {
    switch (column) {
      case 0:
        if (result) {
          skip_[2] = skip_[2] || hasElse;
        } else {
          skip_[1] = true;
        }
        break;
      case 1:
        if (!result) {
          skip_[2] = true;
        }
        break;
      default:
        break;
    }
  }
  // runs a register command of a column that runs: the conditionals change the gate. Returns false for a command
  // that is not a register command (the caller runs it)
  bool RunRegisterCommand(int column, Token command, uint16_t param, int localBank, bool hasElse = true) {
    const Registers::Result result = Registers::Execute(command, param, localBank);
    if (result == Registers::NotRegisterCommand) {
      return false;
    }
    if (result == Registers::ConditionTrue || result == Registers::ConditionFalse) {
      Conditional(column, result == Registers::ConditionTrue, hasElse);
    }
    return true;
  }

private:
  bool skip_[3];
};

#endif
