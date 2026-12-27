#pragma once
// A connection to a server by the Sense's Wi-Fi, for the panel when its own has none (xiao/src/pipe.cpp holds the other end).
//
// The panel talks to itself: a local port, 127.0.0.1, is the near end, and what is written there goes over the wire. So the
// TLS stays where it was, on the panel: TlsClient (src/net/tls_client.h) connects to the local port in the server's name and
// checks the server's certificate as ever. The Sense carries closed bytes and sees no key.
//
// One at a time. pipeOpen() waits, so never from loop(): it is loop() that carries.
#include <stdint.h>
#include "link_proto.h"

#if defined(XIAO_LINK_ENABLED)
bool     pipeCan();                                      // the Sense is there and knows how
uint16_t pipeOpen(const char *host, uint16_t port, uint32_t ms);      // the local port, or 0: pipeWhy()
void     pipeClose();                                    // by who opened it
const char *pipeWhy();
void     pipeLoop();
void     pipeTake(const lnk::Frame &f);
uint32_t pipeCount();                                    // connections carried since the start
bool     homeNet(lnk::Net &n);                           // the home's Wi-Fi, also while the panel is off it
#else
inline bool     pipeCan() { return false; }
inline uint16_t pipeOpen(const char *, uint16_t, uint32_t) { return 0; }
inline void     pipeClose() {}
inline const char *pipeWhy() { return ""; }
inline uint32_t pipeCount() { return 0; }
#endif
