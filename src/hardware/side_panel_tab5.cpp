// The Tab5's side column: 320x720 of the panel that the doubled 480x320
// interface leaves free, drawn here at the panel's own resolution with
// M5GFX. Cards come from services/side_panel.h.
//
// The whole column is drawn into a picture in PSRAM and pushed to the panel in
// one go, only when something changed. A card says what it means in words and
// with a mark of its own shape (tick in a circle, exclamation mark in a
// triangle, cross in a square, i in a ring), so nothing depends on telling
// colours apart.
#if defined(BOARD_TAB5)

#include "hardware/side_panel_view.h"

#include <M5Unified.h>
#include <string.h>

#include "services/side_panel.h"

namespace {

constexpr int PAD        = 12;    // column edge to card
constexpr int HEADER_H   = 54;
constexpr int FOOTER_H   = 40;
constexpr int CARD_GAP   = 10;
constexpr int CARD_PAD   = 12;
constexpr int CARD_R     = 10;
constexpr int MARK_PX    = 32;
constexpr int TITLE_H    = 42;
constexpr int LINE_H     = 30;
constexpr int TEXT_LINES = 2;
constexpr int BTN_GAP    = 10;
constexpr int BTN_H      = 88;    // 7.5 mm on this panel: a fingertip
constexpr int MORE_H     = 64;
constexpr int LINE_CHARS   = 80;

constexpr uint32_t ARM_MS       = 5000;    // how long "tap again" waits
constexpr uint32_t RESULT_MS    = 4000;    // how long "Done" or "Failed" stays
constexpr uint32_t PAGE_BACK_MS = 20000;   // then the first page comes back
constexpr uint32_t MS_PER_MIN   = 60000;

const lgfx::IFont* const FONT_TITLE = &fonts::FreeSansBold18pt7b;
const lgfx::IFont* const FONT_BOLD  = &fonts::FreeSansBold12pt7b;
const lgfx::IFont* const FONT_TEXT  = &fonts::FreeSans12pt7b;
const lgfx::IFont* const FONT_SMALL = &fonts::FreeSans9pt7b;

M5Canvas canvas(&M5.Display);
bool     ready = false;
bool     dirty = true;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return canvas.color565(r, g, b); }

struct Palette {
  uint16_t bg, card, line, text, dim, ok, warn, alert, info;
  uint16_t btn, btn_down, btn_arm, btn_busy, on_light, on_dark;
};
Palette pal;

void paletteInit() {
  pal.bg       = rgb(10, 13, 18);
  pal.card     = rgb(27, 34, 44);
  pal.line     = rgb(58, 70, 86);
  pal.text     = rgb(238, 241, 245);
  pal.dim      = rgb(158, 168, 180);
  pal.ok       = rgb(52, 199, 110);
  pal.warn     = rgb(245, 176, 36);
  pal.alert    = rgb(236, 82, 76);
  pal.info     = rgb(96, 165, 235);
  pal.btn      = rgb(40, 108, 204);
  pal.btn_down = rgb(96, 158, 240);
  pal.btn_arm  = rgb(245, 176, 36);
  pal.btn_busy = rgb(74, 84, 98);
  pal.on_light = rgb(16, 20, 26);     // text on a light fill
  pal.on_dark  = rgb(255, 255, 255);  // text on a dark fill
}

// Where a finger can land.
enum TargetKind : uint8_t { TARGET_BUTTON = 1, TARGET_MORE };
struct Target {
  int16_t x, y, w, h;
  uint8_t kind;
  uint8_t item;
};
Target  targets[SIDE_ITEMS_MAX + 1];
uint8_t target_count = 0;

bool    touching = false;
int     touch_x = 0, touch_y = 0;
int8_t  pressed = -1;                  // index into targets

int8_t   armed_item = -1;              // waiting for its second tap
uint32_t armed_ms = 0;
char     armed_path[SIDE_PATH_MAX] = "";

uint8_t  page = 0;
uint8_t  page_count = 1;
uint32_t page_ms = 0;

uint32_t        seen_serial = 0;
SideActionState seen_action = SAS_IDLE;
uint32_t        result_ms = 0;
uint32_t        seen_minutes = 0;
bool            seen_stale = false;

// ── Text ─────────────────────────────────────────────────────

// in, or as much of it as fits max_w with three dots after it.
void fitText(const lgfx::IFont* font, const char* in, int max_w, char* out, size_t out_size) {
  canvas.setFont(font);
  strlcpy(out, in, out_size);
  if (canvas.textWidth(out) <= max_w) return;
  size_t len = strlen(out);
  while (len > 0) {
    len--;
    while (len > 0 && out[len - 1] == ' ') len--;
    if (len + 4 > out_size) continue;
    strcpy(out + len, "...");
    if (canvas.textWidth(out) <= max_w) return;
  }
  out[0] = '\0';
}

// The whole words of text that fit max_w, copied to line (LINE_CHARS bytes).
// Returns where the next line begins: text itself when not even the first
// word fitted.
const char* takeLine(const lgfx::IFont* font, const char* text, int max_w, char* line) {
  canvas.setFont(font);
  line[0] = '\0';
  const char* line_end = text;
  const char* scan = text;
  while (*scan) {
    const char* word_end = scan;
    while (*word_end && *word_end != ' ') word_end++;
    const size_t taken = (size_t)(word_end - text);
    if (taken >= LINE_CHARS) break;
    char trial[LINE_CHARS];
    memcpy(trial, text, taken);
    trial[taken] = '\0';
    if (canvas.textWidth(trial) > max_w) break;
    strcpy(line, trial);
    line_end = word_end;
    scan = word_end;
    while (*scan == ' ') scan++;
  }
  if (line_end == text) return text;
  while (*line_end == ' ') line_end++;
  return line_end;
}

// in broken at spaces into at most TEXT_LINES lines of max_w. What does not
// fit ends in three dots; a single word wider than the line is cut the same
// way. Returns how many lines there are.
int wrapText(const lgfx::IFont* font, const char* in, int max_w, char out[TEXT_LINES][LINE_CHARS]) {
  int lines = 0;
  const char* rest = in;
  while (*rest == ' ') rest++;
  while (*rest && lines < TEXT_LINES) {
    char line[LINE_CHARS];
    const char* next = takeLine(font, rest, max_w, line);
    const bool last_line = (lines == TEXT_LINES - 1);
    if (next == rest || (last_line && *next)) {
      // Nothing fitted whole, or there is more text than lines: this line
      // takes everything that is left and is cut to fit.
      fitText(font, rest, max_w, out[lines], LINE_CHARS);
      return lines + 1;
    }
    strcpy(out[lines++], line);
    rest = next;
  }
  return lines;
}

void drawText(const lgfx::IFont* font, uint16_t color, int x, int y, const char* text,
              lgfx::textdatum_t datum = lgfx::top_left) {
  canvas.setFont(font);
  canvas.setTextColor(color);
  canvas.setTextDatum(datum);
  canvas.drawString(text, x, y);
}

// ── Marks ────────────────────────────────────────────────────

void thickLine(int x0, int y0, int x1, int y1, uint16_t color) {
  for (int d = -1; d <= 1; d++) {
    canvas.drawLine(x0 + d, y0, x1 + d, y1, color);
    canvas.drawLine(x0, y0 + d, x1, y1 + d, color);
  }
}

// The mark of a level, MARK_PX square with its top left corner at x, y.
void drawMark(SideLevel level, int x, int y) {
  const int c = MARK_PX / 2;
  const int cx = x + c, cy = y + c;
  switch (level) {
    case SIDE_OK:
      canvas.fillCircle(cx, cy, c - 1, pal.ok);
      thickLine(cx - 8, cy, cx - 3, cy + 6, pal.on_light);
      thickLine(cx - 3, cy + 6, cx + 8, cy - 6, pal.on_light);
      break;
    case SIDE_WARN:
      canvas.fillTriangle(cx, y + 1, x, y + MARK_PX - 2, x + MARK_PX - 1, y + MARK_PX - 2, pal.warn);
      canvas.fillRect(cx - 2, y + 11, 4, 10, pal.on_light);
      canvas.fillRect(cx - 2, y + 24, 4, 4, pal.on_light);
      break;
    case SIDE_ALERT:
      canvas.fillRoundRect(x + 1, y + 1, MARK_PX - 2, MARK_PX - 2, 5, pal.alert);
      thickLine(cx - 7, cy - 7, cx + 7, cy + 7, pal.on_dark);
      thickLine(cx - 7, cy + 7, cx + 7, cy - 7, pal.on_dark);
      break;
    case SIDE_INFO:
    default:
      canvas.fillCircle(cx, cy, c - 1, pal.info);
      canvas.fillCircle(cx, cy, c - 4, pal.card);
      canvas.fillRect(cx - 2, cy - 8, 4, 4, pal.info);
      canvas.fillRect(cx - 2, cy - 2, 4, 10, pal.info);
      break;
  }
}

// ── Layout ───────────────────────────────────────────────────

constexpr int CARD_W  = SIDE_COL_W - 2 * PAD;
constexpr int INNER_W = CARD_W - 2 * CARD_PAD;
constexpr int LIST_Y  = HEADER_H;
constexpr int LIST_AREA_H  = SIDE_COL_H - HEADER_H - FOOTER_H;

int itemHeight(const SideItem& item) {
  int h = CARD_PAD + TITLE_H;
  if (item.text[0]) {
    char lines[TEXT_LINES][LINE_CHARS];
    h += wrapText(FONT_TEXT, item.text, INNER_W, lines) * LINE_H;
  }
  if (item.sub[0]) h += LINE_H;
  if (item.has_action) h += BTN_GAP + BTN_H;
  return h + CARD_PAD;
}

// The first item of every page. One page when everything fits; otherwise each
// page leaves room for the bar that turns to the next.
uint8_t page_start[SIDE_ITEMS_MAX + 1];

void paginate(const SideFeed& feed) {
  int total = 0;
  for (uint8_t i = 0; i < feed.count; i++) total += itemHeight(feed.items[i]) + CARD_GAP;
  page_count = 1;
  page_start[0] = 0;
  page_start[1] = feed.count;
  if (total - CARD_GAP <= LIST_AREA_H) return;

  const int room = LIST_AREA_H - MORE_H - CARD_GAP;
  page_count = 0;
  uint8_t i = 0;
  while (i < feed.count) {
    page_start[page_count++] = i;
    int used = 0;
    // At least one card a page, even one taller than the page.
    do {
      used += itemHeight(feed.items[i]) + CARD_GAP;
      i++;
    } while (i < feed.count && used + itemHeight(feed.items[i]) <= room);
  }
  page_start[page_count] = feed.count;
}

void addTarget(int x, int y, int w, int h, TargetKind kind, uint8_t item) {
  if (target_count >= sizeof(targets) / sizeof(targets[0])) return;
  targets[target_count++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)kind, item};
}

int8_t hitTarget(int x, int y) {
  for (uint8_t i = 0; i < target_count; i++) {
    const Target& t = targets[i];
    if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) return (int8_t)i;
  }
  return -1;
}

bool isPressed(TargetKind kind, uint8_t item) {
  return pressed >= 0 && targets[pressed].kind == kind && targets[pressed].item == item;
}

// ── Drawing ──────────────────────────────────────────────────

void drawButton(const SideItem& item, uint8_t index, int x, int y) {
  const SideActionState action = sidePanelActionState();
  const bool mine = (sidePanelActionItem() == index);
  uint16_t fill = pal.btn, ink = pal.on_dark;
  char label[SIDE_LABEL_MAX + 16];
  strlcpy(label, item.label, sizeof(label));

  if (action == SAS_SENDING && mine) {
    fill = pal.btn_busy;
    strlcpy(label, "Sending...", sizeof(label));
  } else if (action == SAS_OK && mine) {
    fill = pal.ok; ink = pal.on_light;
    strlcpy(label, "Done", sizeof(label));
  } else if (action == SAS_FAILED && mine) {
    fill = pal.alert;
    const int code = sidePanelActionCode();
    if (code > 0) snprintf(label, sizeof(label), "Failed (%d)", code);
    else          strlcpy(label, "Failed, no answer", sizeof(label));
  } else if (armed_item == (int8_t)index) {
    fill = pal.btn_arm; ink = pal.on_light;
    strlcpy(label, "Sure? Tap again", sizeof(label));
  } else if (isPressed(TARGET_BUTTON, index)) {
    fill = pal.btn_down; ink = pal.on_light;
  }

  canvas.fillRoundRect(x, y, INNER_W, BTN_H, CARD_R, fill);
  char fitted[SIDE_LABEL_MAX + 16];
  fitText(FONT_BOLD, label, INNER_W - 16, fitted, sizeof(fitted));
  drawText(FONT_BOLD, ink, x + INNER_W / 2, y + BTN_H / 2, fitted, lgfx::middle_center);
  addTarget(x, y, INNER_W, BTN_H, TARGET_BUTTON, index);
}

int drawItem(const SideItem& item, uint8_t index, int y) {
  const int h = itemHeight(item);
  const int x = PAD;
  canvas.fillRoundRect(x, y, CARD_W, h, CARD_R, pal.card);
  canvas.drawRoundRect(x, y, CARD_W, h, CARD_R, pal.line);

  int cy = y + CARD_PAD;
  const int tx = x + CARD_PAD;
  drawMark(item.level, tx, cy + (TITLE_H - MARK_PX) / 2 - 3);
  char line[LINE_CHARS];
  fitText(FONT_TITLE, item.title, INNER_W - MARK_PX - 10, line, sizeof(line));
  drawText(FONT_TITLE, pal.text, tx + MARK_PX + 10, cy + TITLE_H / 2 - 3, line, lgfx::middle_left);
  cy += TITLE_H;

  if (item.text[0]) {
    char lines[TEXT_LINES][LINE_CHARS];
    const int n = wrapText(FONT_TEXT, item.text, INNER_W, lines);
    for (int i = 0; i < n; i++) {
      drawText(FONT_TEXT, pal.text, tx, cy + LINE_H / 2, lines[i], lgfx::middle_left);
      cy += LINE_H;
    }
  }
  if (item.sub[0]) {
    fitText(FONT_TEXT, item.sub, INNER_W, line, sizeof(line));
    drawText(FONT_TEXT, pal.dim, tx, cy + LINE_H / 2, line, lgfx::middle_left);
    cy += LINE_H;
  }
  if (item.has_action) drawButton(item, index, tx, cy + BTN_GAP);
  return h;
}

// A heading and a few lines of plain text where the cards would be, for the
// states that have none.
void drawNotice(const char* head, const char* body) {
  const int max_w = SIDE_COL_W - 2 * PAD - 8;
  int y = LIST_Y + 24;
  drawText(FONT_BOLD, pal.text, PAD + 4, y, head);
  y += 40;
  const char* rest = body;
  while (*rest && y < SIDE_COL_H - FOOTER_H - LINE_H) {
    char line[LINE_CHARS];
    const char* next = takeLine(FONT_TEXT, rest, max_w, line);
    if (next == rest) {                  // one word too wide for the column
      fitText(FONT_TEXT, rest, max_w, line, sizeof(line));
      drawText(FONT_TEXT, pal.dim, PAD + 4, y, line);
      return;
    }
    drawText(FONT_TEXT, pal.dim, PAD + 4, y, line);
    y += LINE_H;
    rest = next;
  }
}

void drawFooter() {
  const int y = SIDE_COL_H - FOOTER_H;
  canvas.drawFastHLine(PAD, y, SIDE_COL_W - 2 * PAD, pal.line);
  if (!sidePanelHasFeed()) return;
  const uint32_t minutes = sidePanelFeedAgeMs() / MS_PER_MIN;
  char text[48];
  if (sidePanelStale()) {
    drawMark(SIDE_WARN, PAD, y + (FOOTER_H - MARK_PX) / 2 + 1);
    snprintf(text, sizeof(text), "No update for %u min", (unsigned)minutes);
    drawText(FONT_TEXT, pal.text, PAD + MARK_PX + 8, y + FOOTER_H / 2 + 1, text, lgfx::middle_left);
    return;
  }
  if (minutes == 0) strlcpy(text, "Updated just now", sizeof(text));
  else              snprintf(text, sizeof(text), "Updated %u min ago", (unsigned)minutes);
  drawText(FONT_SMALL, pal.dim, PAD + 4, y + FOOTER_H / 2 + 1, text, lgfx::middle_left);
}

void draw() {
  target_count = 0;
  canvas.fillSprite(pal.bg);
  canvas.fillRect(0, 0, 2, SIDE_COL_H, pal.line);       // the edge to the interface

  const bool has_feed = sidePanelHasFeed();
  const SideFeed& feed = sidePanelFeed();
  const char* title = (has_feed && feed.title[0]) ? feed.title : "Side panel";
  char head[SIDE_TITLE_MAX + 4];
  fitText(FONT_BOLD, title, SIDE_COL_W - 2 * PAD - 70, head, sizeof(head));
  drawText(FONT_BOLD, pal.dim, PAD + 4, HEADER_H / 2, head, lgfx::middle_left);

  if (!sidePanelSource()[0]) {
    drawNotice("Not set up",
               "Give the scale the address that may fill this column: "
               "POST /api/panel/source on its web interface.");
  } else if (!has_feed) {
    char body[96];
    snprintf(body, sizeof(body), "Waiting for the first update from %s.", sidePanelSource());
    drawNotice("Nothing yet", body);
  } else if (feed.count == 0) {
    drawNotice("All clear", "Nothing needs attention.");
  } else {
    paginate(feed);
    if (page >= page_count) page = 0;
    if (page_count > 1) {
      char pages[12];
      snprintf(pages, sizeof(pages), "%u/%u", (unsigned)page + 1, (unsigned)page_count);
      drawText(FONT_BOLD, pal.dim, SIDE_COL_W - PAD - 4, HEADER_H / 2, pages, lgfx::middle_right);
    }
    int y = LIST_Y;
    for (uint8_t i = page_start[page]; i < page_start[page + 1]; i++) {
      y += drawItem(feed.items[i], i, y) + CARD_GAP;
    }
    if (page_count > 1) {
      const int my = SIDE_COL_H - FOOTER_H - MORE_H - CARD_GAP / 2;
      const bool down = isPressed(TARGET_MORE, 0);
      canvas.fillRoundRect(PAD, my, CARD_W, MORE_H, CARD_R, down ? pal.btn_down : pal.card);
      canvas.drawRoundRect(PAD, my, CARD_W, MORE_H, CARD_R, pal.line);
      const unsigned elsewhere = feed.count - (page_start[page + 1] - page_start[page]);
      char more[32];
      snprintf(more, sizeof(more), "%u more  >", elsewhere);
      drawText(FONT_BOLD, down ? pal.on_light : pal.text, SIDE_COL_W / 2, my + MORE_H / 2, more,
               lgfx::middle_center);
      addTarget(PAD, my, CARD_W, MORE_H, TARGET_MORE, 0);
    }
  }
  drawFooter();
  canvas.pushSprite(SIDE_COL_X, 0);
  dirty = false;
}

void fire(const Target& target) {
  if (target.kind == TARGET_MORE) {
    page = (uint8_t)((page + 1) % page_count);
    page_ms = millis();
    return;
  }
  const SideFeed& feed = sidePanelFeed();
  if (target.item >= feed.count) return;
  const SideItem& item = feed.items[target.item];
  if (sidePanelActionState() == SAS_SENDING) return;
  if (item.confirm && armed_item != (int8_t)target.item) {
    armed_item = (int8_t)target.item;
    armed_ms = millis();
    strlcpy(armed_path, item.path, sizeof(armed_path));
    return;
  }
  armed_item = -1;
  sidePanelActionClear();
  sidePanelActionStart(target.item);
}

}  // namespace

bool sidePanelViewBegin() {
  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(SIDE_COL_W, SIDE_COL_H)) {
    Serial.println("Side panel: no memory for the column");
    return false;
  }
  paletteInit();
  ready = true;
  seen_serial = sidePanelFeedSerial();
  draw();
  return true;
}

void sidePanelViewTick() {
  if (!ready) return;
  const uint32_t now = millis();

  const uint32_t serial = sidePanelFeedSerial();
  if (serial != seen_serial) {
    seen_serial = serial;
    dirty = true;
    // A button waiting for its second tap keeps waiting only while the card
    // under it is still the one that was tapped.
    const SideFeed& feed = sidePanelFeed();
    if (armed_item >= 0 && (!sidePanelHasFeed() || armed_item >= (int8_t)feed.count ||
                            strcmp(feed.items[armed_item].path, armed_path) != 0)) {
      armed_item = -1;
    }
  }
  if (armed_item >= 0 && now - armed_ms > ARM_MS) {
    armed_item = -1;
    dirty = true;
  }

  const SideActionState action = sidePanelActionState();
  if (action != seen_action) {
    seen_action = action;
    result_ms = now;
    dirty = true;
    if (action == SAS_FAILED) {
      Serial.printf("Side panel: button request failed, code %d\n", sidePanelActionCode());
    }
  }
  if ((action == SAS_OK || action == SAS_FAILED) && now - result_ms > RESULT_MS) {
    sidePanelActionClear();
  }

  const uint32_t minutes = sidePanelFeedAgeMs() / MS_PER_MIN;
  const bool stale = sidePanelStale();
  if (minutes != seen_minutes || stale != seen_stale) {
    seen_minutes = minutes;
    seen_stale = stale;
    dirty = true;
  }
  if (page > 0 && now - page_ms > PAGE_BACK_MS) {
    page = 0;
    dirty = true;
  }
  if (dirty) draw();
}

void sidePanelViewTouch(bool down, int x, int y) {
  if (!ready) return;
  if (down) {
    touch_x = x;
    touch_y = y;
    if (!touching) {
      touching = true;
      pressed = hitTarget(x, y);
      if (pressed >= 0) dirty = true;
    }
    return;
  }
  if (!touching) return;
  touching = false;
  if (pressed < 0) return;
  // A finger that slid off the button before lifting has changed its mind.
  if (hitTarget(touch_x, touch_y) == pressed) fire(targets[pressed]);
  pressed = -1;
  dirty = true;
}

bool sidePanelViewRow(int y, uint8_t* bgr) {
  if (!ready || y < 0 || y >= SIDE_COL_H) return false;
  for (int x = 0; x < SIDE_COL_W; x++) {
    const auto c = canvas.readPixelRGB(x, y);
    bgr[3 * x]     = c.b;
    bgr[3 * x + 1] = c.g;
    bgr[3 * x + 2] = c.r;
  }
  return true;
}

#endif  // BOARD_TAB5
