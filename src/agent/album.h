#pragma once
// ============================================================
// album.h - scenes the owner chose to keep
// ============================================================
// One file each in /scenes on the SD card, or in LittleFS while there is no
// card (a virtual twin has none): three comment lines - the question, the
// answer, the picture for the page - and the script as the panel ran it.
// Nothing is kept by itself. For loop() only, like the portal's card work.
#include <Arduino.h>

#if defined(AGENT_ENABLED)
const int    ALBUM_TW = 64, ALBUM_TH = 32;                 // the picture: every second LED, RGB565, low byte first
const size_t ALBUM_THUMB = ALBUM_TW * ALBUM_TH * 2;

struct AlbumItem { String id, question, answer, thumb; };  // thumb is base64

bool albumOnCard();
// The new id, or "" with the reason in why (Russian, for the page).
String albumSave(const char *question, const char *answer, const uint8_t *thumb, const char *lua, size_t len, String &why);
// Ids, newest first. total counts them all.
int  albumList(String *ids, int from, int max, int &total);
// What stands above the script; and the script itself (free() it), nullptr if there is none.
bool  albumRead(const char *id, AlbumItem &out);
char *albumScript(const char *id, size_t &len);
bool  albumDelete(const char *id);
bool  albumIdOk(const char *id);                           // digits and one dash: never a path
#endif
