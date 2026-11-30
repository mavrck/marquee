// What the display shows when it has nothing else to: the one thing most worth knowing
// (problems::describe), as a headline in its level's color and a line on what to do, with
// the IP address, signal and time underneath. Drawn with the templates' text components,
// so it fits any display size.
//
//   +----------------------------------------------------------------+
//   | Wi-Fi password refused                                         |  red: fix or wait; amber: working
//   | Office-5G turned down the password in secrets.toml.           |  on it; blue: nothing wrong
//   | Trying again in 40 s.                                          |
//   | 192.168.1.20  -61 dBm  21:42                                   |  wide displays
//   +----------------------------------------------------------------+
//
// Tall displays (128 high) add the name and version at the top.
#pragma once

#include <stdint.h>

#include "../templates/mt_types.h"
#include "problems.h"

namespace status_screen {

struct Footer {
  bool wifi_connected = false;
  char ip[16] = "";
  int8_t rssi = 0;
  bool clock_set = false;
  const char* note = "";    // why the board just restarted, if it wasn't normal (in place of the
                            // address when both don't fit)
};

void draw(mt::Canvas& canvas, const mt::Rect& area, const problems::Message& message, const Footer& footer);

}  // namespace status_screen
