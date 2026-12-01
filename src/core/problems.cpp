#include "problems.h"

#include <stdio.h>
#include <string.h>

namespace problems {
namespace {

void set(Message& m, Level level, const char* headline, const char* detail) {
  m.level = level;
  snprintf(m.headline, sizeof m.headline, "%s", headline);
  snprintf(m.detail, sizeof m.detail, "%s", detail);
}

// " Trying again in 20 s." or " Trying again."
void retrying(char* out, size_t size, uint32_t in_s) {
  if (in_s > 1) snprintf(out, size, " Trying again in %lu s.", static_cast<unsigned long>(in_s));
  else snprintf(out, size, " Trying again.");
}

// Whether to say so even while starting: waiting won't change it.
bool settled(const Snapshot& s) {
  if (s.wifi == Wifi::kNotConfigured || !s.has_server || !s.has_token) return true;
  if (s.wifi != Wifi::kConnected) return false;
  if (s.api.failing()) return s.api.refused() || s.api.last_status == 403;
  return s.player.state == player::State::kNoPlaylist || s.player.state == player::State::kEmptyPlaylist ||
         s.player.state == player::State::kNothingToShow;
}

}  // namespace

Wifi wifiFor(uint8_t reason, bool was_connected) {
  switch (reason) {
    case 201:  // NO_AP_FOUND
    case 210:  // NO_AP_FOUND_W_COMPATIBLE_SECURITY
    case 211:  // NO_AP_FOUND_IN_AUTHMODE_THRESHOLD
    case 212:  // NO_AP_FOUND_IN_RSSI_THRESHOLD
      return Wifi::kNotFound;
    case 15:   // 4WAY_HANDSHAKE_TIMEOUT: almost always a wrong password
    case 202:  // AUTH_FAIL
    case 204:  // HANDSHAKE_TIMEOUT
      return was_connected ? Wifi::kLost : Wifi::kPasswordRefused;
    default:
      return was_connected ? Wifi::kLost : Wifi::kFailed;
  }
}

Message describe(const Snapshot& s) {
  Message m;
  if (s.starting && !settled(s)) {
    m.loading = true;
    set(m, Level::kBusy, "Loading", s.wifi != Wifi::kConnected                       ? "Connecting to Wi-Fi"
                                    : s.api.failing() || !s.api.ever_ok           ? "Connecting to server"
                                    : s.player.state == player::State::kPlaying ? "Loading slides"
                                                                                  : "Loading playlist");
    return m;
  }
  char again[40];
  retrying(again, sizeof again, s.wifi_retry_in_s);
  char text[160];

  // Set up before building.
  if (s.wifi == Wifi::kNotConfigured) {
    set(m, Level::kError, "Wi-Fi not set up", "Add wifi_ssid and wifi_password to secrets.toml, then upload again.");
    return m;
  }
  if (!s.has_server) {
    set(m, Level::kError, "No server set up", "Add api_url (your Marquee server) to secrets.toml, then upload again.");
    return m;
  }
  if (!s.has_token) {
    set(m, Level::kError, "No device token", "Add device_token to secrets.toml, then upload again.");
    return m;
  }

  // Wi-Fi.
  switch (s.wifi) {
    case Wifi::kJoining:
      snprintf(text, sizeof text, "Joining %s.", s.ssid);
      set(m, Level::kBusy, "Joining Wi-Fi", text);
      return m;
    case Wifi::kNotFound:
      snprintf(text, sizeof text, "Can't see %s. Check the name in secrets.toml and that it's in range.%s", s.ssid, again);
      set(m, Level::kError, "Wi-Fi not found", text);
      return m;
    case Wifi::kPasswordRefused:
      snprintf(text, sizeof text, "%s turned down the password in secrets.toml.%s", s.ssid, again);
      set(m, Level::kError, "Wi-Fi password refused", text);
      return m;
    case Wifi::kLost:
      snprintf(text, sizeof text, "Lost the connection to %s.%s", s.ssid, again);
      set(m, Level::kError, "Wi-Fi lost", text);
      return m;
    case Wifi::kFailed:
      snprintf(text, sizeof text, "Couldn't join %s (reason %u).%s", s.ssid, s.wifi_reason, again);
      set(m, Level::kError, "Can't join Wi-Fi", text);
      return m;
    default:
      break;
  }

  // The API.
  const api_health::Health& a = s.api;
  if (a.failing()) {
    retrying(again, sizeof again, a.retryInS(s.now_ms));
    if (a.last_status == 401) {
      set(m, Level::kError, "Token refused",
          "The server doesn't accept this device's token. Make a new one in Marquee and put it in "
          "secrets.toml.");
    } else if (a.last_status == 403) {
      snprintf(text, sizeof text, "The server refused this device (HTTP 403).%s", again);
      set(m, Level::kError, "Not allowed", text);
    } else if (a.last_status == 429) {
      snprintf(text, sizeof text, "The server asked this device to slow down.%s", again);
      set(m, Level::kBusy, "Too many requests", text);
    } else if (a.last_status < 0) {
      snprintf(text, sizeof text, "%s: %s.%s", s.server, a.last_error[0] ? a.last_error : "no answer", again);
      set(m, Level::kError, "Can't reach the server", text);
    } else {
      snprintf(text, sizeof text, "%s answered HTTP %d.%s", s.server, a.last_status, again);
      set(m, Level::kError, "Server error", text);
    }
    return m;
  }

  // The player.
  const player::Summary& p = s.player;
  switch (p.state) {
    case player::State::kLoading:
      snprintf(text, sizeof text, "From %s.", s.server);
      set(m, Level::kBusy, "Loading playlist", text);
      break;
    case player::State::kNoPlaylist: {
      const char* reason = strncmp(p.text, "no playlist: ", 13) == 0 ? p.text + 13 : p.text;
      set(m, Level::kInfo, "No playlist", reason[0] ? reason : "Give this screen a playlist in Marquee.");
      break;
    }
    case player::State::kEmptyPlaylist:
      m.empty_playlist = true;
      set(m, Level::kInfo, "This playlist is currently empty.", "Add one or more slides in Marquee.");
      break;
    case player::State::kNothingToShow:
      snprintf(text, sizeof text, "%s. No item's data could be shown; trying again shortly.", p.text);
      set(m, Level::kInfo, "Nothing to show", text);
      break;
    case player::State::kError:
      set(m, Level::kError, "Can't load the playlist", p.text);
      break;
    case player::State::kPlaying:
      set(m, Level::kOk, "Playing", p.text);
      break;
  }
  return m;
}

bool contentMayBeStale(const Snapshot& s, uint32_t wifi_down_ms) {
  if (s.wifi != Wifi::kConnected && s.wifi != Wifi::kNotConfigured) return wifi_down_ms >= api_health::kStaleAfterMs;
  return s.api.stale(s.now_ms);
}

void hostOf(const char* url, char* out, unsigned size) {
  const char* start = strstr(url, "://");
  start = start ? start + 3 : url;
  unsigned n = 0;
  while (start[n] && start[n] != '/' && start[n] != ':' && n + 1 < size) n++;
  memcpy(out, start, n);
  out[n] = '\0';
}

}  // namespace problems
