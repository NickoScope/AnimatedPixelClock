/*
 * AnimatedPixelClock - Weather Module (Open-Meteo)
 *
 * Background FreeRTOS task fetches current conditions + today's range every
 * 10 minutes and publishes them into a small struct the render loop reads.
 */

#ifndef WEATHER_H
#define WEATHER_H

#include <Arduino.h>

#include "weather_icons.h"   // the condition groups the icon renderer understands (mapped from WMO codes)

struct WeatherData {
  bool valid;            // true once at least one fetch succeeded
  float tempC;           // current temperature (Celsius)
  float tempMinC;        // today's minimum
  float tempMaxC;        // today's maximum
  int humidity;          // relative humidity %
  float windKmh;         // wind speed km/h
  int weatherCode;       // raw WMO code
  float wetMm;           // rain and snow of today, mm
  float wetNextMm;       // and of tomorrow
  float minNextC;        // tomorrow's minimum
  char sunrise[6];       // "HH:MM"
  char sunset[6];        // "HH:MM"
  unsigned long fetchedAt;  // millis() of the last successful fetch
};

// Call every loop(). While the weather clock is on the panel and a fetch is
// due, starts a one-shot fetch task; otherwise returns at once.
void weatherLoop();

// The weather clock calls this each frame it draws. Off screen nothing is
// fetched.
void weatherNoteShown();

// Thread-safe snapshot of the latest data.
WeatherData getWeather();

// True when the user has enabled weather and set a location.
bool weatherConfigured();

// Wake the fetch task early (call after weather settings change).
void weatherSettingsChanged();

// Map a WMO weather code to an icon kind.
WeatherIconKind weatherIconFromCode(int wmoCode);

#endif // WEATHER_H
