// See devices.h. The parts of the Sense name themselves (src/link/link.cpp), so a new one appears here by itself.
#include "devices.h"
#if defined(AGENT_ENABLED)
#include <Arduino.h>
#include "../climate/climate.h"
#include "../clips/clip_sd.h"
#include "../link/link.h"
#include "../util/psram_json.h"

namespace {
const char *known(const char *name) {
  static const char *const N[][2] = {{"camera", "камера"}, {"sound", "микрофон"}, {"knob", "ручка с кнопкой"}, {"i2c", "разъём датчиков I2C"},
                                     {"sense", "модуль Sense"}, {"presence", "датчик присутствия"}, {"air", "датчик воздуха"}, {"ir", "ИК-передатчик"}, {"leds", "светодиодная лента"}};
  for (auto &n : N) if (!strcmp(n[0], name)) return n[1];
  return name;
}
}  // namespace

void devicesJson(JsonObject o, bool full) {
  o["экран"] = "128x64 светодиода, цветной";
  bool mic = false;
#if defined(XIAO_LINK_ENABLED)
  JsonDocument d(psramJson());
  linkSenseJson(d.to<JsonObject>());
  if (!(d["up"] | false)) o["модуль Sense"] = "не на связи: камеры, микрофона и его датчиков сейчас нет";
  for (JsonObjectConst p : d["parts"].as<JsonArrayConst>()) {
    const char *name = p["name"] | "", *note = p["note"] | "";
    const int state = p["state"] | 0;
    String s = state == 2 ? "неисправно" : state == 1 ? "работает" : "не подключено";
    if (!strcmp(name, "i2c")) { if (!strcmp(note, "nothing on the bus")) note = "датчиков нет"; }
    else if (!strcmp(name, "sense") || !strcmp(name, "sound")) note = "";
    if (note[0]) s += String(", ") + note;
    if (full || !strcmp(name, "i2c"))
      for (JsonObjectConst v : p["values"].as<JsonArrayConst>())
        if (v["v"].is<float>()) s += String("; ") + (v["key"] | "") + " " + String(v["v"].as<float>(), 1) + " " + (v["unit"] | "");
    if (!strcmp(name, "sound") && state == 1) mic = true;
    o[known(name)] = s;
  }
#endif
#if defined(AUDIO_MIC_ENABLED)
  if (!mic) o["встроенные микрофоны"] = "только для визуализатора";
#endif
#if defined(CLIMATE_ENABLED)
  const ClimateReading c = climateGet();
  if (c.state == ClimateState::Ok) o["датчик климата на плате"] = String(c.tempC, 1) + " C, влажность " + String(c.humidity, 0) + "%";
  else o["датчик климата на плате"] = c.state == ClimateState::Off ? "выключен в настройках" : "нет свежих показаний";
#endif
#if defined(CLIPS_SD_ENABLED)
  o["SD-карта"] = clipSdMounted() ? String("вставлена, свободно ") + String(clipSdFreeBytes() / 1073741824.0, 1) + " ГБ" : String("не вставлена");
#endif
#if defined(IR_RX_ENABLED)
  o["ИК-приёмник"] = "для пульта";
#endif
}
#endif
