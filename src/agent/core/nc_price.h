// nc_price.h: во что обошёлся вопрос. Цены в долларах за миллион токенов, со страницы Anthropic о кэше, 28.12.2026:
// https://platform.claude.com/docs/en/build-with-claude/prompt-caching (запись в кэш на 5 минут).
#pragma once
#include <stdint.h>
#include <string.h>

namespace nc {

struct Price { const char *model; float in, write, read, out; };      // model: начало имени

inline const Price &price_of(const char *model) {
    static const Price P[] = {
        { "claude-haiku-5-5",  0.10f, 0.125f, 0.01f, 0.50f },
        { "claude-haiku-4-5",  1.00f, 1.25f,  0.10f, 5.00f },
        { "claude-sonnet-5-6", 2.00f, 2.50f,  0.10f, 10.0f },
        { "claude-sonnet-5-5", 2.00f, 2.50f,  0.10f, 10.0f },
        { "claude-sonnet-5",   2.00f, 2.50f,  0.20f, 10.0f },
        { "claude-opus-5-6",   4.00f, 5.00f,  0.20f, 20.0f },
        { "claude-opus-5-5",   4.00f, 5.00f,  0.20f, 20.0f },
        { "claude-opus-5",     5.00f, 6.25f,  0.50f, 25.0f },
        { "claude-fable-5-2",  8.00f, 10.0f,  0.20f, 40.0f },
        { "",                  10.0f, 12.5f,  1.00f, 50.0f },         // незнакомая модель: лучше завысить, чем занизить
    };
    const int n = (int)(sizeof P / sizeof P[0]);
    for (int i = 0; i < n; i++) if (!strncmp(model, P[i].model, strlen(P[i].model))) return P[i];
    return P[n - 1];
}

// Миллионные доли доллара. in: весь вход, вместе с записанным в кэш и прочитанным из него. Веб-поиск: цент за штуку.
inline uint32_t cost_micro_usd(const char *model, uint32_t in, uint32_t write, uint32_t read, uint32_t out, uint32_t searches) {
    Price p = price_of(model);
    if (!strncmp(model, "claude-haiku-5-5", 16) && in > 100000) { p.in *= 5; p.write *= 5; p.read *= 5; p.out *= 5; }     // длинный запрос дороже
    const uint32_t cached = write + read, plain = in > cached ? in - cached : 0;
    return (uint32_t)((float)plain * p.in + (float)write * p.write + (float)read * p.read + (float)out * p.out + 0.5f) + searches * 10000u;
}

}  // namespace nc
