#if defined(BOARD_TAB5)

#include "web/web_side_panel.h"

#include <Arduino.h>

#include "hardware/sd_logger.h"
#include "hardware/side_panel_view.h"
#include "services/ota_state.h"
#include "services/side_panel.h"
#include "web/web_access.h"

namespace {

constexpr char     GATE_LABEL[]     = "Side panel";
constexpr uint32_t REFUSAL_LOG_MS   = 60000;
constexpr int      BMP_HEADER_BYTES = 54;
constexpr int      BMP_BITS         = 24;

void sendFeedReply(WebServer& srv) {
  if (gh_flash_active) {
    srv.send(503, "text/plain", "flashing");
    return;
  }
  // A scale with no source set has no such endpoint.
  if (!sidePanelSource()[0]) {
    srv.send(404, "text/plain", "Not found");
    return;
  }
  // The source is a server, not a page: a request with an Origin comes from a
  // browser, where any site could have sent it.
  const IPAddress from = srv.client().remoteIP();
  if (srv.hasHeader("Origin") || !sidePanelSourceIs(from)) {
    static uint32_t last_ms = 0;
    if (!last_ms || millis() - last_ms > REFUSAL_LOG_MS) {
      last_ms = millis() ? millis() : 1;
      logSDf("Web: side panel feed refused from %s", from.toString().c_str());
    }
    srv.send(403, "text/plain", "This address may not feed the side panel");
    return;
  }
  const String body = srv.arg("plain");
  if (body.length() > SIDE_FEED_MAX_BYTES) {
    srv.send(413, "text/plain", "Feed too large");
    return;
  }
  char err[80];
  if (!sidePanelFeedJson(body.c_str(), err, sizeof(err))) {
    srv.send(400, "text/plain", err);
    return;
  }
  srv.send(200, "application/json", "{\"ok\":true}");
}

String sourceJson() {
  String json = "{\"source\":\"";
  json += sidePanelSource();
  json += "\",\"feed\":";
  json += sidePanelHasFeed() ? "true" : "false";
  json += ",\"age_s\":";
  json += String(sidePanelFeedAgeMs() / 1000UL);
  json += ",\"stale\":";
  json += sidePanelStale() ? "true" : "false";
  json += ",\"items\":";
  json += String(sidePanelHasFeed() ? sidePanelFeed().count : 0);
  json += "}";
  return json;
}

void putLe32(uint8_t* at, uint32_t value) {
  at[0] = (uint8_t)value;
  at[1] = (uint8_t)(value >> 8);
  at[2] = (uint8_t)(value >> 16);
  at[3] = (uint8_t)(value >> 24);
}

// Rows leave one at a time, like the display screenshot: the whole picture is
// 690 kB.
void sendBmp(WebServer& srv) {
  static uint8_t row[SIDE_ROW_BYTES];
  if (!sidePanelViewRow(0, row)) {
    srv.send(503, "text/plain", "No side panel picture");
    return;
  }
  const uint32_t pixels = (uint32_t)SIDE_ROW_BYTES * SIDE_COL_H;
  uint8_t header[BMP_HEADER_BYTES] = {0};
  header[0] = 'B';
  header[1] = 'M';
  putLe32(header + 2, BMP_HEADER_BYTES + pixels);
  putLe32(header + 10, BMP_HEADER_BYTES);
  putLe32(header + 14, 40);                       // BITMAPINFOHEADER
  putLe32(header + 18, SIDE_COL_W);
  putLe32(header + 22, (uint32_t)(-SIDE_COL_H));  // negative: rows run top down
  header[26] = 1;                                 // planes
  header[28] = BMP_BITS;
  putLe32(header + 34, pixels);

  srv.sendHeader("Cache-Control", "no-store");
  srv.setContentLength(BMP_HEADER_BYTES + pixels);
  srv.send(200, "image/bmp", "");
  srv.sendContent((const char*)header, sizeof(header));
  for (int y = 0; y < SIDE_COL_H; y++) {
    if (!sidePanelViewRow(y, row)) break;
    srv.sendContent((const char*)row, sizeof(row));
  }
}

}  // namespace

void registerSidePanelRoutes(WebServer& srv) {
  srv.on("/api/panel", HTTP_POST, [&srv]() { sendFeedReply(srv); });

  srv.on("/api/panel/source", HTTP_GET, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, GATE_LABEL)) return;
    srv.send(200, "application/json", sourceJson());
  });

  srv.on("/api/panel/source", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_CONFIG, GATE_LABEL)) return;
    String ip = srv.arg("plain");
    ip.trim();
    if (!sidePanelSetSource(ip.c_str())) {
      srv.send(400, "text/plain", "Not an IPv4 address");
      return;
    }
    logSDf("Web: side panel source set to '%s'", sidePanelSource());
    srv.send(200, "application/json", sourceJson());
  });

  // A tap in the column without a finger, at x and y in the column's own
  // coordinates: for testing a feed's buttons from a desk. It does what a
  // hand at the scale can do and no more, and sits with the other
  // maintenance routes.
  srv.on("/api/panel/tap", HTTP_POST, [&srv]() {
    if (!webRequire(srv, GATE_MAINT, GATE_LABEL)) return;
    const int x = srv.arg("x").toInt();
    const int y = srv.arg("y").toInt();
    if (x < 0 || x >= SIDE_COL_W || y < 0 || y >= SIDE_COL_H) {
      srv.send(400, "text/plain", "Outside the column");
      return;
    }
    sidePanelViewTouch(true, x, y);
    sidePanelViewTouch(false, 0, 0);
    srv.send(200, "application/json", "{\"ok\":true}");
  });

  // A picture of the screen, so it sits where the display screenshot does.
  srv.on("/api/panel.bmp", HTTP_GET, [&srv]() {
    if (!webRequire(srv, GATE_MAINT, GATE_LABEL)) return;
    sendBmp(srv);
  });
}

#endif  // BOARD_TAB5
