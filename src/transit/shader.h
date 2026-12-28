#pragma once
// A transition as a program: a formula for every point, so that a new one needs no new firmware. A few lines like
//     d = r + noise(x, y) * 20; out = mix(old(x, y), new(x, y), step(d, t * 90))
// are compiled into steps and done for a whole row at a time. It cannot loop, wait, or touch anything but the picture.
// The words: src/agent/panel/PANEL.md, chapter 11.10. Plain C++: tools/transit.
#include <stddef.h>
#include <stdint.h>

namespace transit {
class Shader {
 public:
  static const int STEPS = 420, REGS = 160, NAMES = 40, NUMS = 160, GIVEN = 12;
  typedef float Row[128];
  // nullptr, or what is wrong, in Russian, with the line
  // given: names of numbers that come with every frame.
  const char *compile(const char *code, const char (*given)[12] = nullptr, int givens = 0);
  // rows: REGS of them, a workbench any program may use
  void draw(Row *rows, const float *given, const uint8_t *a, const uint8_t *b, const uint8_t *noise, float t, float seconds, float seed, uint8_t *out);
  int steps() const { return n_; }                                     // those done for every point
  int heavy() const { return each_; }

 private:
  // A register is a row of 128 numbers; a colour is three of them. on: what it depends on, 1 the column, 2 the row. What does not
  // depend on the row is worked out once for the picture; what does not depend on the column is one number, not 128.
  struct Step { uint8_t op, to, a, b, c, on, sa, sb, sc; uint16_t num; };
  struct Val { int16_t r; uint8_t wide, on; bool temp; };              // r < 0: an error
  struct Name { char s[12]; Val v; };
  Step st_[STEPS]; float num_[NUMS]; Name name_[NAMES];
  bool used_[REGS]; int16_t of_[NUMS];                                 // where a number of the code already lies
  int low_, high_, n_, nums_, names_, each_, depth_, line_, out_, outStep_;
  const char *p_; const char *err_; char msg_[120];

  void space();
  bool word(char *o, int n);
  bool take(const char *s);
  Val fail(const char *why);
  int room(int wide, int on);
  void drop(const Val &v);
  Val number(float f);
  Val wide(Val v);
  Val emit(int op, Val a, Val b, Val c, int wide, int num = 0);
  Val each3(int op, Val a, Val b, Val c);
  Val choice(); Val logic(); Val compare(); Val sum(); Val product(); Val unary(); Val atom(); Val call(const char *f);
};
}  // namespace transit
