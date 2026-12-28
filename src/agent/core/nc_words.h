// nc_words.h: слова без окончаний, чтобы находить записи по вопросу. Русский и английский, без словарей и без сервера.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace nc {

enum { STEM = 5, STEMS = 24 };
struct Stem { uint32_t c[STEM]; uint8_t n; };                  // начало слова строчными, ё как е

bool next_word(const char *&s, const char *e, Stem &w);        // false: слов больше нет
bool stem_is(const Stem &a, const char *word);                 // то же начало, что у слова word
int  stems_of(const char *question, Stem *w);                  // до STEMS разных слов, без «что», «как» и подобных
int  words_score(const char *p, size_t n, const Stem *w, int nw);   // сколько из них есть в тексте

}  // namespace nc
