#pragma once
// The song on the MEDIA page: its words, line by line with their times, and its cover, 46 x 46.
//
// The panel asks Home Assistant (tools/ha/panel_oracle/songs.py in the knowledge base) over MQTT, only while the page is on
// the screen in a look that shows them, and gets both ready to draw; without that answer the record and the tape turn with a
// plain sticker. Everything here is in PSRAM and on the loop task.
//
//   media/ask    panel -> HA: {"v":1,"id":u32,"player","artist","title","dur","radio","w":46}
//   media/song   HA -> panel, in parts, not retained: "M1", kind, flags, id u32, total u16, at u16, bytes
//                kind A: RGB565, little endian (flag 1: a station's sign, no cover); L: "<tenths>\t<line>\n" (flag 1: the
//                times are a guess); N: the end (flag 1 no picture, 2 no words)
#include <stddef.h>
#include <stdint.h>

namespace media {
static const int kArtW = 46;
enum Look : uint8_t { LOOK_PLAYER = 0, LOOK_COVER, LOOK_RECORD, LOOK_TAPE, LOOK_WORDS, LOOK_LIST, LOOK_COUNT };
extern const char *const kLookNames[LOOK_COUNT];

uint8_t look();                       // kept in NVS
void    setLook(uint8_t n);
void    songShown();                  // the page is being drawn now
void    songWanted();                 // a Lua screen asks for the song now: the words and the cover are fetched for it too
void    songTick();                   // from mediaLoop()
void    songPart(const uint8_t *p, uint16_t n);
const uint16_t *songArt();            // null: none
int     songLines();                  // 0: no words
const char *songLine(int i);          // to its own NUL
int32_t songLineMs(int i);
int32_t songMs();                     // where the song is now; a radio's from the moment its title came
bool    songRough();                  // the times are a guess, or the start is
long    songWantedAgoMs();            // -1: no Lua screen has asked; for the portal
const char *songState();              // for the portal: idle asked got none
bool    songLineCopy(int i, char *text, size_t cap, int32_t *ms);   // any task
bool    songArtCopy(uint16_t *px);                                  // any task
bool    sendAsk(uint32_t id, const char *artist, const char *title, uint32_t dur, bool radio);   // media_ha.cpp
}  // namespace media
