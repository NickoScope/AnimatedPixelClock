// Настройки сборки декодера AAC (вместо LOCAL_CFLAGS из Android.mk). Подключается первой строкой каждого файла.
#pragma once
#define AAC_PLUS 1
#define HQ_SBR 1
#define PARAMETRICSTEREO 1
#define OSCL_IMPORT_REF
#define OSCL_EXPORT_REF
#define OSCL_UNUSED_ARG(x) (void) (x)
#pragma GCC diagnostic ignored "-Wnarrowing"   // таблицы записаны как беззнаковые шестнадцатеричные
#if defined(__XTENSA__)
#pragma GCC optimize("O2")                    // ESPHome собирает с -Os, а здесь счёт реального времени
#endif
