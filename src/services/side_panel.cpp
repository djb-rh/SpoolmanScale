// Only boards with a column to spare build this; see services/side_panel.h.
#if defined(BOARD_TAB5)

#include "services/side_panel.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "app/app_state.h"
#include "services/prefs_store.h"

namespace {

constexpr char     PREF_SOURCE[]      = "side_src";
constexpr uint32_t ACTION_STACK_BYTES = 8192;
constexpr int      ACTION_PRIORITY    = 1;      // below the loop, like the web jobs
constexpr int      ACTION_CORE        = 0;
constexpr int      ACTION_CONNECT_MS  = 4000;
constexpr int      ACTION_REPLY_MS    = 5000;
constexpr size_t   ACTION_URL_MAX     = SIDE_PATH_MAX + 48;

char      s_source[16] = "";
bool      s_source_loaded = false;
IPAddress s_source_ip;

SideFeed  s_feed;
SideFeed  s_incoming;          // parsed into here first, 4 kB that the stack lacks
bool      s_has_feed = false;
uint32_t  s_serial = 0;
uint32_t  s_feed_ms = 0;

volatile SideActionState s_action_state = SAS_IDLE;
volatile int             s_action_code  = 0;
uint8_t                  s_action_item  = 0;

void loadSource() {
  if (s_source_loaded) return;
  s_source_loaded = true;
  const String stored = prefsGetString(PREF_SOURCE, "");
  if (stored.length() && s_source_ip.fromString(stored)) {
    strlcpy(s_source, stored.c_str(), sizeof(s_source));
  }
}

// The column's fonts hold ASCII and nothing else. What a feed sends beyond it
// becomes the nearest plain character, or a question mark, here once rather
// than at every draw.
void copyAscii(char* out, size_t out_size, const char* in) {
  size_t n = 0;
  if (!in) in = "";
  while (*in && n + 1 < out_size) {
    const uint8_t c = (uint8_t)*in;
    if (c < 0x80) {
      out[n++] = (c < 0x20) ? ' ' : (char)c;
      in++;
      continue;
    }
    // One UTF-8 character: its lead byte says how many bytes follow.
    const int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
    uint32_t cp = (extra == 3) ? (c & 0x07) : (extra == 2) ? (c & 0x0F) : (c & 0x1F);
    in++;
    for (int i = 0; i < extra && (*in & 0xC0) == 0x80; i++) cp = (cp << 6) | (*in++ & 0x3F);
    char plain = '?';
    if (cp == 0x2018 || cp == 0x2019) plain = '\'';
    else if (cp == 0x201C || cp == 0x201D) plain = '"';
    else if (cp == 0x2013 || cp == 0x2014) plain = '-';
    else if (cp == 0x00A0) plain = ' ';
    out[n++] = plain;
  }
  out[n] = '\0';
}

SideLevel levelFrom(const char* name) {
  if (!name) return SIDE_INFO;
  if (!strcmp(name, "ok")) return SIDE_OK;
  if (!strcmp(name, "warn")) return SIDE_WARN;
  if (!strcmp(name, "alert")) return SIDE_ALERT;
  return SIDE_INFO;
}

// A path the button may call: absolute, and nothing in it that would end the
// request line or start a second header.
bool pathOk(const char* path) {
  if (!path || path[0] != '/') return false;
  const size_t len = strlen(path);
  if (len >= SIDE_PATH_MAX) return false;
  for (size_t i = 0; i < len; i++) {
    const uint8_t c = (uint8_t)path[i];
    if (c <= 0x20 || c >= 0x7F) return false;
  }
  return true;
}

struct ActionJob {
  char url[ACTION_URL_MAX];
};

void actionTask(void* arg) {
  ActionJob* job = static_cast<ActionJob*>(arg);
  int code = -1;
  {
    WiFiClient client;
    HTTPClient http;
    http.setConnectTimeout(ACTION_CONNECT_MS);
    http.setTimeout(ACTION_REPLY_MS);
    if (http.begin(client, job->url)) {
      http.addHeader("Content-Type", "application/json");
      code = http.POST("{\"source\":\"side_panel\"}");
      http.end();
    }
  }
  delete job;
  s_action_code  = code;
  s_action_state = (code >= 200 && code < 300) ? SAS_OK : SAS_FAILED;
  vTaskDelete(nullptr);
}

}  // namespace

const char* sidePanelSource() {
  loadSource();
  return s_source;
}

bool sidePanelSetSource(const char* ip) {
  loadSource();
  if (!ip || !ip[0]) {
    s_source[0] = '\0';
    s_has_feed = false;
    s_serial++;
    return prefsPutString(PREF_SOURCE, "");
  }
  IPAddress parsed;
  if (!parsed.fromString(ip)) return false;
  const String dotted = parsed.toString();
  if (dotted.length() >= sizeof(s_source)) return false;   // an IPv6 address
  s_source_ip = parsed;
  strlcpy(s_source, dotted.c_str(), sizeof(s_source));
  s_has_feed = false;
  s_serial++;
  return prefsPutString(PREF_SOURCE, s_source);
}

bool sidePanelSourceIs(const IPAddress& ip) {
  loadSource();
  return s_source[0] && ip == s_source_ip;
}

bool sidePanelFeedJson(const char* body, char* err, size_t err_size) {
  JsonDocument doc;
  const DeserializationError parse = deserializeJson(doc, body);
  if (parse) {
    snprintf(err, err_size, "not JSON: %s", parse.c_str());
    return false;
  }
  JsonArrayConst items = doc["items"].as<JsonArrayConst>();
  if (items.isNull()) {
    snprintf(err, err_size, "no \"items\" list");
    return false;
  }

  SideFeed& in = s_incoming;
  memset(&in, 0, sizeof(in));
  copyAscii(in.title, sizeof(in.title), doc["title"] | "");
  const int port = doc["port"] | 80;
  if (port < 1 || port > 65535) {
    snprintf(err, err_size, "port out of range");
    return false;
  }
  in.port  = (uint16_t)port;
  in.ttl_s = doc["ttl"] | SIDE_TTL_DEFAULT_S;
  if (in.ttl_s < 10) in.ttl_s = 10;

  for (JsonObjectConst src : items) {
    if (in.count >= SIDE_ITEMS_MAX) break;
    SideItem& item = in.items[in.count];
    copyAscii(item.title, sizeof(item.title), src["title"] | "");
    copyAscii(item.text, sizeof(item.text), src["text"] | "");
    copyAscii(item.sub, sizeof(item.sub), src["sub"] | "");
    if (!item.title[0] && !item.text[0]) continue;      // nothing to show
    item.level = levelFrom(src["level"] | "info");
    JsonObjectConst action = src["action"].as<JsonObjectConst>();
    if (!action.isNull()) {
      const char* path = action["path"] | "";
      if (!pathOk(path)) {
        snprintf(err, err_size, "item %u: action path refused", (unsigned)in.count);
        return false;
      }
      item.has_action = true;
      item.confirm = action["confirm"] | false;
      strlcpy(item.path, path, sizeof(item.path));
      copyAscii(item.label, sizeof(item.label), action["label"] | "OK");
    }
    in.count++;
  }

  memcpy(&s_feed, &in, sizeof(s_feed));
  s_has_feed = true;
  s_feed_ms = millis();
  s_serial++;
  // A result that was still showing belongs to the cards before this feed.
  if (s_action_state == SAS_OK || s_action_state == SAS_FAILED) s_action_state = SAS_IDLE;
  return true;
}

bool            sidePanelHasFeed()    { return s_has_feed; }
const SideFeed& sidePanelFeed()       { return s_feed; }
uint32_t        sidePanelFeedSerial() { return s_serial; }
uint32_t        sidePanelFeedAgeMs()  { return s_has_feed ? millis() - s_feed_ms : 0; }

bool sidePanelStale() {
  return s_has_feed && sidePanelFeedAgeMs() > s_feed.ttl_s * 1000UL;
}

bool sidePanelActionStart(uint8_t item) {
  loadSource();
  if (s_action_state == SAS_SENDING) return false;
  if (!s_has_feed || item >= s_feed.count || !s_feed.items[item].has_action) return false;
  if (!wifi_ok || !s_source[0]) return false;

  ActionJob* job = new (std::nothrow) ActionJob;
  if (!job) return false;
  snprintf(job->url, sizeof(job->url), "http://%s:%u%s", s_source, (unsigned)s_feed.port,
           s_feed.items[item].path);
  s_action_item  = item;
  s_action_code  = 0;
  s_action_state = SAS_SENDING;
  if (xTaskCreatePinnedToCore(actionTask, "side_action", ACTION_STACK_BYTES, job,
                              ACTION_PRIORITY, nullptr, ACTION_CORE) != pdPASS) {
    delete job;
    s_action_code  = -1;
    s_action_state = SAS_FAILED;
    return false;
  }
  return true;
}

SideActionState sidePanelActionState() { return s_action_state; }
uint8_t         sidePanelActionItem()  { return s_action_item; }
int             sidePanelActionCode()  { return s_action_code; }

void sidePanelActionClear() {
  if (s_action_state != SAS_SENDING) s_action_state = SAS_IDLE;
}

#endif  // BOARD_TAB5
