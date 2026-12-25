// orc_json.h: чтение JSON без построения дерева. Нужно, чтобы большие блоки
// веб-поиска копировались байт в байт, а не разбирались в памяти целиком.
#pragma once
#include <stddef.h>

namespace orc {

class Buf;

struct Span {
    const char *p; size_t n;
    Span() : p(nullptr), n(0) {}
    Span(const char *a, size_t b) : p(a), n(b) {}
    bool ok() const { return p != nullptr; }
};

bool json_valid(const char *s, size_t n);            // строгая проверка, вложенность до 32
Span json_get(Span obj, const char *key);            // значение поля верхнего уровня, без разбора
bool json_is(Span v, const char *str);               // значение равно строке (без экранирования)
// Дописать в out раскодированную строку JSON. false: это не строка или кончилась память.
bool json_str(Span v, Buf &out);
int  json_int(Span v, int def);

// Перебор полей объекта или элементов массива. Вход уже проверен json_valid.
class JsonIter {
public:
    explicit JsonIter(Span v);
    bool next();
    Span key, val;        // key без кавычек; для массива пуст
private:
    const char *p_, *e_; bool obj_;
};

}  // namespace orc
