#pragma once
// The panel's own signals: this project's, written as notes (lib/ns32_synth/src/mml.h). Names are what the agent and a script use.
struct SoundSignal { const char *name, *title, *notes; };
static const SoundSignal kSignals[] = {
  {"ding",     "Звоночек",             "t140 @10 o6 l8 v118 e4"},
  {"message",  "Сообщение",            "t150 @12 o6 l16 v88 c e g8"},
  {"done",     "Готово",               "t140 @12 o5 l16 v90 g >c e g4"},
  {"question", "Вопрос",               "t130 @89 o5 l8 v70 e g+4"},
  {"error",    "Ошибка",               "t110 @81 o3 l8 v112 a+ e4"},
  {"warning",  "Внимание",             "t160 @81 o5 l16 v118 [a r a r]2 r4"},
  {"alarm",    "Будильник",            "t120 @12 o5 l16 v70 [c e g >c< g e]2 v90 [c+ f g+ >c+< g+ f]2 v110 [d f+ a >d< a f+]4"},
  {"timer",    "Время вышло",          "t170 @14 o6 l8 v95 [e e e r]3"},
  {"morning",  "Доброе утро",          "t92 #1 @89 o4 l1 v60 {ceg}{fa>c<} #2 @74 o5 l8 v84 r4 e g a4 g e a >c< a2 #3 @12 o6 l4 v50 r1 g r e"},
  {"evening",  "Вечер",                "t72 #1 @90 o3 l1 v62 {a>ce}<{f>ac} #2 @11 o5 l4 v70 e8 c8 <a2 >c8 <b8 a2"},
  {"welcome",  "Добро пожаловать",     "t120 #1 @11 o5 l8 v85 c e g >c4. #2 @49 o4 l2 v55 {eg}{eg>c}"},
  {"bye",      "До встречи",           "t110 @11 o6 l8 v80 c <g e c4."},
  {"chime",    "Бой часов",            "t60 @15 o4 l2 v100 c"},
  {"quarter",  "Четверть часа",        "t100 @15 o4 l4 v90 g+ f+ e <b2"},
  {"win",      "Победа",               "t150 #1 @57 o4 l16 v95 g g g >c8. <g16 >c8 e4. #2 @49 o3 l4 v70 {g>c}{ceg}2 #10 l8 v90 k k s s c4"},
  {"lose",     "Не вышло",             "t100 @58 o3 l8 v115 a+ a g+ g2"},
  {"coin",     "Монетка",              "t180 @81 o6 l32 v120 b >e8"},
  {"rain",     "Капли",                "t130 @13 o6 l16 v98 e r c r r g r8 d r a8"},
  {"thunder",  "Гром",                 "t60 #10 l8 v120 {kw} w r w4 v70 w"},
  {"space",    "Космос",               "t70 @95 o3 l1 v70 {c g >d}"},
};
