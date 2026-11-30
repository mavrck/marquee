// Requests to the Marquee API, as this device (its bearer token).
#pragma once

#include <ArduinoJson.h>

namespace api {

struct Result {
  int status = 0;           // HTTP status; negative for a connection problem
  char error[64] = "";      // what went wrong, for the status screen and serial log
  char etag[48] = "";       // the response's ETag, for If-None-Match next time
  uint32_t retry_after_s = 0;

  bool ok() const { return status == 200; }
  bool not_modified() const { return status == 304; }
};

// A JSON document whose memory comes from PSRAM.
JsonDocument newDocument();

// GET path (such as "/api/v1/screen") and parse the JSON body into doc. With etag, sends
// If-None-Match and answers 304 when nothing changed (doc is left alone). Sets the clock
// from the Date header if it isn't set yet.
Result get(const char* path, JsonDocument& doc, const char* etag = nullptr);

// GET path and read the raw body (an asset's pixels) into out, which holds size bytes.
// Succeeds (status 200) only when the body is exactly size bytes.
Result getBytes(const char* path, uint8_t* out, size_t size);

// Whether a device token is set in secrets.toml.
bool hasToken();

// Whether a server (api_url) is set in secrets.toml.
bool hasServer();

}  // namespace api
