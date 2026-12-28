// Host test of src/agent/panel/look_ask.h: when the camera may open.
#include <stdio.h>
#include "look_ask.h"
using namespace nc;
int main() {
  int n = 0, bad = 0;
  const struct { const char *q, *asked; bool go; } T[] = {
    {"Что ты видишь?", "что ты видишь", true}, {"Сфотографируй меня", "сфотографируй меня", true}, {"Глянь, что у меня в руке", "Глянь", true},
    {"Сними ролик на десять секунд", "сними ролик", true}, {"Покажи камеру", "покажи камеру", true}, {"Камера работает? Сними что-нибудь", "Сними что-нибудь", true},
    {"Как я выгляжу?", "как я выгляжу", true}, {"Ещё раз", "еще раз", true}, {"What do you see?", "what do you see", true},
    {"Почему камера не отвечает?", "камера не отвечает", false}, {"Камера сломалась?", "камера", false}, {"камера работает?", "камера работает", false},
    {"Why is the camera broken?", "camera", false}, {"Почему камера не отвечает?", "", false}, {"Почему камера не отвечает?", "сфотографируй", false},
    {"Какая погода?", "что ты видишь", false}, {"Какая погода?", "...", false}, {"Что ты", "что ты видишь", false}, {"", "сними", false},
    {"что что ты видишь", "что ты видишь", true},
    {"Есть ли сейчас кто-нибудь в комнате?", "Есть ли сейчас кто-нибудь в комнате?", false}, {"Есть кто дома?", "есть кто дома", false}, {"Is anybody there?", "is anybody there", false},
    {"Посмотри, есть ли кто в комнате", "посмотри", true}, {"Кто это?", "кто это", true}, {"Что у меня в руке?", "что у меня в руке", true}, {"Покажи, кто дома", "покажи", true}};
  for (const auto &t : T) { n++; const char *w = look_refused(t.q, t.asked); if (!w != t.go) { bad++; printf("FAIL «%s» / «%s»: %s\n", t.q, t.asked, w ? w : "went on"); } }
  printf("look: %d questions, %d wrong\n", n, bad);
  return bad != 0;
}
