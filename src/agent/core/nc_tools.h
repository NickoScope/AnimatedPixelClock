// nc_tools.h: инструменты, которые выполняет сам прибор.
#pragma once
#include "nc_mem.h"
#include "nc_json.h"
#include "nc_types.h"
#include "nc_memory.h"

namespace nc {

struct ToolCtx {
    World &world; Memory &memory; MemPool &pool;
    const AskRequest &req;
    bool web_used;               // в этой заявке уже было чужое содержимое: веб-поиск, связь, инструмент с foreign
    uint32_t budget_ms;
    bool &drawn;                 // сцена этой заявки уже принята
};
// Пишет ответ в out. false: ответ это ошибка (is_error).
typedef bool (*ToolFn)(ToolCtx &, Span in, Buf &out);

// Чем грозит действие. Unset это забытое поле: такой инструмент не работает.
enum class Risk : uint8_t {
    Unset,
    Read,        // только читает или показывает
    Quiet,       // меняет своё, но хозяин об этом не просил: после чужого текста не спрашиваем, а просто не делаем
    Own,         // меняет своё: память, дела, настройки
    House,       // меняет что-то в доме
    Outward,     // уходит наружу: сообщение, публикация
    Money,       // тратит деньги
    Never        // сеть, ключи, обновление, сброс, удаление файлов: запрещено, и настройкой это не снять
};
enum { RISKS = 8 };
enum class Right : uint8_t { Allow, Ask, Deny };

struct ToolDef {
    const char *name, *description, *schema;   // schema: готовый JSON
    uint8_t per_request;                       // сколько раз за заявку
    bool    human_question;                    // только для вопроса человека
    ToolFn  fn;
    bool    draws;                             // нужен экран с временными сценами
    // В поле say Claude сразу пишет и ответ хозяину. Вызов удался: say и есть ответ, второго запроса нет.
    // Поле say прибор описывает в schema сам.
    bool    closes;
    Risk    risk;
    // Если риск зависит от вызова: вернуть его и написать в what, что именно будет сделано, словами для хозяина.
    // Хозяин соглашается на то, что прочёл, поэтому what пишет код по полям вызова: кому, что и сколько, целиком.
    Risk  (*judge)(Span in, Buf &what);
    bool    foreign;                           // приносит чужой текст (письма, страницы, лента)
};
struct ToolSet { const ToolDef *list; int n; };        // сколько угодно; массив живёт не меньше агента
enum { TOOL_RESULT_MAX = 6144, LUA_MAX = 4096, POINTS_MAX = 8000 };

void put_snapshot(const Snapshot &s, Buf &out);   // обстановка одним JSON

}  // namespace nc
