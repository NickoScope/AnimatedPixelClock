// nc_types.h: заявка, итог и то, что ядру даёт прошивка.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace nc {

enum class AskSource : uint8_t { Drum, Web, Ha, Alice, Mic, Event };
enum class AskKind   : uint8_t { Topic, Question };
enum SinkBits : uint8_t { SINK_SCREEN = 1, SINK_WEB = 2, SINK_MQTT = 4, SINK_VOICE = 8 };

struct AskRequest {
    uint16_t  id;            // выдаёт очередь, 0 не используется
    AskSource source;
    AskKind   kind;
    uint8_t   topic, tone;
    uint8_t   sinks;
    bool      automatic;     // автоцикл барабана: отдельный суточный предел
    uint16_t  spin;          // номер вращения от H743, чтобы связать PLAN и BEGIN
    uint32_t  session;       // разговор, 0 без продолжения
    uint32_t  created_ms;
    char      text[1025];
    char      ext_id[25];    // номер вопроса у HA или Алисы, возвращается в ответе
    char      reply_to[25];  // колонка или комната, где ждут ответ
    bool      unattended;    // задан по расписанию: инструменты как у вопроса хозяина, но спросить разрешения не у кого
};

// 0..9 совпадают с ORACLE_STATUS_* из oraculum_nsp.h
enum class Code : uint8_t {
    Ok = 0, Timeout = 1, NoNetwork = 2, NoKey = 3, Http = 4, Parse = 5, LowMemory = 6,
    DailyCap = 7, Cancelled = 8, Saved = 9,
    BadKey = 10, NoCredit = 11, Refused = 12, Overloaded = 13, BadRequest = 14, TooLong = 15, NoModel = 16,
    BadCert = 17
};
const char *code_text(Code c);   // общая фраза для экрана и страницы; прибор может дать свою: World::phrase

enum class State : uint8_t { Accepted = 1, Thinking, Tool, WebSearch, Answer };

struct Outcome {
    Code     code;
    uint32_t in_tokens, out_tokens, searches, elapsed_ms;
    uint32_t cache_write, cache_read;    // сколько из in_tokens записано в кэш и прочитано из него
    uint32_t micro_usd;                  // цена заявки, миллионные доли доллара
    uint8_t  calls, retries, tools;
    bool     asks;           // ответ это вопрос прибора «сделать или нет»: странице стоит показать две кнопки
    char     detail[160];    // сообщение сервера об ошибке, для журнала
};

// Выходы: экран, страница, MQTT. Вызываются из задачи агента.
struct Sink {
    virtual ~Sink() {}
    virtual void on_begin(const AskRequest &) {}
    virtual void on_state(uint16_t id, State s, const char *tool) { (void)id; (void)s; (void)tool; }
    // Готовый текст целиком: ответ, сохранённый ответ или фраза об ошибке. При отмене не вызывается.
    virtual void on_text(uint16_t id, const char *text, size_t n) { (void)id; (void)text; (void)n; }
    virtual void on_end(uint16_t id, const Outcome &o, size_t text_len) { (void)id; (void)o; (void)text_len; }
};

struct Clock {
    virtual ~Clock() {}
    virtual uint32_t now_ms() = 0;
    virtual void sleep_ms(uint32_t ms) = 0;
    // Номер местных суток; 0, если время ещё не синхронизировано.
    virtual uint32_t local_day() = 0;
    // Секунды с 1970 года; 0, если неизвестно. Нужны, чтобы разговор пережил перезапуск.
    virtual uint32_t epoch() { return 0; }
};

// Соединение TLS. open и write ограничены по времени внутри, read ждёт не дольше timeout_ms.
struct Transport {
    virtual ~Transport() {}
    virtual bool online() = 0;                                               // Wi-Fi и интернет есть
    virtual bool open(const char *host, uint16_t port, uint32_t timeout_ms) = 0;
    virtual bool rejected() { return false; }                                // open не удалось, потому что сертификат чужой: повторять незачем
    virtual bool write(const char *p, size_t n) = 0;
    virtual int  read(char *p, size_t cap, uint32_t timeout_ms) = 0;         // >0 байты, 0 ждём, <0 закрыто
    virtual void close() = 0;
};

struct Store {                    // LittleFS; запись обязана быть атомарной (временный файл + rename)
    virtual ~Store() {}
    virtual int  load(const char *name, char *p, size_t cap) = 0;            // длина или -1
    virtual bool save(const char *name, const char *p, size_t n) = 0;
};

struct Lock { virtual ~Lock() {} virtual void lock() = 0; virtual void unlock() = 0; };
struct Guard { explicit Guard(Lock &l) : l_(l) { l_.lock(); } ~Guard() { l_.unlock(); } Lock &l_; };

struct Cancel { virtual ~Cancel() {} virtual bool cancelled(uint16_t id) = 0; };

// ---- обстановка: чего нет, то NAN, -1 или пустая строка ----
struct Snapshot {
    int  year, month, day, hour, minute, weekday;     // weekday 0 = воскресенье; year 0 = времени нет
    char place[48];
    float temp_c, feels_c, wind_ms, rain_mm; char sky[48];
    float room_c, room_rh; int room_iaq;
    bool playing; char track[96], artist[96];
};
struct Aircraft { char callsign[12], country[24]; float dist_km, bearing_deg, alt_m, speed_kmh, track_deg; };
struct Ship     { char name[32], type[24]; float dist_km, bearing_deg, speed_kn, length_m; };
struct Air      { int aqi; float pm25, pm10, no2, o3; };

// Возврат: число записей или -1, если свежих данных нет. budget_ms: сколько можно ждать сеть.
// К этому моменту соединение с Claude закрыто, TLS свободен.
struct World {
    virtual ~World() {}
    virtual void snapshot(Snapshot &) = 0;
    // Свои слова прибора об ошибке, или nullptr: тогда code_text. Где задают ключ и как зовут агента, знает только он.
    virtual const char *phrase(Code) { return nullptr; }
    // В этой заявке прибор уже прочёл чужой текст сам: через коннектор, который ядро не видит, или свой источник.
    virtual bool foreign() { return false; }
    virtual int  aircraft(Aircraft *, int cap, uint32_t &age_s, uint32_t budget_ms) = 0;
    virtual int  ships(Ship *, int cap, uint32_t &age_s, uint32_t budget_ms) = 0;
    virtual int  air(Air &, uint32_t &age_s, uint32_t budget_ms) = 0;
    // Сцена Lua для H743. can_draw: плата на связи и умеет временные сцены.
    // draw передаёт полный текст сцены, ждёт пробного прогона на H743 и возвращает
    // число точек кадра или -1 с сообщением движка в err. Во флэш сцена не пишется.
    virtual bool can_draw() { return false; }
    virtual int  draw(uint16_t id, const char *lua, size_t n, uint32_t period_ms, char *err, size_t cap, uint32_t budget_ms)
    { (void)id; (void)lua; (void)n; (void)period_ms; (void)budget_ms; if (cap) err[0] = 0; return -1; }
};

}  // namespace nc
