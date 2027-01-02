#pragma once
// A connection to a server by the Sense's Wi-Fi, for the panel when its own has none (xiao/src/pipe.cpp holds the other end).
//
// What goes through is closed by the panel's own TLS (TlsClient, src/net/tls_client.h): it takes and gives its bytes here, in
// two rings of PSRAM, and loop() carries them over the wire. The Sense carries closed bytes and sees no key. Until 2.21.3
// there was a connection of the panel to itself in between, 127.0.0.1: two sockets more and their buffers in internal memory.
//
// One at a time. pipeOpen() waits, so never from loop(): it is loop() that carries.
#include <stddef.h>
#include <stdint.h>
#include "link_proto.h"

#if defined(XIAO_LINK_ENABLED)
bool     pipeCan();                                      // the Sense is there and knows how
bool     pipeOpen(const char *host, uint16_t port, uint32_t ms);      // false: pipeWhy()
int      pipeSend(const uint8_t *p, size_t n);            // taken so many; 0: no room now; -1: over
int      pipeRecv(uint8_t *p, size_t n);                  // given so many; 0: nothing yet; -1: over, and all was read
void     pipeClose();                                    // by who opened it
const char *pipeWhy();
void     pipeState(char *out, size_t n);       // where the bytes stand, for the log: a road that broke half way
void     pipeLoop();
void     pipeTake(const lnk::Frame &f);
uint32_t pipeCount();                                    // connections carried since the start
bool     homeNet(lnk::Net &n);                           // the home's Wi-Fi, also while the panel is off it
#else
inline bool     pipeCan() { return false; }
inline bool     pipeOpen(const char *, uint16_t, uint32_t) { return false; }
inline int      pipeSend(const uint8_t *, size_t) { return -1; }
inline int      pipeRecv(uint8_t *, size_t) { return -1; }
inline void     pipeClose() {}
inline const char *pipeWhy() { return ""; }
inline void pipeState(char *out, size_t n) { if (n) *out = 0; }
inline uint32_t pipeCount() { return 0; }
#endif
