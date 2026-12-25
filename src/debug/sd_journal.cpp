// The log on the card. See sd_journal.h.
#include "sd_journal.h"
#if defined(SD_JOURNAL_ENABLED)
#include <Arduino.h>
#include <WebServer.h>
#include <dirent.h>
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../web/web.h"
#include "../network/network.h"
#include "dbg_log.h"

extern WebServer server;

namespace {
const uint32_t kEveryMs   = 5000;
const uint32_t kNoClockMs = 120000;                 // then without a date: better than never
const uint64_t kKeepFree  = 200ULL * 1024 * 1024;
const size_t   kNotes     = 8192;                   // of each kind, between two writes
const size_t   kOut       = 8192;
const size_t   kReadMax   = 16384;
#if defined(AGENT_TEST_HOST)
const char *kRoot = "/littlefs/card";                    // a virtual twin has no card
#else
const char *kRoot = "/sdcard";
#endif

struct Notes { char *buf = nullptr; size_t n = 0; uint32_t lost = 0; } s_notes[2];
SemaphoreHandle_t s_mx = nullptr;
char    *s_out = nullptr, *s_in = nullptr;          // the task's
uint32_t s_cursor = 0, s_lastMs = 0;
bool     s_lineStart = true;
uint64_t s_written = 0;

void *ps(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

SemaphoreHandle_t mutex() {
  static portMUX_TYPE once = portMUX_INITIALIZER_UNLOCKED;
  if (!s_mx) {
    SemaphoreHandle_t m = xSemaphoreCreateMutex();
    portENTER_CRITICAL(&once);
    if (!s_mx) { s_mx = m; m = nullptr; }
    portEXIT_CRITICAL(&once);
    if (m) vSemaphoreDelete(m);
  }
  return s_mx;
}

void note(int kind, const char *line) {
  if (!mutex()) return;
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  xSemaphoreTake(s_mx, portMAX_DELAY);
  Notes &q = s_notes[kind];
  if (!q.buf) q.buf = (char *)ps(kNotes);
  const size_t n = strlen(line);
  if (!q.buf || q.n + n + 12 > kNotes) q.lost++;
  else {
    q.n += (size_t)sprintf(q.buf + q.n, "%02d:%02d:%02d ", t.tm_hour, t.tm_min, t.tm_sec);
    for (size_t i = 0; i < n; i++) q.buf[q.n++] = (uint8_t)line[i] < 0x20 ? ' ' : line[i];
    q.buf[q.n++] = '\n';
  }
  xSemaphoreGive(s_mx);
}

bool append(const char *path, const char *p, size_t n) {
  const int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);   // no stdio: its buffer would be 4 KB of internal RAM
  if (fd < 0) return false;
  const bool ok = write(fd, p, n) == (ssize_t)n;
  close(fd);
  if (ok) s_written += n;
  return ok;
}

bool dayOk(const char *d) {
  for (int i = 0; i < 10; i++)
    if (i == 4 || i == 7 ? d[i] != '-' : d[i] < '0' || d[i] > '9') return false;
  return d[10] == 0;
}
}  // namespace

void sdJournalNote(const char *line) { note(0, line); }
void sdJournalPrivate(const char *line) { note(1, line); }

void sdJournalWrite(const char *root, uint64_t freeBytes) {
  if (millis() - s_lastMs < kEveryMs) return;
  s_lastMs = millis();
  const time_t now = time(nullptr);
  const bool dated = now > 1600000000;
  if (!dated && millis() < kNoClockMs) return;      // the ring keeps it meanwhile
  if (freeBytes < kKeepFree + s_written || !mutex()) return;
  if (!s_out) s_out = (char *)ps(kOut);
  if (!s_in) s_in = (char *)ps(DBG_LOG_READ_MAX);
  if (!s_out || !s_in) return;
  struct tm t;
  localtime_r(&now, &t);
  char dir[32], path[64], stamp[12];
  snprintf(dir, sizeof dir, "%s/journal", root);
  mkdir(root, 0755);
  mkdir(dir, 0755);                                 // there already, as a rule
  if (dated) snprintf(path, sizeof path, "%s/%04d-%02d-%02d", dir, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  else       snprintf(path, sizeof path, "%s/0000-00-00", dir);
  char *end = path + strlen(path);
  snprintf(stamp, sizeof stamp, "%02d:%02d:%02d ", t.tm_hour, t.tm_min, t.tm_sec);

  for (int kind = 0; kind < 2; kind++) {
    xSemaphoreTake(s_mx, portMAX_DELAY);
    const size_t n = s_notes[kind].n;
    if (n) memcpy(s_out, s_notes[kind].buf, n);
    s_notes[kind].n = 0;
    xSemaphoreGive(s_mx);
    strcpy(end, kind ? "-agent.log" : ".log");
    if (n && !kind && !s_lineStart) { append(path, "\n", 1); s_lineStart = true; }
    if (n) append(path, s_out, n);
  }
  strcpy(end, ".log");
  if (dbgLogSeq() < s_cursor) s_cursor = 0;         // the log was cleared, or off and on
  for (int pass = 0; pass < 40; pass++) {
    uint32_t from = s_cursor;
    const uint32_t n = dbgLogRead(s_cursor, s_in, DBG_LOG_READ_MAX, &from);
    if (!n) break;
    size_t o = 0;
    if (from > s_cursor) o += (size_t)snprintf(s_out, 64, "%s%s[journal] %u B lost\n", s_lineStart ? "" : "\n", stamp, (unsigned)(from - s_cursor));
    for (uint32_t i = 0; i < n && o < kOut - 16; i++) {
      if (s_in[i] == '\r') continue;
      if (s_lineStart && s_in[i] != '\n') { memcpy(s_out + o, stamp, 9); o += 9; }
      s_lineStart = s_in[i] == '\n';
      s_out[o++] = s_in[i];
    }
    if (!append(path, s_out, o)) return;            // the same bytes again next time
    s_cursor = from + n;
  }
}

void sdJournalWebBegin() {
  server.on("/api/journal", HTTP_GET, []() {
    netMarkHttp();
    if (webHostForeign()) { server.send(403, "text/plain", "wrong host\n"); return; }
    server.sendHeader("Cache-Control", "no-store");
    const String day = server.arg("day");
    char path[64];
    if (!day.length()) {
      snprintf(path, sizeof path, "%s/journal", kRoot);
      String out = "{\"success\":true,\"days\":[";
      bool any = false;
      if (DIR *d = opendir(path)) {
        while (struct dirent *e = readdir(d)) {
          String n = e->d_name;
          if (n.length() != 14 || !n.endsWith(".log")) continue;    // not the agent's
          struct stat st;
          const String full = String(path) + "/" + n;
          if (stat(full.c_str(), &st)) continue;
          out += String(any ? "," : "") + "{\"day\":\"" + n.substring(0, 10) + "\",\"bytes\":" + String((uint32_t)st.st_size) + "}";
          any = true;
        }
        closedir(d);
      }
      server.send(200, "application/json", out + "]}");
      return;
    }
    if (!dayOk(day.c_str())) { server.send(400, "text/plain", "day is 2026-12-25\n"); return; }
    snprintf(path, sizeof path, "%s/journal/%s.log", kRoot, day.c_str());
    const int fd = open(path, O_RDONLY);
    if (fd < 0) { server.send(404, "text/plain", "no journal for that day\n"); return; }
    const long size = lseek(fd, 0, SEEK_END);
    long from = server.arg("from").toInt();
    if (from < 0) from = size + from;
    from = constrain(from, 0L, size);
    static char *buf = nullptr;
    if (!buf) buf = (char *)ps(kReadMax);
    ssize_t n = 0;
    if (buf && lseek(fd, from, SEEK_SET) == from) n = read(fd, buf, kReadMax);
    close(fd);
    if (!buf || n < 0) { server.send(503, "text/plain", "try again\n"); return; }
    server.sendHeader("X-Journal-From", String(from));
    server.sendHeader("X-Journal-Size", String(size));
    server.send_P(200, "text/plain; charset=utf-8", buf, (size_t)n);
  });
}
#endif
