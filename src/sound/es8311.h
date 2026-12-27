#pragma once
// The panel's codec, output half only: an ES8311 at 0x18 on the shared I2C bus, fed over I2S by the S3 (MCLK 256 fs on
// IO12), a mono DAC, then an NS4150B amplifier that IO11 switches. The register sequence is Espressif's
// (esp-bsp components/es8311, Apache-2.0), for 48 kHz, 16 bit, slave. Every call belongs to the loop task: board_i2c.h.
#include <stdint.h>
#if defined(SOUND_ENABLED)
namespace es8311 {
bool there();                    // answers on the bus
bool begin();                    // MCLK must be running
void mute(bool on);
void end();                      // the DAC and the references off
}
#endif
