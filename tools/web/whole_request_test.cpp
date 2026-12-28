#include "../../src/web/whole_request.h"
#include <cstdio>
#include <string>
static int bad = 0;
static void is(const char *what, const std::string &s, int want, size_t cap = 2048, size_t there = 0) {
  std::string c = s.substr(0, cap); const int got = wholeRequest(c.data(), c.size(), cap, there ? there : s.size());
  if (got != want) { bad++; printf("%s: %d, not %d\n", what, got, want); }
}
int main() {
  const std::string G = "GET /api/info HTTP/1.1\r\nHost: x\r\n\r\n", P = "POST /a HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\n";
  is("whole", G, WR_READ); for (size_t i = 0; i < G.size(); i++) is("cut", G.substr(0, i), WR_WAIT);
  is("body here", P + "abcd", WR_READ); is("body to come", P + "abc", WR_WAIT); is("more than told", P + "abcdef", WR_READ);
  is("any case", "POST /a HTTP/1.1\r\ncONTENT-lENGTH:4\r\n\r\nab", WR_WAIT);
  is("lies", "POST /a HTTP/1.1\r\nContent-Length: 500000\r\n\r\n{", WR_READ_LONG); is("negative", "POST /a HTTP/1.1\r\nContent-Length: -5\r\n\r\n{}", WR_REFUSE);
  is("no number", "POST /a HTTP/1.1\r\nContent-Length: \r\n\r\n{}", WR_REFUSE); is("overflow", "POST /a HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\n", WR_REFUSE);
  is("name in the body only", "POST /a HTTP/1.1\r\nHost: y\r\n\r\n\r\nContent-Length: -1", WR_READ); is("x-content-length", "GET / HTTP/1.1\r\nX-Content-Length: -1\r\n\r\n", WR_READ);
  is("https", "\x16\x03\x01", WR_REFUSE); is("zeros", std::string(3, '\0'), WR_REFUSE); is("bare line ends", "GET / HTTP/1.1\n\n", WR_WAIT);
  is("long headers", "GET / HTTP/1.1\r\nCookie: " + std::string(4000, 'a') + "\r\n\r\n", WR_READ_LONG);
  is("a body that fits the window", "POST /a HTTP/1.1\r\nContent-Length: 4000\r\n\r\n" + std::string(3000, 'a'), WR_WAIT); is("there though not shown", "POST /a HTTP/1.1\r\nContent-Length: 4000\r\n\r\n" + std::string(4000, 'a'), WR_READ);
  const std::string M = "POST /update HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=q\r\nContent-Length: ", D = "--q\r\nContent-Disposition: form-data; name=\"f\"; filename=\"x\"\r\n\r\n";
  for (size_t i = 0; i < D.size(); i++) is("form, first part cut", M + "900000\r\n\r\n" + D.substr(0, i), WR_WAIT);
  is("form on its way", M + "900000\r\n\r\n" + D + "abc", WR_READ_LONG); is("form, a long name", M + "900000\r\n\r\n" + D.substr(0, 40) + std::string(3000, 'a'), WR_READ_LONG);
  const std::string W = D + "abc\r\n--q--\r\n"; is("small form", M + std::to_string(W.size()) + "\r\n\r\n" + W, WR_READ); is("small form, not all", M + std::to_string(W.size()) + "\r\n\r\n" + D, WR_WAIT);
  is("form without its end", M + std::to_string(D.size() + 3) + "\r\n\r\n" + D + "abc", WR_REFUSE); is("form of nothing", M + "0\r\n\r\n", WR_REFUSE); is("form of rubbish", M + "3\r\n\r\nabc", WR_REFUSE);
  puts(bad ? "whole_request: FAILED" : "whole_request: ok"); return bad != 0;
}
