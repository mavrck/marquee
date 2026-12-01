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
  bool clock_24h = true;
  const char* note = "";    // why the board just restarted, if it wasn't normal (in place of the
                            // address when both don't fit)
};

// A message with empty_playlist set gets a screen of its own: the logo in the first panel
// (or above, on tall displays) with the message beside it, and the address and time in the
// bottom corners. Displays under 192 px wide that aren't tall leave the logo off.
//
// A message with loading set is drawn as the loading screen instead (the logo,
// its blocks popping in and out with now_ms, beside "Loading" and the stage), without the footer.
void draw(mt::Canvas& canvas, const mt::Rect& area, const problems::Message& message, const Footer& footer,
          uint32_t now_ms = 0);

}  // namespace status_screen
