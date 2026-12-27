// ============================================================
// upload_route.h - a POST route that takes a multipart file and nothing else
// ============================================================
// WebServer's server.on(uri, method, done, chunk) hands `chunk` two kinds of
// body: a multipart file, through upload(), and ANY other POST body, through
// raw() (FunctionRequestHandler, arduino-esp32 2.0.17, RequestHandlersImpl.h).
// Every chunk handler here reads server.upload(), which during a raw body is a
// reference through a null pointer. On 2026-09-24 one `curl --data-binary` to
// /api/lua/upload crashed the panel with LoadProhibited in
// handleLuaUploadChunk, and the new firmware was rolled back for it: any
// machine on the network could do the same to any of the four upload routes.
//
// Here a raw body is read and thrown away as it arrives, 1.4 KB at a time
// (the library's own loop; nothing is kept), `chunk` never sees it, and only
// `done` runs - which answers "no file" when no upload started.
//
// And it waits out a pause of the network. The library's read has no time-out:
// it sits in loop() until a byte comes, and past 15 s the task watchdog
// restarted the panel in the middle of an update (2026-12-26, 23:39). While a
// file is coming in, loop() is not under that watchdog; a timer is over it
// instead, and after 40 s without a byte closes the connection, so that the
// read ends, the handler is told UPLOAD_FILE_ABORTED and the panel goes on.
// ============================================================
#ifndef UPLOAD_ROUTE_H
#define UPLOAD_ROUTE_H

#include <WebServer.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <atomic>

class UploadWatch {
 public:
  void step(WebServer &s, HTTPUploadStatus now) {            // loop()'s task, at every piece
    last_ = millis();
    if (now == UPLOAD_FILE_START && !on_) {
      fd_ = s.client().fd();
      esp_timer_create_args_t a = {};
      a.callback = tick; a.arg = this; a.name = "upload";
      if (!timer_ && esp_timer_create(&a, &timer_) != ESP_OK) timer_ = nullptr;
      if (!timer_ || esp_timer_start_periodic(timer_, 1000000) != ESP_OK) return;   // then the watchdog stays, as before
      on_ = true;
      esp_task_wdt_delete(nullptr);
    } else if (on_ && (now == UPLOAD_FILE_END || now == UPLOAD_FILE_ABORTED)) {
      esp_timer_stop(timer_);
      on_ = false;
      esp_task_wdt_add(nullptr);
    }
  }

 private:
  static void tick(void *p) {
    UploadWatch &w = *(UploadWatch *)p;
    if (millis() - w.last_ < 40000) return;
    w.last_ = millis();
    ::shutdown(w.fd_, SHUT_RDWR);
  }
  std::atomic<uint32_t> last_{0};
  int fd_ = -1;
  bool on_ = false;
  esp_timer_handle_t timer_ = nullptr;
};

class UploadRoute : public RequestHandler {
 public:
  UploadRoute(const char *uri, WebServer::THandlerFunction done, WebServer::THandlerFunction chunk)
      : uri_(uri), done_(done), chunk_(chunk) {}

  bool canHandle(HTTPMethod method, String uri) override {
    return method == HTTP_POST && uri == uri_;
  }
  bool canUpload(String uri) override { return uri == uri_; }
  bool canRaw(String uri) override { return uri == uri_; }   // taken, to be dropped
  bool handle(WebServer &, HTTPMethod method, String uri) override {
    if (!canHandle(method, uri)) return false;
    done_();
    return true;
  }
  void upload(WebServer &s, String uri, HTTPUpload &u) override {
    if (!canUpload(uri)) return;
    static UploadWatch watch;                                // one server, one upload at a time
    watch.step(s, u.status);
    chunk_();
  }
  // Fed per chunk like the upload handlers: a large or slow body keeps loop()
  // inside the library's read loop, past the 15 s task watchdog otherwise.
  void raw(WebServer &, String, HTTPRaw &) override { esp_task_wdt_reset(); }

 private:
  const char *uri_;
  WebServer::THandlerFunction done_, chunk_;
};

// server.on(uri, HTTP_POST, done, chunk), without the raw path into chunk.
inline void serverOnUpload(WebServer &s, const char *uri, WebServer::THandlerFunction done,
                           WebServer::THandlerFunction chunk) {
  s.addHandler(new UploadRoute(uri, done, chunk));
}

#endif
