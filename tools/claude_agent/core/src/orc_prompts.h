#pragma once
#include <stdint.h>
namespace orc {
const char *prompt_persona();
const char *prompt_format();      // формат ответа барабана
const char *prompt_question();    // задача и формат для свободного вопроса
const char *prompt_rules();
const char *prompt_topic(uint8_t topic);
const char *prompt_mood(uint8_t mood);
const char *topic_name(uint8_t topic);
}  // namespace orc
