// The network side of the player. Runs in the network task (core 0): makes the requests
// the player asks for, parses each response into the model, and posts it back. Also polls
// the interruptions at the configured interval.
#pragma once

#include "../core/api_health.h"
#include "model.h"

namespace fetcher {

void begin();

// Called by the player (core 1).
bool request(const player::Request& r);
bool nextResult(player::Result& out);

// Called by the network task, often. With online (Wi-Fi up and a token set): handles one
// waiting request, polls interruptions when it's time, and downloads a logo when nothing
// else is waiting. After a failure it holds off (see api_health.h), answering requests at
// once with that failure. Offline, it answers every request at once with offline_error,
// so the player carries on with what it has.
void service(bool online, const char* offline_error);

// How the API has been answering (any core).
api_health::Health health();

}  // namespace fetcher
