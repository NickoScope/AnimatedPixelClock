// See devices.h. The parts of the Sense name themselves (src/link/link.cpp), so a new one appears here by itself.
#include "devices.h"
#if defined(AGENT_ENABLED)
#include <Arduino.h>
#include "errands.h"
#include "links.h"
#include "../sound/sound.h"
#include "../board/board_i2c.h"
#include "../rtc/board_rtc.h"
#include "../climate/climate.h"
#include "../clips/clip_sd.h"
#include "../link/link.h"
#include "../link/room_radar.h"
#include "../link/sense.h"
#include "../util/psram_json.h"

namespace {
const char *known(const char *name) {
  static const char *const N[][2] = {{"camera", "камера"}, {"sound", "микрофон"}, {"knob", "ручка с кнопкой"}, {"i2c", "разъём датчиков I2C"},
                                     {"sense", "модуль Sense"}, {"presence", "датчик присутствия"}, {"air", "датчик воздуха"}, {"ir", "ИК-передатчик"}, {"leds", "светодиодная лента"}, {"radar", "радар присутствия"}, {"pipe", "Wi-Fi_Pipe (интернет панели через Wi-Fi модуля Sense)"}};
  for (auto &n : N) if (!strcmp(n[0], name)) return n[1];
  return name;
}
const char *word(const char *key) {
  static const char *const N[][2] = {{"temp", "температура"}, {"hum", "влажность"}, {"press", "давление"}, {"gas", "сопротивление газового слоя"},
                                     {"air", "чистота воздуха (100 = как самый чистый за последние дни, это не CO2)"}, {"level", "громкость"}, {"bpm", "темп"},
                                     {"current", "ток, по расчёту"}, {"motion", "движение в кадре"}, {"light", "освещённость, условная"}, {"chip", "температура чипа"},
                                     {"here", "есть человек (1 да, 0 нет)"}, {"moves", "движется (1 да, 0 нет)"}, {"dist", "расстояние"}, {"moveE", "сила движения"}, {"stillE", "сила неподвижного"}};
  for (auto &n : N) if (!strcmp(n[0], key)) return n[1];
  return key;
}
}  // namespace

void devicesJson(JsonObject o, bool full) {
  o["экран"] = "128x64 светодиода, цветной";
  bool mic = false, room = false;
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
        if (v["v"].is<float>()) s += String("; ") + word(v["key"] | "") + " " + String(v["v"].as<float>(), 1) + " " + (v["unit"] | "") +
             (strcmp(v["key"] | "", "press") ? String() : " (" + String(v["v"].as<float>() * 0.750062f, 0) + " мм рт. ст.)");
    if (!strcmp(name, "sound") && state == 1) mic = true;
    float t, h;
    if (!strcmp(name, "i2c") && linkRoom(t, h)) {              // what it is for, not which wires it is on
      room = true;
      o["датчик климата в комнате"] = "стоит рядом с панелью, в этом же помещении: " + s;
    } else o[known(name)] = s;
  }
#endif
#if defined(XIAO_LINK_ENABLED)
  const RoomSeen r = roomRadar();
  if (r.there) {
    o["есть ли кто в комнате, по радару"] = r.agoS < 0 ? String("никого не видно с тех пор, как радар на связи") :
                              r.agoS < 5 ? String("да, кто-то есть, примерно в ") + String(r.m, 1) + " м от радара; кто именно, неизвестно" :
                              String("сейчас никого, последний раз видел человека ") + (r.agoS < 60 ? String(r.agoS) + " с назад" : String(r.agoS / 60) + " мин назад");
    const long d = roomRadarToday();
    if (d >= 0) o["сколько сегодня кто-то был в комнате, по радару"] = String(d / 3600) + " ч " + String(d / 60 % 60) + " мин";
  }
  {
    const long m = senseMovedS();
    o["движение в комнате"] = !senseWatching() ? String("не знаю: слежение камерой выключено, владелец включает его на странице /sense") :
                              m < 0 ? String("камера пока ничего не заметила; в темноте она не видит") :
                              String("камера видела движение ") + (m < 60 ? String(m) + " с назад" : String(m / 60) + " мин назад") + "; кто это был, неизвестно";
    if (senseWatching()) o["охрана"] = senseGuard() ? "включена: при движении панель подаёт сигнал" : "выключена";
    const long d = senseWatching() ? roomRadarToday(true) : -1;
    if (d >= 0) o["сколько сегодня было движения, по камере"] = String(d / 3600) + " ч " + String(d / 60 % 60) + " мин";
  }
  if (linkPart("leds")) {
    String own; senseLightNames(own);
    own.trim(); own.replace("\n", ", ");
    if (own.length()) o["свои эффекты ленты"] = own;
  }
#endif
#if defined(AUDIO_MIC_ENABLED)
  if (!mic) o["встроенные микрофоны"] = "только для визуализатора";
#endif
#if defined(CLIMATE_ENABLED)
  const ClimateReading c = climateGet();
  const char *title = room ? "датчик внутри корпуса панели" : "датчик климата на плате";
  if (c.state == ClimateState::Ok) o[title] = String(c.tempC, 1) + " C, влажность " + String(c.humidity, 0) + "%" + (room ? ". Это нагрев самой панели, не комнаты" : "");
  else o[title] = c.state == ClimateState::Off ? "выключен в настройках" : "нет свежих показаний";
#endif
#if defined(RTC_CHIP_ENABLED)
  {
    JsonDocument r(psramJson());
    rtcInfoJson(r.to<JsonObject>());
    o["часы на плате"] = !(r["there"] | false) ? "не отвечают" : !(r["valid"] | false) ? "ещё не установлены" : "идут, и без сети; без питания только с батарейкой";
  }
#endif
#if defined(SOUND_ENABLED)
  { String t; soundBrief(t); o["звук"] = t; }
#endif
#if defined(CLIPS_SD_ENABLED)
  o["SD-карта"] = clipSdMounted() ? String("вставлена, свободно ") + String(clipSdFreeBytes() / 1073741824.0, 1) + " ГБ" : String("не вставлена");
#endif
  if (!full) { String t; errandsBrief(t); if (t.length()) o["дела по расписанию"] = t; linksBrief(o); }
#if defined(IR_RX_ENABLED)
#if defined(BOARD_WAVESHARE_RGB_MATRIX)
  o["микросхемы на плате"] = boardI2cWho();
#endif
  o["ИК-приёмник"] = "для пульта";
#endif
}
#endif
