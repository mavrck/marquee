#include "api.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>

#include "../generated/config.h"
#include "../generated/secrets.h"
#include "../templates/mt_renderers.h"
#include "../version.h"
#include "net.h"

namespace api {
namespace {

// ArduinoJson's memory in PSRAM: view content can be 14 KB and up.
class PsramAllocator : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
  void deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t size) override {
    return heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
};
PsramAllocator psram;

}  // namespace

JsonDocument newDocument() { return JsonDocument(&psram); }

bool hasToken() { return secrets::kDeviceToken[0] != '\0'; }

bool hasServer() { return secrets::kApiBaseUrl[0] != '\0'; }

namespace {

// One request: connects, sends the device's headers, and hands the response to read()
// when the status is 200.
template <typename Read>
Result request(const char* path, const char* etag, const char* accept, Read read) {
  Result result;
  char url[256];
  snprintf(url, sizeof url, "%s%s", secrets::kApiBaseUrl, path);
  const bool https = strncmp(url, "https://", 8) == 0;

  NetworkClientSecure secure;
  NetworkClient plain;
  if (https) secure.useBuiltinCACertBundle();  // verify the server against the built-in root CAs

  HTTPClient http;
  http.useHTTP10(true);  // no chunked encoding: the body streams straight out
  http.setTimeout(cfg::kApiTimeoutMs);
  http.setConnectTimeout(cfg::kApiTimeoutMs);
  if (!(https ? http.begin(secure, url) : http.begin(plain, url))) {
    result.status = -1;
    snprintf(result.error, sizeof result.error, "bad URL");
    return result;
  }

  char auth[160];
  snprintf(auth, sizeof auth, "Bearer %s", secrets::kDeviceToken);
  http.addHeader("Authorization", auth);
  http.addHeader("Accept", accept);
  http.addHeader("X-Matrix-Templates", mt::kSupportedTemplates);
  if (etag && etag[0]) http.addHeader("If-None-Match", etag);
  char agent[48];
  snprintf(agent, sizeof agent, "Marquee/%s", kFirmwareVersion);
  http.setUserAgent(agent);
  const char* keep[] = {"Date", "ETag", "Retry-After"};
  http.collectHeaders(keep, 3);

  result.status = http.GET();
  if (result.status < 0) {
    snprintf(result.error, sizeof result.error, "%s", http.errorToString(result.status).c_str());
    http.end();
    return result;
  }

  net::clockFromHttpDate(http.header("Date").c_str());
  snprintf(result.etag, sizeof result.etag, "%s", http.header("ETag").c_str());
  result.retry_after_s = http.header("Retry-After").toInt();

  if (result.status == 200) {
    read(http, result);
  } else if (result.status != 304) {
    snprintf(result.error, sizeof result.error, "HTTP %d", result.status);
  }
  http.end();
  return result;
}

}  // namespace

Result get(const char* path, JsonDocument& doc, const char* etag) {
  return request(path, etag, "application/vnd.api+json", [&](HTTPClient& http, Result& result) {
    DeserializationError e = deserializeJson(doc, http.getStream());
    if (e) {
      result.status = -2;
      snprintf(result.error, sizeof result.error, "bad JSON: %s", e.c_str());
    }
  });
}

Result getBytes(const char* path, uint8_t* out, size_t size) {
  return request(path, nullptr, "application/octet-stream", [&](HTTPClient& http, Result& result) {
    const size_t got = http.getStream().readBytes(out, size);
    if (got != size || http.getStream().available() > 0) {
      result.status = -2;
      snprintf(result.error, sizeof result.error, "asset: %u bytes, expected %u", (unsigned)got, (unsigned)size);
    }
  });
}

}  // namespace api
