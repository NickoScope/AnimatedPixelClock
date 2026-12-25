// A photograph on the panel, as the agent sees it: words in, a picture found and shown, words back.
#pragma once
#include "orc_mem.h"

namespace orc {
struct Photos {
    // pick 1 is the best match. false: nothing shown, out says why.
    virtual bool show(const char *query, int pick, Buf &out, uint32_t ms) = 0;
protected:
    ~Photos() {}
};
extern Photos *g_photos;                 // null: this build has none
}  // namespace orc
