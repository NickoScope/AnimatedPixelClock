// The SD card in a browser. See sd_files.h.
#include "sd_files.h"
#if defined(AGENT_ENABLED)
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <dirent.h>
#include <errno.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../agent/agent.h"
#include "../clips/clip_sd.h"
#include "../network/network.h"
#include "../util/psram_json.h"
#include "../web/upload_route.h"
#include "../web/web.h"
#include "sd_page.h"

extern WebServer server;

namespace {
#if defined(AGENT_TEST_HOST)
const char *kRoot = "/littlefs/card";        // a virtual twin has no card: a folder stands in for it
bool cardIn() { mkdir(kRoot, 0755); return true; }
#else
const char *kRoot = "/sdcard";
bool cardIn() { return clipSdMounted(); }
#endif
const size_t kPiece   = 32768;
const int    kPage    = 60;                  // entries a listing returns
const int    kPortion = 25;                  // files deleted in one turn of loop()
char *s_buf = nullptr;                       // PSRAM, kPiece

char *buffer() {
  if (!s_buf) s_buf = (char *)heap_caps_malloc(kPiece, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return s_buf;
}

// "/" or "/a/b": absolute, no "..", nothing FAT forbids. The card and no other part of the file system.
bool pathOk(const String &p) {
  if (!p.length() || p.length() > 200 || p[0] != '/') return false;
  if (p == "/") return true;
  if (p.endsWith("/") || p.indexOf("//") >= 0) return false;
  for (size_t i = 0; i < p.length(); i++) if ((uint8_t)p[i] < 0x20 || strchr("\\:*?\"<>|", p[i])) return false;
  int at = 1;
  while (at > 0) {
    const int next = p.indexOf('/', at);
    const String part = next < 0 ? p.substring(at) : p.substring(at, next);
    if (part == "." || part == ".." || part.endsWith(" ") || part.endsWith(".")) return false;
    at = next < 0 ? 0 : next + 1;
  }
  return true;
}
String full(const String &p) { return String(kRoot) + (p == "/" ? "" : p); }

void say(int code, JsonDocument &d) {
  String out;
  serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}
void refuse(int code, const char *why) { JsonDocument d(psramJson()); d["success"] = false; d["error"] = why; say(code, d); }
const char *why(int e) {
  switch (e) {
    case ENOENT: return "такого файла или папки уже нет";
    case EEXIST: return "такое имя уже занято";
    case ENOSPC: return "на карте нет места";
    case EIO:    return "карта не отвечает";
    default:     return "карта отказала";
  }
}

// Deletes at most `budget` entries under a folder, the folder itself last. 1 done, 0 more to do, -1 refused.
int prune(const String &dir, int &budget, int depth) {
  if (depth > 12) return -1;
  while (budget > 0) {
    DIR *d = opendir(dir.c_str());
    if (!d) return -1;
    String sub;
    String names[8];
    int n = 0;
    while (struct dirent *e = readdir(d)) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
      const String p = dir + "/" + e->d_name;
      if (e->d_type == DT_DIR) { if (!sub.length()) sub = p; }
      else if (n < 8) names[n++] = p;
      if (n == 8) break;
    }
    closedir(d);                               // nothing is removed under an open listing
    if (!n && !sub.length()) return rmdir(dir.c_str()) ? -1 : 1;
    for (int k = 0; k < n; k++) { if (unlink(names[k].c_str())) return -1; budget--; }
    if (!n) { const int r = prune(sub, budget, depth + 1); if (r <= 0) return r; budget--; }
    esp_task_wdt_reset();
  }
  return 0;
}

void list(const String &path, int from, JsonDocument &d) {
  DIR *dir = opendir(full(path).c_str());
  if (!dir) return refuse(404, why(ENOENT));
  JsonArray out = d["items"].to<JsonArray>();
  int at = 0;
  while (struct dirent *e = readdir(dir)) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    if (at++ < from || (int)out.size() >= kPage) continue;
    JsonObject o = out.add<JsonObject>();
    o["name"] = e->d_name;
    struct stat st;
    const bool ok = !stat((full(path) + "/" + e->d_name).c_str(), &st);
    o["dir"] = e->d_type == DT_DIR;
    if (ok && e->d_type != DT_DIR) o["size"] = (uint32_t)st.st_size;
    if (ok && st.st_mtime > 400000000) o["time"] = (uint32_t)st.st_mtime;
    esp_task_wdt_reset();
  }
  closedir(dir);
  d["total"] = at;
  say(200, d);
}

void handleOps() {
  netMarkHttp();
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!server.header("Content-Type").startsWith("application/json")) return refuse(415, "Content-Type must be application/json");
  JsonDocument in(psramJson());
  if (server.clientContentLength() > 4096 || deserializeJson(in, server.arg("plain"))) return refuse(400, "invalid JSON");
  if (!agentPinOk(in["pin"] | (const char *)nullptr)) return;
  const String op = in["op"] | "", path = in["path"] | "/";
  JsonDocument d(psramJson());
  d["success"] = true;
  if (op == "mount") {
#if !defined(AGENT_TEST_HOST)
    if (!clipSdMount()) return refuse(503, "карты нет в слоте, или она не в формате FAT32");
#endif
    return say(200, d);
  }
  if (!cardIn()) return refuse(503, "карта не подключена");
  if (op == "eject") {
#if !defined(AGENT_TEST_HOST)
    if (!clipSdUnmount()) return refuse(503, "карта занята, попробуйте ещё раз");
#endif
    return say(200, d);
  }
  if (!pathOk(path)) return refuse(400, "такое имя не подходит");
  if (op == "list") {
    d["totalKB"] = (uint32_t)(clipSdTotalBytes() >> 10); d["freeKB"] = (uint32_t)(clipSdFreeBytes() >> 10);
    return list(path, constrain(in["from"] | 0, 0, 100000), d);
  }
  if (path == "/") return refuse(400, "это сама карта");
  if (op == "mkdir") {
    if (mkdir(full(path).c_str(), 0755)) return refuse(409, why(errno));
  } else if (op == "rename") {
    const String to = in["to"] | "";
    if (!pathOk(to) || to == "/") return refuse(400, "такое имя не подходит");
    struct stat st;
    if (!stat(full(to).c_str(), &st) && !to.equalsIgnoreCase(path)) return refuse(409, why(EEXIST));
    if (rename(full(path).c_str(), full(to).c_str())) return refuse(409, why(errno));
  } else if (op == "delete") {
    struct stat st;
    if (stat(full(path).c_str(), &st)) return refuse(404, why(ENOENT));
    if (S_ISDIR(st.st_mode)) {
      int budget = kPortion;
      const int r = prune(full(path), budget, 0);
      if (r < 0) return refuse(409, "не всё удалось удалить: файл занят или карта отказала");
      d["more"] = r == 0;
    } else if (unlink(full(path).c_str())) return refuse(409, why(errno));
    if (!(d["more"] | false)) clipSdRefresh();
  } else return refuse(400, "one of list, mkdir, rename, delete, eject, mount");
  say(200, d);
}

void handleGet() {
  netMarkHttp();
  if (webHostForeign()) return refuse(403, "wrong host");
  if (!agentPinOk(server.header("X-Agent-Pin").c_str())) return;
  const String path = server.arg("path");
  if (!cardIn()) return refuse(503, "карта не подключена");
  if (!pathOk(path)) return refuse(400, "такое имя не подходит");
  struct stat st;
  if (stat(full(path).c_str(), &st) || S_ISDIR(st.st_mode)) return refuse(404, why(ENOENT));
  const int fd = open(full(path).c_str(), O_RDONLY);
  const uint32_t from = strtoul(server.arg("from").c_str(), nullptr, 10), size = (uint32_t)st.st_size;
  ssize_t n = -1;
  if (fd >= 0 && buffer()) {
    n = from >= size ? 0 : lseek(fd, (off_t)from, SEEK_SET) < 0 ? -1 : read(fd, s_buf, kPiece);
  }
  if (fd >= 0) close(fd);
  if (n < 0) return refuse(503, why(EIO));
  server.sendHeader("X-Size", String(size));
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.send_P(200, "application/octet-stream", s_buf, (size_t)n);     // never as a page: a file could be a script
}

// ---- one piece of an upload. Gathered in PSRAM, written at its end: the card is asked once a piece.
size_t s_got = 0;
bool   s_bad = false, s_began = false;

void pieceChunk() {
  HTTPUpload &u = server.upload();
  esp_task_wdt_reset();
  if (u.status == UPLOAD_FILE_START) { s_got = 0; s_began = true; s_bad = !buffer(); }
  else if (u.status == UPLOAD_FILE_WRITE) {
    if (s_bad || s_got + u.currentSize > kPiece) { s_bad = true; return; }
    memcpy(s_buf + s_got, u.buf, u.currentSize);
    s_got += u.currentSize;
  } else if (u.status == UPLOAD_FILE_ABORTED) s_bad = true;
}
void pieceDone() {
  netMarkHttp();
  const bool began = s_began;
  s_began = false;
  if (webOriginForeign() || webHostForeign()) return refuse(403, "refused: this request came from another origin");
  if (!agentPinOk(server.header("X-Agent-Pin").c_str())) return;
  const String path = server.arg("path");
  if (!cardIn()) return refuse(503, "карта не подключена");
  if (!pathOk(path) || path == "/") return refuse(400, "такое имя не подходит");
  if (!began || s_bad) return refuse(400, "кусок файла не дошёл");
  const uint32_t from = strtoul(server.arg("from").c_str(), nullptr, 10);
  const String to = full(path), part = to + ".part";
  if (from && clipSdTotalBytes() && clipSdFreeBytes() < 1024ULL * 1024) return refuse(507, why(ENOSPC));
  const int fd = open(part.c_str(), O_WRONLY | O_CREAT | (from ? 0 : O_TRUNC), 0644);
  if (fd < 0) return refuse(409, why(errno));
  const bool ok = lseek(fd, 0, SEEK_END) == (off_t)from && write(fd, s_buf, s_got) == (ssize_t)s_got;
  const int err = errno;
  close(fd);
  if (!ok) return refuse(409, err == ENOSPC ? why(err) : "загрузка сбилась, начните заново");
  if (server.arg("last") == "1") {
    unlink(to.c_str());
    if (rename(part.c_str(), to.c_str())) return refuse(409, why(errno));
    clipSdRefresh();
  }
  JsonDocument d(psramJson());
  d["success"] = true; d["next"] = from + (uint32_t)s_got;
  say(200, d);
}
}  // namespace

const char *sdRoot() { return kRoot; }
bool sdCardIn() { return cardIn(); }
static const char *put(const char *path, const uint8_t *p, size_t n, int how) {
  if (!cardIn()) return "карта не подключена";
  if (!pathOk(path)) return "такое имя не подходит";
  const String to = full(path);
  const int cut = to.lastIndexOf('/');
  for (int d = to.indexOf('/', strlen(kRoot) + 1); d > 0 && d <= cut; d = to.indexOf('/', d + 1)) mkdir(to.substring(0, d).c_str(), 0755);      // every folder on the way
  const int fd = open(to.c_str(), O_WRONLY | O_CREAT | how, 0644);
  if (fd < 0) return why(errno);
  size_t at = 0;
  while (at < n) {
    const ssize_t k = write(fd, p + at, min(kPiece, n - at));
    if (k <= 0) break;
    at += (size_t)k;
    esp_task_wdt_reset();
  }
  const int e = at < n ? errno : 0;
  return close(fd) || at < n ? why(e ? e : EIO) : nullptr;
}
const char *sdFileAppend(const char *path, const uint8_t *p, size_t n) { return put(path, p, n, O_APPEND); }
const char *sdFileReplace(const char *path, const uint8_t *p, size_t n) {
  const String tmp = String(path) + ".new", to = full(path), from = full(tmp);
  if (const char *e = put(tmp.c_str(), p, n, O_TRUNC)) return e;
  unlink(to.c_str());                          // FAT does not rename over a file
  return rename(from.c_str(), to.c_str()) ? why(errno) : nullptr;
}
char *sdFileRead(const char *path, size_t most, size_t &n) {
  n = 0;
  if (!cardIn() || !pathOk(path)) return nullptr;
  struct stat st;
  String at = full(path);
  if (stat(at.c_str(), &st)) { at += ".new"; if (stat(at.c_str(), &st)) return nullptr; }       // the power went between the two steps
  const size_t size = (size_t)st.st_size, want = min(size, most);
  char *p = (char *)heap_caps_malloc(want + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  const int fd = p ? open(at.c_str(), O_RDONLY) : -1;
  if (fd < 0) { heap_caps_free(p); return nullptr; }
  if (size > want) lseek(fd, (off_t)(size - want), SEEK_SET);
  while (n < want) {
    const ssize_t k = read(fd, p + n, min(kPiece, want - n));
    if (k <= 0) break;
    n += (size_t)k;
    esp_task_wdt_reset();
  }
  close(fd);
  p[n] = 0;
  return p;
}
const char *sdFileRemove(const char *path) {
  if (!cardIn()) return "карта не подключена";
  if (!pathOk(path) || !strcmp(path, "/")) return "такое имя не подходит";
  const String at = full(path);
  if (unlink(at.c_str())) return why(errno);
  rmdir(at.substring(0, at.lastIndexOf('/')).c_str());
  return nullptr;
}
void sdFolderMake(const char *path) { if (cardIn() && pathOk(path)) mkdir(full(path).c_str(), 0755); }
void sdFolders(const char *path, int most, const std::function<void(const char *)> &each) {
  if (!cardIn() || !pathOk(path)) return;
  String names;                                // read first: nothing else is opened under an open listing
  if (DIR *d = opendir(full(path).c_str())) {
    while (struct dirent *e = readdir(d)) if (e->d_type == DT_DIR && e->d_name[0] != '.' && most-- > 0) { names += e->d_name; names += '\n'; }
    closedir(d);
  }
  for (int a = 0, b; (b = names.indexOf('\n', a)) >= 0; a = b + 1) { each(names.substring(a, b).c_str()); esp_task_wdt_reset(); }
}
const char *sdFileWrite(const char *path, const uint8_t *p, size_t n) {
  if (!cardIn()) return "карта не подключена";
  if (!pathOk(path)) return "такое имя не подходит";
  const String to = full(path);
  const int cut = to.lastIndexOf('/');
  for (int d = to.indexOf('/', strlen(kRoot) + 1); d > 0 && d <= cut; d = to.indexOf('/', d + 1)) mkdir(to.substring(0, d).c_str(), 0755);      // every folder on the way
  const int fd = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (fd < 0) return why(errno);
  size_t at = 0;
  while (at < n) {
    const ssize_t k = write(fd, p + at, min(kPiece, n - at));
    if (k <= 0) break;
    at += (size_t)k;
    esp_task_wdt_reset();
  }
  const int e = at < n ? errno : 0;
  if (close(fd) || at < n) { unlink(to.c_str()); return why(e ? e : EIO); }
  clipSdRefresh();
  return nullptr;
}

void sdFilesWebBegin() {
  auto page = []() { server.send_P(200, "text/html; charset=utf-8", kSdPage); };
  server.on("/sd", HTTP_GET, page);
  server.on("/api/sd", HTTP_POST, handleOps);
  server.on("/api/sd/file", HTTP_GET, handleGet);
  serverOnUpload(server, "/api/sd/file", pieceDone, pieceChunk);
}
#endif
