#pragma once
// The home's Wi-Fi, one for every part that wants it (radio, pipe). The panel tells its name and password (lnk::NET), they
// are kept in RAM only. Once told, the Sense stays on the network: a way out for the panel must be there when it is needed.
#include <functional>
#include <string>
#include "link_proto.h"

// The network is in use: no looking round for a better access point meanwhile.
struct HomeHold { HomeHold(); ~HomeHold(); };
void homeTake(const lnk::Frame &f);
bool homeOnline(const std::function<bool()> &want, std::string &why);    // waits for it, 12 s at the most; false: why not
