// The panel's own devices, as the agent sees them: what is plugged in now, and what can be done with it.
#pragma once
#include "nc_json.h"
#include "nc_mem.h"

namespace nc {
struct Device {
    // One JSON object: a device's name, what it is and how it is. It goes with every question, so a device
    // plugged in a minute ago is known, and one that is gone is not promised.
    virtual void brief(Buf &out) = 0;
    // false: it did not work, out says why. image >= 0: the answer is this picture (0 or 1, see PANEL_IMAGE).
    // onScreen: the panel shows the outcome itself, no scene and no lasting text over it.
    virtual bool act(const char *action, Span in, Buf &out, uint32_t ms, int &image, bool &onScreen) = 0;
    // The light of the case for the scene that was just taken; {} is none. out: a word on it, or why not.
    virtual void glow(Span in, Buf &out) { (void)in; (void)out; }
    // The loudspeaker: in is the whole call of the tool "sound". false: out says why.
    virtual bool telex(Span in, Buf &out) { (void)in; out.put("в этом устройстве телеграфа нет"); return false; }
    virtual bool sound(Span in, Buf &out) { (void)in; out.put("в этом устройстве звука нет"); return false; }
    // What the owner changes on the portal: in is the whole call of the tool "settings". false: out says why.
    virtual bool settings(Span in, Buf &out) { (void)in; out.put("в этом устройстве настроек нет"); return false; }
protected:
    ~Device() {}
};
extern Device *g_device;                 // null: this build has none
extern const char *g_asked;              // the owner's question while it is being answered: the camera needs his word in it (look_ask.h)

// What this question has already done, in the panel's own words: an answer that never came must not hide it.
extern char g_done[400];
inline void done_note(const char *w) {
    size_t n = strlen(w);
    if (n > sizeof g_done - 1) { n = sizeof g_done - 1; while (n && ((unsigned char)w[n] & 0xC0) == 0x80) n--; }
    memcpy(g_done, w, n); g_done[n] = 0;
}

// The core writes a tool's answer as one JSON string. This one stands there for a picture, and the firmware's
// connection puts the picture in its place as it sends the request (image_send.h). In a question's own words the
// quotation marks would be escaped, so nobody can write it.
#define PANEL_IMAGE_HEAD "@@PANEL-IMAGE-"
#define PANEL_IMAGE_TAIL "@@"
enum { PANEL_IMAGES = 2, PANEL_IMAGE_LEN = 1 + 14 + 1 + 2 + 1 };     // with both quotation marks
}  // namespace nc
