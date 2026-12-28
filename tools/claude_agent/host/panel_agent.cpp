// panel_agent: Оракул панели на компьютере. Ядро то же, что пойдёт в прошивку, сеть делает curl.
// Начато из oracle_core/cli/oracle_cli.cpp v0.4; другие здесь World (живые данные) и показ ответа.
//   ./ask.sh "Что летит надо мной?"     один вопрос; ./ask.sh без вопроса: разговор
// Панель только читается: один GET /api/yachtradar. Ничего на неё не отправляется.
#if __has_include("lights.h")
#include "lights.h"
#endif
#include "nc_agent.h"
#include "nc_queue.h"
#include "panel_config.h"
#include "live_data.h"
#include "panel_card.h"
#include "panel_photo.h"
#include "panel_device.h"
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
using namespace nc;

struct PcClock : Clock {
    uint32_t now_ms() override { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000ull + t.tv_nsec / 1000000); }
    void sleep_ms(uint32_t ms) override { usleep(ms * 1000); }
    uint32_t local_day() override { time_t n = time(nullptr); tm t; localtime_r(&n, &t); return (uint32_t)(t.tm_year * 366 + t.tm_yday + 1); }
    uint32_t epoch() override { return (uint32_t)time(nullptr); }
};
struct PcStore : Store {
    PcStore() { mkdir("agent_data", 0700); }
    int load(const char *n, char *p, size_t cap) override { FILE *f = fopen((std::string("agent_data/") + n).c_str(), "rb"); if (!f) return -1; size_t k = fread(p, 1, cap, f); bool all = fgetc(f) == EOF; fclose(f); return all ? (int)k : -1; }
    bool save(const char *n, const char *p, size_t k) override { std::string a = std::string("agent_data/") + n, t = a + ".tmp"; FILE *f = fopen(t.c_str(), "wb"); if (!f) return false; bool okk = fwrite(p, 1, k, f) == k; okk = !fclose(f) && okk; return okk && !rename(t.c_str(), a.c_str()); }
};
struct NoLock : Lock { void lock() override {} void unlock() override {} };

// Копит запрос ядра, отдаёт его curl, а ответ возвращает ядру в сыром виде вместе с HTTP и chunked.
struct CurlNet : Transport {
    std::string tx, url; int fd = -1; pid_t pid = 0; char tmp[64] = ""; bool sent = false;
    bool online() override { return true; }
    bool open(const char *host, uint16_t, uint32_t) override { const char *b = getenv("AGENT_BASE_URL"); url = b ? b : std::string("https://") + host; tx.clear(); sent = false; return true; }
    bool write(const char *p, size_t n) override { tx.append(p, n); return true; }
    bool start() {
        size_t k = tx.find("\r\n\r\n"); std::string h = tx.substr(0, k + 2), conf = "url = \"" + url + "/v1/messages\"\n";
        size_t i = h.find("\r\n") + 2;
        while (i < h.size()) { size_t e = h.find("\r\n", i); std::string l = h.substr(i, e - i); if (l.compare(0, 5, "Host:") && l.compare(0, 14, "Content-Length") && l.compare(0, 10, "Connection")) conf += "header = \"" + l + "\"\n"; i = e + 2; }
        strcpy(tmp, "/tmp/panelagentXXXXXX"); int t = mkstemp(tmp); if (t < 0) return false;
        bool okk = ::write(t, tx.data() + k + 4, tx.size() - k - 4) == (ssize_t)(tx.size() - k - 4); ::close(t);
        conf += "header = \"Expect:\"\ndata-binary = \"@" + std::string(tmp) + "\"\n";
        int in[2], out[2]; if (!okk || pipe(in) || pipe(out)) return false;
        pid = fork();
        if (!pid) { dup2(in[0], 0); dup2(out[1], 1); ::close(in[0]); ::close(in[1]); ::close(out[0]); ::close(out[1]); execlp("curl", "curl", "-sS", "-N", "--http1.1", "--raw", "-i", "-X", "POST", "-K", "-", (char *)nullptr); _exit(127); }
        ::close(in[0]); ::close(out[1]); fd = out[0];
        okk = ::write(in[1], conf.data(), conf.size()) == (ssize_t)conf.size(); ::close(in[1]);
        return okk;
    }
    int read(char *p, size_t cap, uint32_t to) override {
        if (!sent) { sent = true; if (!start()) return -1; }
        pollfd f = { fd, POLLIN, 0 }; int r = poll(&f, 1, (int)to);
        if (r <= 0) return r;
        ssize_t k = ::read(fd, p, cap); return k > 0 ? (int)k : -1;
    }
    void close() override { if (pid > 0) { kill(pid, SIGTERM); waitpid(pid, nullptr, 0); pid = 0; } if (fd >= 0) { ::close(fd); fd = -1; } if (tmp[0]) { unlink(tmp); tmp[0] = 0; } }
};
// ---- живые данные ----
// Место: центр Канн с точностью до сотых градуса, это город, а не дом. Меняется AGENT_PLACE, AGENT_LAT, AGENT_LON.
static double g_lat = 43.55, g_lon = 7.02;
static std::string g_place = "Канны", g_dir;
static std::string run(const std::vector<std::string> &a, int *rc = nullptr) {
    int out[2]; std::string r; if (pipe(out)) return r;
    pid_t p = fork();
    if (!p) { dup2(out[1], 1); ::close(out[0]); ::close(out[1]); std::vector<char *> v; for (auto &x : a) v.push_back((char *)x.c_str()); v.push_back(nullptr); execvp(v[0], v.data()); _exit(127); }
    ::close(out[1]); char b[4096]; ssize_t k; while ((k = ::read(out[0], b, sizeof b)) > 0) r.append(b, (size_t)k); ::close(out[0]);
    int st = 0; waitpid(p, &st, 0); if (rc) *rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1; return r;
}
static std::string get(const std::string &url, uint32_t budget_ms) {
    uint32_t s = budget_ms / 1000; if (s > 10) s = 10; if (!s) return "";
    std::string r = run({ "/usr/bin/curl", "-sS", "-f", "-m", std::to_string(s), "--max-filesize", "400000", url });
    return json_valid(r.data(), r.size()) ? r : "";
}
struct LiveWorld : World {
    std::string q() { char t[80]; snprintf(t, sizeof t, "latitude=%.2f&longitude=%.2f", g_lat, g_lon); return t; }
    std::string shown;                         // путь к последней принятой сцене
    void snapshot(Snapshot &s) override {
        time_t n = time(nullptr); tm t; localtime_r(&n, &t); s.year = t.tm_year + 1900; s.month = t.tm_mon + 1; s.day = t.tm_mday; s.hour = t.tm_hour; s.minute = t.tm_min; s.weekday = t.tm_wday;
        snprintf(s.place, sizeof s.place, "%s", g_place.c_str());
        std::string j = get("https://api.open-meteo.com/v1/forecast?" + q() + "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,precipitation&wind_speed_unit=ms", 6000);
        Span c = json_get(Span(j.data(), j.size()), "current"); if (j.empty() || !c.ok()) return;
        s.temp_c = span_num(json_get(c, "temperature_2m")); s.feels_c = span_num(json_get(c, "apparent_temperature")); s.wind_ms = span_num(json_get(c, "wind_speed_10m")); s.rain_mm = span_num(json_get(c, "precipitation"));
        float w = span_num(json_get(c, "weather_code")); if (!isnan(w)) strcpy(s.sky, sky_text((int)w));
    }
    int aircraft(Aircraft *a, int cap, uint32_t &age, uint32_t ms) override {
        char u[160]; sky_path(u, sizeof u, g_lat, g_lon); std::string j = get(std::string("https://" LIVE_SKY_HOST) + u, ms);
        return j.empty() ? -1 : read_aircraft(Span(j.data(), j.size()), g_lat, g_lon, (uint32_t)time(nullptr), a, cap, age);
    }
    // Суда даёт сама панель, и только пока на ней открыт радар яхт.
    int ships(Ship *s, int cap, uint32_t &age, uint32_t ms) override {
        const char *h = getenv("AGENT_PANEL"); std::string host = h ? h : "NickoScopeMatrix-64x128-01.local";
        std::string j = get("http://" + host + "/api/yachtradar", ms); if (j.empty()) return -1;
        Span o(j.data(), j.size()); float g = span_num(json_get(o, "age")); if (isnan(g)) return -1;
        age = (uint32_t)g; int n = 0; Span l = json_get(o, "vessels"); if (!l.ok() || l.p[0] != '[') return -1;
        JsonIter it(l); while (n < cap && it.next()) { Ship &x = s[n++]; memset(&x, 0, sizeof x); span_text(json_get(it.val, "name"), x.name, sizeof x.name); x.dist_km = span_num(json_get(it.val, "km")); x.bearing_deg = NAN; x.speed_kn = span_num(json_get(it.val, "sog")); x.length_m = span_num(json_get(it.val, "len")); }
        return n;
    }
    int air(Air &a, uint32_t &age, uint32_t ms) override {
        char u[200]; air_path(u, sizeof u, g_lat, g_lon); std::string j = get(std::string("https://" LIVE_AIR_HOST) + u, ms);
        return j.empty() ? -1 : read_air(Span(j.data(), j.size()), (uint32_t)time(nullptr), a, age);
    }
    bool can_draw() override { return !getenv("AGENT_NO_DRAW"); }
    int draw(uint16_t id, const char *lua, size_t n, uint32_t, char *err, size_t cap, uint32_t) override {
        std::string f = "agent_data/scene_" + std::to_string(id), r; FILE *o = fopen((f + ".lua").c_str(), "wb"); if (!o) return -1; bool ok = fwrite(lua, 1, n, o) == n; ok = !fclose(o) && ok; if (!ok) return -1;
        r = run({ "python3", g_dir + "/scene_try.py", f + ".lua", f + ".png" });
        while (!r.empty() && r.back() == '\n') r.pop_back();
        if (!r.compare(0, 3, "OK ")) { int k = atoi(r.c_str() + 3); if (k) { shown = f + ".png"; fprintf(stderr, "  [сцена принята: %s]\n", shown.c_str()); } return k; }
        r = r.size() > 4 ? r.substr(4) : "проверка сцены не запустилась"; r.resize(utf8_cut(r.data(), r.size(), cap - 1)); strcpy(err, r.c_str()); fprintf(stderr, "  [сцена отклонена: %s]\n", err); return -1;
    }
};
// Ответ карточкой, как его показала бы панель.
static void card(uint16_t id, const std::string &text) {
    FILE *f = fopen((g_dir + "/../../../src/agent/panel/card.lua").c_str(), "rb"); if (!f) return; std::string t; char b[1024]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) t.append(b, k); fclose(f);
    std::string s = "\""; for (char c : text) { if (c == '"' || c == '\\') s += '\\'; s += c == '\n' ? ' ' : c; } s += '"';
    size_t p = t.find("@TEXT@"); if (p == std::string::npos) return; t.replace(p, 6, s);
    std::string n = "agent_data/card_" + std::to_string(id); f = fopen((n + ".lua").c_str(), "wb"); if (!f) return; fwrite(t.data(), 1, t.size(), f); fclose(f);
    int rc; run({ "python3", g_dir + "/scene_try.py", n + ".lua", n + ".png" }, &rc); if (!rc) fprintf(stderr, "  [карточка: %s.png]\n", n.c_str());
}
struct Term : Sink {
    void on_state(uint16_t, State s, const char *t) override { if (s == State::Tool) fprintf(stderr, "  [смотрю: %s]\n", t); else if (s == State::Thinking) fprintf(stderr, "  [думаю]\n"); else if (s == State::WebSearch) fprintf(stderr, "  [ищу в сети]\n"); }
    void on_text(uint16_t id, const char *t, size_t) override { printf("\n%s\n\n", t); fflush(stdout); card(id, t); }
    void on_end(uint16_t, const Outcome &o, size_t) override { fprintf(stderr, "  код %d, запросов %d, инструментов %d, поисков %u, токенов %u (в кэш %u, из кэша %u) + %u, $%.4f, %.1f с %s%s\n", (int)o.code, o.calls, o.tools, o.searches, o.in_tokens, o.cache_write, o.cache_read, o.out_tokens, o.micro_usd / 1e6, o.elapsed_ms / 1000.0, o.asks ? "СПРАШИВАЕТ " : "", o.detail); }
};
// The card of this computer is a folder.
struct DirCard : Card {
    bool list(Buf &o, uint32_t) override { std::string r = run({ "sh", "-c", "mkdir -p agent_data/card; ls agent_data/card | tr '\\n' ' '" }); o.put("папки: "); o.put(r.empty() ? "нет" : r.c_str()); o.put("; свободно МБ: 29808 из 29808"); return true; }
    bool make(const char *p, Buf &o, uint32_t) override { std::string d = std::string("agent_data/card/") + p; run({ "mkdir", "-p", d }); o.put("папка создана: "); o.put(p); return true; }
};
// Photographs here are only words: what the real library finds.
struct WebPhotos : Photos {
    bool show(const char *q, int pick, Buf &o, uint32_t) override { int rc = 0; std::string r = run({ "python3", g_dir + "/photo_find.py", q, std::to_string(pick) }, &rc); o.put(r.c_str()); return !rc; }
};
// The panel's devices here are what AGENT_DEVICES says, a JSON object; they can be read and not used.
struct ToldDevices : Device {
    void glow(Span in, Buf &o) override {
        fprintf(stderr, "  [свет корпуса: %.*s]\n", (int)in.n, in.p);
#if __has_include("lights.h")
        static lightcode::Program p; MemPool pool(RawHeap{malloc, realloc, free}, 65536); Buf code(pool); json_str(json_get(in, "code"), code);
        if (code.size() && !p.compile(code.c_str())) { fprintf(stderr, "  [%s]\n", p.error()); o.put("свет: ошибка: "); o.put(p.error()); return; }
#endif
        o.put("свет корпуса к ответу готов");
    }
    void brief(Buf &o) override { o.put(getenv("AGENT_DEVICES")); }
    bool act(const char *a, Span in, Buf &o, uint32_t, int &, bool &) override { if (!strcmp(a, "sensors")) { o.put(getenv("AGENT_DEVICES")); return true; } 
#if __has_include("lights.h")
        // An effect for the strip is compiled and run here, and drawn by tools/link/lights_preview.py's way.
        if (!strcmp(a, "light_make")) {
            static lightcode::Program p; MemPool pool(RawHeap{malloc, realloc, free}, 65536); Buf code(pool), name(pool);
            json_str(json_get(in, "code"), code); json_str(json_get(in, "name"), name);
            fprintf(stderr, "  [лента «%s»]\n%s\n", name.c_str(), code.c_str());
            if (!p.compile(code.c_str())) { o.put("ошибка: "); o.put(p.error()); fprintf(stderr, "  [%s]\n", p.error()); return false; }
            FILE *f = fopen("agent_data/strip.raw", "wb"); static lights::Memory m; lnk::Light L = {lights::OWN, 0, 0, 0, 0, 0, 0, 100, 50, 15, 0}; uint8_t out[45]; float b[32];
            for (int t = 0; t < 12000; t += 40) { for (int i = 0; i < 32; i++) b[i] = i < 6 ? (t % 480 < 120 ? 0.9f : 0.2f) : 0.3f + 0.3f * sinf(t / 300.0f + i);
                lights::frame(m, L, t, t >= 6000 ? b : nullptr, out, &p); if (f) fwrite(out, 1, 45, f); }
            if (f) fclose(f);
            o.put("лента: свой эффект. Сохранён. Проба прошла"); return true;
        }
#endif
        o.put("на компьютере этого устройства нет"); return false; }
};
int main(int ac, char **av) {
    signal(SIGPIPE, SIG_IGN);
    g_dir = av[0]; g_dir = g_dir.find('/') == std::string::npos ? "." : g_dir.substr(0, g_dir.rfind('/'));
    if (getenv("AGENT_PLACE")) g_place = getenv("AGENT_PLACE");
    if (getenv("AGENT_LAT")) g_lat = atof(getenv("AGENT_LAT"));
    if (getenv("AGENT_LON")) g_lon = atof(getenv("AGENT_LON"));
    RawHeap h = { malloc, realloc, free }; static MemPool pool(h, 1200 * 1024); NoLock l; PcStore st; PcClock ck; static Memory mem(l, st); QuotaLimits ql = panel_limits();
    Quota qu(l, st, ck, ql); static AskQueue q(l, 1); CurlNet net; LiveWorld w; Term out; Config c; panel_config(c);
    const char *k = getenv("ANTHROPIC_API_KEY"); if (k && strlen(k) < sizeof c.api_key) strcpy(c.api_key, k);
    const char *m = getenv("AGENT_MODEL"); if (m && strlen(m) < sizeof c.model) strcpy(c.model, m);
    const char *e = getenv("AGENT_EFFORT"); if (e && strlen(e) < sizeof c.effort) strcpy(c.effort, e);
    static DirCard card; g_card = &card; static WebPhotos photos; g_photos = &photos;
    static ToldDevices told; if (getenv("AGENT_DEVICES")) g_device = &told;
    mem.load(pool); qu.load();
    Agent::Deps d = { pool, net, ck, q, w, mem, qu, out, panel_tools() }; Agent a(d, c); static AskRequest r;
    memset(&r, 0, sizeof r); r.sinks = SINK_WEB | SINK_SCREEN; r.session = 1; Outcome o; memset(&o, 0, sizeof o);
    {
        r.source = AskSource::Web; r.kind = AskKind::Question; char line[1025]; int i = 1;
        for (;;) {
            if (ac > 1) { if (i >= ac) break; snprintf(line, sizeof line, "%s", av[i++]); }
            else { fprintf(stderr, "Вопрос: "); if (!fgets(line, sizeof line, stdin)) break; line[strcspn(line, "\n")] = 0; if (!line[0]) break; }
            line[utf8_cut(line, strlen(line), 1024)] = 0; strcpy(r.text, line);
            if (!q.submit(r) || !q.next(r)) { fprintf(stderr, "вопрос пуст\n"); continue; }
            o = a.run(r); q.finish();
        }
    }
    qu.tick(true); fprintf(stderr, "  пик памяти агента %zu КБ\n", pool.peak() / 1024);
    return o.code == Code::Ok ? 0 : 1;
}
