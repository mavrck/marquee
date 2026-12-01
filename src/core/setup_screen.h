// Setup mode's screen (hold UP and DOWN for 5 seconds): the Wi-Fi network and a signal meter,
// and what's worth knowing when something's wrong.
//
//   +--------------------------------------------------------+---------+
//   | SETUP             v0.1.0                               |       | |
//   | Wi-Fi    Office-5G                                     |     | | |  bars, red to green
//   | IP       192.168.1.20                                  |   | | | |
//   | Server   marquee.example.com     green, or red + error | | | | | |
//   | Playing  Office: Everyday                              |  Good   |
//   | Status   Up 3h12m, 53 KB free                          | -61 dBm |
//   | Tap a button to exit                                   |         |
//   +--------------------------------------------------------+---------+
//
// Displays under 256 px wide leave off the row names; one panel has a row for the signal
// instead of the meter.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"

namespace setup_screen {

enum class Server : uint8_t { kWaiting, kOk, kFailing };

struct Info {
  const char* version = "";
  const char* ssid = "";
  bool wifi_connected = false;
  const char* wifi_problem = "";  // while not connected
  int8_t rssi = 0;
  const char* ip = "";
  const char* server = "";
  Server server_state = Server::kWaiting;
  const char* server_error = "";  // while failing
  const char* playing = "";
  uint32_t uptime_s = 0;
  uint32_t free_internal = 0;
  uint32_t now_ms = 0;            // moves text too long for its row
};

// 5 (excellent) to 1 (poor), and what to call it.
uint8_t signalBars(int8_t rssi);
const char* signalName(uint8_t bars);

void draw(mt::Canvas& canvas, const mt::Rect& area, const Info& info);

}  // namespace setup_screen
