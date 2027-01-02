#pragma once
// Commands by knocking on the panel's case: the board's QMI8658 (I2C 0x6B, not used by anything else), six commands
// taught like a remote's keys. The rules are in tap_model.h; this is the chip, the task that listens, the memory
// and what the portal asks. What a command does is one of the remote's functions (src/ir/ir_map.h), so the two
// never drift apart.
#include <ArduinoJson.h>
#include <stdint.h>

#if defined(BOARD_WAVESHARE_RGB_MATRIX) && defined(IR_ENABLED)
#define TAP_ENABLED 1

void tapBegin();                       // setup(), after boardI2cBegin() and irBegin()
void tapLoop();                        // every loop() pass: rhythms, teaching, the command's action
void tapJson(JsonObject out);          // GET /api/tap
bool tapSet(int on, int sens);         // -1 leaves a value as it is; sens 1..5
bool tapLearn(uint8_t slot);           // 0..5: the next three rhythms teach it
void tapCancel();
bool tapClear(int slot);               // -1: all
bool tapSetFn(uint8_t slot, uint8_t fn, uint8_t page);
bool tapRun(uint8_t slot);             // do what the command does, with no knock

#endif
