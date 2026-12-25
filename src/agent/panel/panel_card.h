// The SD card as the agent sees it: look, and make a folder. It can neither delete nor overwrite.
#pragma once
#include "orc_mem.h"

namespace orc {
struct Card {
    // Both answer in words for Claude. false: it did not work, out says why.
    virtual bool list(Buf &out, uint32_t ms) = 0;                      // folders, files, room
    virtual bool make(const char *path, Buf &out, uint32_t ms) = 0;    // path has passed card_path_ok
protected:
    ~Card() {}
};
extern Card *g_card;                                                   // null: this build has no card

// "photos" or "photos/2026": one or two names of 1 to 24 Latin letters, digits, - and _. FAT here is built
// without UTF-8, so a Russian name would come out as noise.
inline bool card_path_ok(const char *p) {
    int n = 0, depth = 1;
    for (; *p; p++) {
        const char c = *p;
        if (c == '/') { if (!n || ++depth > 2) return false; n = 0; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') || ++n > 24) return false;
    }
    return n > 0;
}
}  // namespace orc
