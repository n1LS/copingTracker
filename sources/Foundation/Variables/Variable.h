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

#ifndef _VARIABLE_H_
#define _VARIABLE_H_

#include "Externals/etl/include/etl/string.h"
#include "Foundation/Types/Types.h"

#define VAR_OFF -1

static const int MAX_VARIABLE_STRING_LENGTH = 40;

class Variable {

public:
  enum Type { INT, FLOAT, BOOL, CHAR_LIST, STRING };

public:
  Variable(Token id, int value = 0);
  Variable(Token id, float value = 0.0f);
  Variable(Token id, bool value = false);
  Variable(Token id, const char *value) = delete; // Use StringVariable
  Variable(Token id, const char *const *list, int size, int index = -1);

  virtual ~Variable();

  Token GetID();
  const char *GetName();

  Type GetType();
  void SetInt(int value, bool notify = true);
  int GetInt();
  void SetFloat(float value, bool notify = true);
  float GetFloat();
  virtual void SetString(const char *string, bool notify = true);
  virtual etl::string<MAX_VARIABLE_STRING_LENGTH> GetString();
  virtual etl::string<MAX_VARIABLE_STRING_LENGTH> GetPersistenceString();
  void SetBool(bool value, bool notify = true);
  bool GetBool();
  virtual void CopyFrom(Variable &other);
  // Not very clean !
  uint8_t GetListSize();
  const char *const *GetListPointer();
  virtual void Reset();

  // Check if the current value differs from the default value
  virtual bool IsModified();

  // A variable that is not persistent is left out when saving. For variables that only hook other state into the
  // variable handling (reset, modified check, clone) and have no value of their own to save.
  bool IsPersistent() const {
    return persist_;
  }

protected:
  void SetPersistent(bool persist) {
    persist_ = persist;
  }

public:

protected:
  virtual void onChange() {};
  void setStringValue(const char *value);

  Token id_;
  Type type_;
  uint8_t listSize_ = 0;
  bool persist_ = true;

  union {
    int int_;
    float float_;
    bool bool_;
    int index_;
  } value_;

  union {
    int int_;
    float float_;
    bool bool_;
    int index_;
  } defaultValue_;

  // list_ and stringValue_ are mutually exclusive:
  // list_ is only used when type_ == CHAR_LIST
  // stringValue_ is only used when type_ == STRING
  union {
    const char *const *list_;
    etl::istring *stringValue_;
  };
};
#endif
