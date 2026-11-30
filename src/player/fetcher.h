// The network side of the player. Runs in the network task (core 0): makes the requests
// the player asks for, parses each response into the model, and posts it back. Also polls
// the interruptions at the configured interval.
#pragma once

#include "model.h"

namespace fetcher {

void begin();

// Called by the player (core 1).
bool request(const player::Request& r);
bool nextResult(player::Result& out);

// Called by the network task, often, while Wi-Fi is up and a token is set: handles one
// waiting request, and polls interruptions when it's time.
void service();

}  // namespace fetcher
