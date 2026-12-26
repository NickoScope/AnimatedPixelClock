#pragma once
// What is plugged into the panel at this moment, in words for the agent. loop() only.
#include <ArduinoJson.h>
// full: with every reading; else a line for each device.
void devicesJson(JsonObject o, bool full);
