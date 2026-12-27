// The assistant's errands: what to do, and when, or if what. The panel does them by itself; those that ask Claude
// cost money and are counted. No Arduino here: tools/claude_agent/test/tasks_test.cpp.
//
// A task comes from three places and is the same JSON in all: the owner's words (tasks_words.cpp, free), Claude, who
// understood harder ones, and the page /tasks. It says its days and hours in the panel's own time zone.
#pragma once
#include <stdint.h>
#include <time.h>
#include "orc_json.h"
#include "orc_mem.h"

namespace orc {
enum class When : uint8_t { Once, Daily, Every, Monthly, Yearly, Sunrise, Sunset, If, Cron };
enum class Act  : uint8_t { Say, Alarm, Timer, Brief, Climate, Show, Light, Screen, Health, Backup, Api, Ask, Sound, Bright };
// What an If looks at. RainSoon and MinNext are the forecast of the next day; Api is a number of the owner's own source.
enum class What : uint8_t { RoomC, RoomRh, Air, Press, OutC, RainNow, RainSoon, MinNext, Api, COUNT };

struct Step {
    Act      act;
    bool     on;               // Screen: on or off
    uint8_t  value;            // Bright: the day's brightness, 1-100
    uint16_t minutes;          // Show, Light: how long, 0: to stay; Climate: hours
    char     name[40];         // Show: the page; Light: an effect or one of the owner's own; Api: the source
    char     color[8];         // Light
    char     text[640];        // Say, Alarm, Timer: the words; Ask: the errand for Claude; Api: "Доллар {} руб."
};
struct Task {
    enum { STEPS = 4 };
    uint16_t id;
    bool     on, above;
    char     name[64];
    When     when;
    uint8_t  days;             // bit 0 Monday ... bit 6 Sunday
    uint16_t at, to;           // minutes of the day
    uint8_t  sec;              // Once, "in ten minutes": to the second
    uint16_t every;            // minutes
    int16_t  shift;            // minutes from sunrise or sunset
    uint16_t year; uint8_t month, day;
    char     cron[48];         // Cron: five fields as in crontab(5), and what they come to
    uint64_t cmin; uint32_t chour, cdom; uint16_t cmon; uint8_t cdow; bool ceither;
    uint16_t late;             // minutes it may be late and still be done: after a power cut, for one. 0: as usual for its kind
    What     what; float than; char source[24];
    uint16_t hold, again;      // minutes: true for so long; and not oftener than this
    uint8_t  nsteps;
    Step     steps[STEPS];
    // its story
    int64_t  made, last;       // Unix time
    uint32_t runs; float usd;
    // not kept
    int64_t  next, since; bool put_off;
    bool has(Act a) const { for (int i = 0; i < nsteps; i++) if (steps[i].act == a) return true; return false; }
    bool paid() const { return has(Act::Ask); }
    bool wakes() const { return has(Act::Alarm) || has(Act::Timer); }          // the night does not hold these back
    bool seen() const {                                                       // it takes the screen or lights the room
        for (int i = 0; i < nsteps; i++) if (steps[i].act != Act::Health && steps[i].act != Act::Backup && steps[i].act != Act::Bright) return true;
        return false;
    }
};

struct Readings { float v[(int)What::COUNT]; int sunrise, sunset; Readings(); };      // NAN: not known; minutes of the day, -1

struct TaskRunner {
    virtual void run(Task &t, int late_min) = 0;
    virtual float api(const char *source) = 0;                                 // the last number of it, NAN: none
protected:
    ~TaskRunner() {}
};

class Tasks {
public:
    enum { MAX = 40 };
    explicit Tasks(void *(*resize)(void *, size_t)) : resize_(resize) {}
    // Money for Claude by the clock, not by a question typed by hand.
    struct Purse { uint16_t runs_max = 5, runs = 0; float usd_max = 5, usd = 0; int32_t day = 0, month = 0; } purse;

    bool load(MemPool &m, const char *json, size_t n);
    void save(MemPool &m, Buf &out) const;
    int  count() const { return n_; }
    Task *at(int i) { return i >= 0 && i < n_ ? t_ + i : nullptr; }
    Task *find(uint16_t id);
    // id 0: a new one. nullptr: full or no memory.
    Task *put(const Task &t, time_t now);
    bool  remove(uint16_t id);
    // Every few seconds. night: what takes the screen waits for the morning. true: something changed that is to be saved.
    bool  tick(time_t now, const Readings &r, bool night, TaskRunner &go);
    bool  may_pay(time_t now, const char *&why);
    void  paid(uint16_t id, float usd, time_t now);
    void  turn(time_t now);                        // the purse's day and month
    bool  dirty = false;
private:
    void *(*resize_)(void *, size_t);
    Task *t_ = nullptr; int n_ = 0; uint16_t id_ = 0;
};

// The next time after `after`; 0: never. Once: its time, past or not. sun: minutes of today's sunrise or sunset, -1.
time_t task_next(const Task &t, time_t after, int sun);
// "0 9 * * 1-5", "@daily". false: not such a line. Unlike cron: an hour that the summer takes away is made up for, and
// one that comes twice in the autumn counts once.
bool task_cron(const char *line, Task &t);
// err: in the owner's language. The JSON of docs/51, the same for Claude, the page and the file.
bool task_read(MemPool &m, Span json, Task &t, time_t now, const char *&err);
void task_write(const Task &t, Buf &o, bool story);
void task_when(const Task &t, Buf &o);             // "по будням в 07:30"
void task_what(const Task &t, Buf &o);             // "напомнить: «…», показать WEATHER"
const char *what_name(What w);                     // "температура в комнате"

// The owner's words without Claude. screens: a name a line.
enum class Said : uint8_t { NotMine, NewTask, List, Cancel, AskWhen };
struct Phrase { Said said; Task task; int id; bool timers, alarms, all; };     // Cancel: which
void task_phrase(MemPool &m, const char *text, time_t now, const char *screens, Phrase &out);
}  // namespace orc
