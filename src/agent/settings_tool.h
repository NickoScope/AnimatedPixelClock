#pragma once
// settings_tool.h - the portal's switches in the agent's hands. loop() only; said: what was done, or why not.
#include <Arduino.h>
// value -1, on -1: not given.
bool settingsAct(const String &op, const String &name, int value, int on, const String &from, const String &to, String &said);
