#pragma once
// How many bytes a TCP socket has been given that the other side has not confirmed yet.
//
// Each packet on its way out takes a buffer of 190 bytes more than itself from the internal memory (1,626 B for a full one,
// 1,214 B for a kilobyte: exactly the refusals /api/info counts). On a busy channel they are sent again and again, and one
// page took 22 KB of the 23 KB there were (the panel, 2026-12-27). lwIP here has no option for a smaller send buffer, so a
// writer asks this and waits. Answered on lwIP's own task: a connection may be closed at any moment by the other side.
#include <lwip/sockets.h>
extern "C" {                               // its last declaration has no extern "C" of its own
#include <lwip/priv/sockets_priv.h>
}
#include <lwip/priv/tcpip_priv.h>
#include <lwip/api.h>
#include <lwip/tcp.h>

#define NET_IN_FLIGHT_MAX (2 * TCP_MSS)

struct NetInFlight { struct tcpip_api_call_data call; int fd; uint32_t bytes; };
static err_t netInFlightAsk(struct tcpip_api_call_data *c) {
  NetInFlight *q = reinterpret_cast<NetInFlight *>(c);
  struct lwip_sock *s = lwip_socket_dbg_get_socket(q->fd);
  if (s && s->conn && NETCONNTYPE_GROUP(s->conn->type) == NETCONN_TCP && s->conn->pcb.tcp && s->conn->pcb.tcp->state != LISTEN)
    q->bytes = TCP_SND_BUF - LWIP_MIN((uint32_t)TCP_SND_BUF, (uint32_t)s->conn->pcb.tcp->snd_buf);
  return ERR_OK;
}
static inline uint32_t netInFlight(int fd) {      // 0 too when there is no such connection any more: the send itself will say so
  NetInFlight q = {};
  q.fd = fd;
  tcpip_api_call(netInFlightAsk, &q.call);
  return q.bytes;
}
