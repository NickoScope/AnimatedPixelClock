// orc_nsp.h: кадры 0xDF NSP_ORACLE_AGENT. Один файл для MAIN и H743, без выделения памяти.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NSP_ORACLE_AGENT 0xDF

namespace orc {

enum class Sub : uint8_t { Plan = 1, Begin, Status, Text, End, CancelReq, Voice };
enum { NSP_TEXT_MAX = 200, NSP_FRAME_MAX = 205 };

struct AgentFrame {
    Sub sub; uint16_t id;                 // id заявки; в PLAN это номер вращения
    uint8_t kind, topic, tone, code;
    uint16_t spin, offset, total;
    const char *text; uint8_t n;
};
// Возвращают длину payload.
uint8_t nsp_plan(uint8_t *f, uint16_t spin, uint8_t topic, uint8_t tone, bool automatic);
uint8_t nsp_begin(uint8_t *f, uint16_t id, uint16_t spin, uint8_t kind, uint8_t topic);
uint8_t nsp_status(uint8_t *f, uint16_t id, uint8_t state);
uint8_t nsp_text(uint8_t *f, uint16_t id, uint16_t off, const char *s, uint8_t n);
uint8_t nsp_end(uint8_t *f, uint16_t id, uint8_t code, uint16_t total);
// Свой микрофон: состояние и распознанный вопрос до 200 Б. id это номер нажатия.
uint8_t nsp_voice(uint8_t *f, uint16_t press, uint8_t state, const char *s, size_t n);
uint8_t nsp_cancel(uint8_t *f, uint16_t id);
bool nsp_parse(const uint8_t *f, uint8_t n, AgentFrame &out);

// Приёмник на H743: собирает один ответ, чужие номера отбрасывает.
class AnswerReceiver {
public:
    enum Result : uint8_t { Ignored, Started, Changed, TextAdded, Finished, Broken };
    AnswerReceiver(char *buf, uint16_t cap) : b_(buf), cap_(cap) { reset(); }
    void reset() { on_ = false; id_ = dead_ = 0; n_ = 0; state_ = code_ = 0; want_ = 0; if (cap_) b_[0] = 0; }
    // Ждать ответ на вращение spin; 0 принимает любой (вопрос с телефона).
    void expect(uint16_t spin) { want_ = spin; }
    uint16_t cancel() { uint16_t i = on_ ? id_ : 0; if (i) dead_ = i; on_ = false; return i; }   // номер для кадра CANCEL
    Result feed(const uint8_t *f, uint8_t n);
    uint16_t id() const { return id_; }
    uint16_t size() const { return n_; }
    uint8_t state() const { return state_; }
    uint8_t code() const { return code_; }
    bool active() const { return on_; }
private:
    char *b_; uint16_t cap_; bool on_; uint16_t id_, dead_, n_, want_; uint8_t state_, code_;
};

}  // namespace orc
