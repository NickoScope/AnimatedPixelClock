#include "voice_in.h"
#if defined(VOICE_IN_ENABLED)
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <memory>
#include <new>
#include "../audio/phrase.h"
#include "radio_proto.h"
#include "sound.h"
#include "../agent/agent.h"
#include "../agent/links.h"
#include "../debug/dbg_log.h"
#include "../link/sense.h"
#include "../net/tls_client.h"
#include "../util/psram_json.h"

namespace {
enum State : uint8_t { REST, HEARING, READING, DONE, FAILED };
State s_state = REST;
String s_text, s_why;                      // loop()'s
struct Job { uint8_t *wav; uint32_t n; String url, header, secret; char text[600]; char why[96]; std::atomic<bool> over{false}; } *J = nullptr;
uint32_t s_sinceMs = 0;
uint16_t s_id = 0;                         // the question in the agent's queue

void fail(const char *w) { s_state = FAILED; s_why = w; s_sinceMs = millis(); soundHush(false); agentHeard(nullptr, w); }

void askTask(void *) {
  {
    ns32_radio::Url u;
    std::unique_ptr<WiFiClient> c;
    strcpy(J->why, "распознаватель не отвечает");
    if (ns32_radio::parse_url(J->url.c_str(), u)) {
      if (u.tls) { TlsClient *t = new (std::nothrow) TlsClient; if (t) { t->setCACertBundle(linksRoots()); t->setHandshakeTimeout(15); } c.reset(t); }
      else c.reset(new (std::nothrow) WiFiClient);
    }
    if (c && c->connect(u.host.c_str(), u.port, 8000)) {
      static const char kB[] = "panelpanelpanel";
      String head = String("--") + kB + "\r\nContent-Disposition: form-data; name=\"response_format\"\r\n\r\njson\r\n--" + kB +
                    "\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\nru\r\n--" + kB + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\nwhisper-1\r\n--" + kB +
                    "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"q.wav\"\r\nContent-Type: audio/wav\r\n\r\n";
      const String tail = String("\r\n--") + kB + "--\r\n";
      String r = String("POST ") + u.path.c_str() + " HTTP/1.0\r\nHost: " + u.host.c_str() + "\r\nContent-Type: multipart/form-data; boundary=" + kB +
                 "\r\nContent-Length: " + (head.length() + J->n + tail.length()) + "\r\nConnection: close\r\n";
      if (J->header.length() && J->secret.length()) r += J->header + ": " + J->secret + "\r\n";
      c->print(r + "\r\n" + head);
      for (uint32_t at = 0; at < J->n && c->connected();) { const size_t k = c->write(J->wav + at, J->n - at > 2048 ? 2048 : J->n - at); if (!k) break; at += k; }
      c->print(tail);
      char *a = (char *)heap_caps_malloc(8193, MALLOC_CAP_SPIRAM);
      size_t n = 0;
      for (const uint32_t t0 = millis(); a && n < 8192 && millis() - t0 < 45000;) {
        if (c->available()) { const int k = c->read((uint8_t *)a + n, 8192 - n); if (k > 0) n += k; }
        else if (!c->connected()) break;
        else vTaskDelay(pdMS_TO_TICKS(10));
      }
      if (a) {
        a[n] = 0;
        ns32_radio::Head h;
        const size_t body = ns32_radio::parse_head(a, n, h);
        JsonDocument d(psramJson());
        if (body && h.code == 200 && !deserializeJson(d, (const char *)a + body)) {
          const char *t = d["text"] | "";
          while (*t == ' ' || *t == '\n') t++;
          strlcpy(J->text, t, sizeof J->text);
          J->why[0] = 0;
        } else if (body) snprintf(J->why, sizeof J->why, "распознаватель ответил %d", h.code);
        heap_caps_free(a);
      }
    }
  }
  J->over = true;
  vTaskDelete(nullptr);
}

// What a recogniser says of silence.
bool invented(const char *t) {
  for (const char *k : {"Продолжение следует", "Субтитры", "Спасибо за просмотр", "Редактор субтитров"}) if (!strncmp(t, k, strlen(k))) return true;
  return false;
}
}  // namespace

bool voiceInStart(String &why) {
  if (s_state == HEARING || s_state == READING) { why = "уже слушаю"; return false; }
  String url, header, secret;
  if (!soundHearing(url, header, secret)) { why = "распознавание речи не настроено: адрес на странице /sound"; return false; }
  const char *w = "";
  if (!senseSay(12, w)) { why = w; return false; }
  soundHush(true);
  s_state = HEARING; s_id = 0; s_text = ""; s_why = ""; s_sinceMs = millis();
  agentHeard("Слушаю…", nullptr);
  return true;
}
void voiceInStop() { if (s_state == HEARING) { s_state = REST; soundHush(false); agentHeard("", nullptr); } }   // what still comes is not read

void voiceInLoop() {
  if (s_state == HEARING) {
    const int step = senseSayStep();
    if (step < 0) return fail("запись не дошла");
    if (!step) return;
    uint8_t *p = nullptr; uint32_t n = 0;
    if (!senseSayTake(p, n) || n < 44) return fail("запись не дошла");
    Phrase ph;
    for (uint32_t i = 44; i + 1 < n; i += 2) ph.feed((int16_t)(p[i] | p[i + 1] << 8));
    if (!ph.spoken()) { heap_caps_free(p); return fail("ничего не расслышал"); }
    void *m = heap_caps_calloc(1, sizeof(Job), MALLOC_CAP_SPIRAM);
    if (!m) { heap_caps_free(p); return fail("не хватило памяти"); }
    J = new (m) Job;
    J->wav = p; J->n = n;
    soundHearing(J->url, J->header, J->secret);
    if (xTaskCreatePinnedToCore(askTask, "hear", J->url.startsWith("https") ? 9216 : 5120, nullptr, 2, nullptr, 0) != pdPASS) { heap_caps_free(p); J->~Job(); heap_caps_free(J); J = nullptr; return fail("не хватило памяти"); }
    s_state = READING;
    agentHeard("Разбираю…", nullptr);
  } else if (s_state == READING && J && J->over) {
    s_text = J->text;
    const String why = J->why;
    heap_caps_free(J->wav); J->~Job(); heap_caps_free(J); J = nullptr;
    if (why.length()) return fail(why.c_str());
    if (!s_text.length() || invented(s_text.c_str())) return fail("слов не разобрал");
    s_state = DONE; s_sinceMs = millis();
    soundHush(false);
    s_id = agentAskAloud(s_text.c_str());
  } else if ((s_state == DONE || s_state == FAILED) && millis() - s_sinceMs > 20000) s_state = REST;
}

void voiceInJson(JsonObject o) {
  static const char *const N[] = {"", "hearing", "reading", "done", "failed"};
  o["state"] = N[s_state]; o["text"] = s_text; o["why"] = s_why; o["id"] = s_id;
}
#endif
