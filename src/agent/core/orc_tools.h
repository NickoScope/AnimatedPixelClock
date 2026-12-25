// orc_tools.h: инструменты, которые выполняет сам прибор.
#pragma once
#include "orc_mem.h"
#include "orc_json.h"
#include "orc_types.h"
#include "orc_memory.h"

namespace orc {

struct ToolCtx {
    World &world; Memory &memory; MemPool &pool;
    const AskRequest &req;
    bool web_used;               // в этой заявке уже был веб-поиск
    uint32_t budget_ms;
    bool &drawn;                 // сцена этой заявки уже принята
};
// Пишет ответ в out. false: ответ это ошибка (is_error).
typedef bool (*ToolFn)(ToolCtx &, Span in, Buf &out);

struct ToolDef {
    const char *name, *description, *schema;   // schema: готовый JSON
    uint8_t per_request;                       // сколько раз за заявку
    bool    human_question;                    // только для вопроса человека
    ToolFn  fn;
    bool    draws;                             // нужен H743 с временными сценами
};
enum { TOOL_RESULT_MAX = 6144, LUA_MAX = 4096, POINTS_MAX = 8000 };
extern const ToolDef TOOLS[];
extern const int TOOLS_N;

void put_snapshot(const Snapshot &s, Buf &out);   // обстановка одним JSON

}  // namespace orc
