// The camera opens only when the owner has asked for it in this very question. On 2026-12-27 "why does the camera not
// answer" was enough for a picture nobody had asked for. The tool's words forbade it; words were not enough.
// No Arduino here: tools/claude_agent/test/look_test.cpp.
#pragma once
#include "words.h"

namespace nc {
// q: the owner's question; asked: the words of it that ask for a picture, as Claude names them. nullptr: go on.
inline const char *look_refused(const char *q, const char *asked) {
    enum { MOST = 160 };
    static const char *const kNone = "камера не включена. Хозяин не просил смотреть или снимать: ответь без снимка. Если просил, повтори его слова дословно в поле asked";
    static const char *const kState = "камера не включена: вопрос о самой камере, а не просьба снять. Её состояние скажет panel sensors; снимок можешь предложить";
    static const char *const kWho = "камера не включена: есть ли кто в комнате, скажут датчики, panel sensors (движение, радар). Ответь по ним и предложи снимок, сам не снимай";
    const char *a = asked, *ae = asked + strlen(asked), *p = q, *pe = q + strlen(q);
    Word first, w;
    if (!next(a, ae, first)) return kNone;
    bool there = false, camera = false, trouble = false, wish = false, is = false, who = false, anyone = false;
    for (int n = 0; n < MOST * 4 && next(p, pe, w); n++) {
        if (!there && w.n == first.n && !memcmp(w.c, first.c, w.n * sizeof w.c[0])) {      // the same words from here on?
            const char *x = a, *y = p;
            Word u, v;
            there = true;
            while (there && next(x, ae, u)) there = next(y, pe, v) && u.n == v.n && !memcmp(u.c, v.c, u.n * sizeof u.c[0]);
        }
        camera  = camera  || in(w, "камер* шлейф* camera");
        trouble = trouble || in(w, "почему отвеча* работает работала сломал* включается включилась запускается запустилась исправн* завис* висит порядке why broken work working");
        is = is || in(w, "есть is there"); who = who || in(w, "кто кого who"); anyone = anyone || in(w, "нибудь присутств* людей anybody anyone somebody someone");
        wish    = wish    || in(w, "сфот* сним* снять снимо* снимк* фото* посмотр* взгля* глян* покаж* видишь видно кадр* ролик* видео съемк* запиши photo picture look see show film");
    }
    if (!there) return kNone;
    if (!wish && (anyone || (is && who))) return kWho;
    return camera && trouble && !wish ? kState : nullptr;
}
}  // namespace nc
