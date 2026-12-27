// How much memory Wi-Fi may take. arduino-esp32 2.0.17 lets it have 32 buffers for sending and 32 for receiving, each of up to
// 1.6 KB of internal memory, taken when wanted: over 100 KB, on a board that has some 15 KB left. Whenever the channel halted, a
// page or a question took all there was, a buffer for sending was refused, and nothing left the board again until Wi-Fi was
// started anew: a dozen times on 2026-12-27 (WiFiGeneric.cpp:674, wifiLowLevelInit).
//
// So the four for sending are taken once, at the start, and can never be refused; what waits for them waits in PSRAM. Receiving
// stays as it was, 32: a packet that finds no memory is sent again by the other side. It was eight in 2.21.3, and that was wrong: what a
// socket has not read yet lies in those very buffers, two uploads broken off held them all, and the panel could hear nobody
// (21:19 that evening, until it was switched off). The library builds its settings inside itself,
// so the linker brings its call here (--wrap, platformio.ini).
#if defined(NET_TX_STATIC)
#include <esp_wifi.h>

extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t *c);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *given) {
  wifi_init_config_t c = *given;
  c.tx_buf_type = 0;
  c.static_tx_buf_num = NET_TX_STATIC;
  c.dynamic_tx_buf_num = 0;
  c.cache_tx_buf_num = 16;
  c.static_rx_buf_num = 4;
  c.dynamic_rx_buf_num = 32;
  c.rx_ba_win = 6;
  return __real_esp_wifi_init(&c);
}
#endif
