// Текстовая запись музыки -> MIDI-файл. Форматы: MML (многоканальный) и RTTTL.
#pragma once
#include <string>
#include "midi_types.h"

namespace ns32_synth {

// Возвращает готовый .mid; при ошибке пустой вектор и текст в err ("line 3: ...").
PsVec<uint8_t> mmlToSmf(const char* text, std::string& err);
PsVec<uint8_t> rtttlToSmf(const char* text, std::string& err);
// Определить формат по содержимому и собрать.
PsVec<uint8_t> textToSmf(const char* text, std::string& err);
}  // namespace ns32_synth
