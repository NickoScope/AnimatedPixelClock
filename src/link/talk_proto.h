#pragma once
// A talk between panels, on the wire to the Sense: what the panel says to the module `call` (xiao/pending/call.cpp).
// Kept apart from link_proto.h on purpose: that file is one of those the Sense's firmware is made of, and a change in it
// makes the panel's build make a new Sense firmware and offer it to the Sense. The module of a talk has never run on a
// Sense; until the owner has tried it there, nothing of it may reach one by the way. When it is taken into the Sense's
// firmware, these lines go into link_proto.h.
#include <stdint.h>
namespace lnk {
const uint8_t  TALK_SET = 32;      // TalkSet: where the microphone goes and its key. A state: said again every kOrderMs, or it stops
const uint16_t CAN_TALK = 1024;    // in Hello.can: it has the module of a talk
#pragma pack(push, 1)
// flags: 1 this side called (it seals as the caller), 2 the microphone is open, 4 pictures too. key: of this one talk; kept in RAM while it lasts.
// The owner's rule: a microphone and a camera open by a click of the knob on that panel and by nothing else. Flag 2 is set by that
// click alone (telex.cpp, R.mic), and the camera may send only while 2 is set: 4 without 2 sends nothing.
struct TalkSet { uint8_t on, flags; uint8_t ip[4]; uint16_t port; uint8_t key[32]; };
#pragma pack(pop)
}  // namespace lnk
