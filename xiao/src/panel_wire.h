#pragma once
// The wire to the panel: finding each other, frames, and the Sense's own firmware. No Wi-Fi, no Bluetooth.
#include <stddef.h>
#include <stdint.h>

void wireBegin();
void wireLoop();
bool wireUp();                               // the panel answers
bool wireBusy();                             // new firmware is coming: the parts keep quiet
void wireSend(uint8_t type, const void *data, size_t n);
void wireTell(const char *text);             // a line for the panel's journal, and for the USB when nobody plays the panel there
