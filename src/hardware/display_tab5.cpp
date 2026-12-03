// M5Stack Tab5 display: the same interface as display.cpp (WT32-SC01 Plus),
// driven through M5Unified/M5GFX.
//
// The UI is laid out for 480x320 and LVGL still renders exactly that. Every
// strip is drawn on the 1280x720 panel at twice the size, 960x640, against
// the left edge with a black band above and below, and touches are mapped
// back the same way. Each LVGL pixel becomes a 2x2 block, so nothing is
// blurred and no screen has to be laid out again.
//
// The 320 pixels that leaves on the right are the side panel
// (side_panel_tab5.cpp), drawn at the panel's own resolution. A touch belongs
// to whichever of the two it first came down on, until the finger lifts.
#if defined(BOARD_TAB5)

#include "display.h"

#include "app_config.h"
#include "display_power.h"
#include "side_panel_view.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <lvgl.h>
#include <math.h>

#include "ui/touch_feedback.h"

static constexpr int PANEL_W = 1280;
static constexpr int PANEL_H = 720;
static constexpr int SCALE   = 2;
static constexpr int OFF_X   = 0;
static constexpr int OFF_Y   = (PANEL_H - DISPLAY_H_PX * SCALE) / 2;   // 40

static void (*touch_activity_callback)() = nullptr;

// LVGL renders this many lines at a time; each strip is then blown up into
// big_buf (four times the pixels) and handed to the panel in one go.
static constexpr uint32_t DRAW_BUF_LINES = 40;
static lv_disp_draw_buf_t draw_buf;
static uint16_t* big_buf = nullptr;
static char draw_buf_info[16] = "";

const char* displayDrawBufInfo() { return draw_buf_info; }

// RGB565 gamma lift, as on the WT32 build.
static uint8_t  ui_lut5[32];
static uint8_t  ui_lut6[64];
static uint16_t ui_gain = 100;

uint16_t displayGetUiGain() { return ui_gain; }

void displaySetUiGain(uint16_t gamma_x100) {
  if (gamma_x100 < 100) gamma_x100 = 100;
  if (gamma_x100 > 300) gamma_x100 = 300;
  ui_gain = gamma_x100;
  if (ui_gain > 100) {
    const float inv = 100.0f / (float)ui_gain;
    for (int i = 0; i < 32; i++)
      ui_lut5[i] = (uint8_t)lroundf(powf((float)i / 31.0f, inv) * 31.0f);
    for (int i = 0; i < 64; i++)
      ui_lut6[i] = (uint8_t)lroundf(powf((float)i / 63.0f, inv) * 63.0f);
  }
  if (lv_disp_get_default()) lv_obj_invalidate(lv_scr_act());
}

static DisplayFlushStats flush_stats = {0, 0, 0};

DisplayFlushStats displayFlushStatsTake() {
  const DisplayFlushStats taken = flush_stats;
  flush_stats = {0, 0, 0};
  return taken;
}

struct CaptureState {
  DisplayRowSink sink;
  void*          ctx;
  int            next_row;
  bool           ok;
};
static CaptureState* capture = nullptr;

static void captureStrip(const lv_area_t *area, const lv_color_t *color_p, uint32_t w) {
  if (!capture->ok) return;
  if (area->x1 != 0 || (int)w != DISPLAY_W_PX || area->y1 != capture->next_row) {
    capture->ok = false;
    return;
  }
  for (int32_t y = area->y1; y <= area->y2 && capture->ok; y++) {
    const uint16_t* row = (const uint16_t*)&color_p[(y - area->y1) * w];
    capture->ok = capture->sink(row, (int)y, capture->ctx);
  }
  capture->next_row = area->y2 + 1;
}

static void lvgl_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p) {
  const uint32_t flush_start_us = micros();
  const uint32_t w = area->x2 - area->x1 + 1;
  const uint32_t h = area->y2 - area->y1 + 1;
  if (capture) captureStrip(area, color_p, w);

  // Gamma and the 2x blow-up in one pass over the strip.
  const uint16_t* src = (const uint16_t*)color_p;
  const uint32_t bw = w * SCALE;
  for (uint32_t y = 0; y < h; y++) {
    uint16_t* row0 = big_buf + (y * SCALE) * bw;
    uint16_t* row1 = row0 + bw;
    for (uint32_t x = 0; x < w; x++) {
      uint16_t c = src[y * w + x];
      if (ui_gain > 100) {
        c = (uint16_t)((ui_lut5[(c >> 11) & 0x1F] << 11) |
                       (ui_lut6[(c >>  5) & 0x3F] <<  5) |
                       (ui_lut5[ c        & 0x1F]));
      }
      row0[2 * x] = c;
      row0[2 * x + 1] = c;
    }
    memcpy(row1, row0, bw * sizeof(uint16_t));
  }
  M5.Display.startWrite();
  M5.Display.setAddrWindow(OFF_X + area->x1 * SCALE, OFF_Y + area->y1 * SCALE, bw, h * SCALE);
  M5.Display.writePixels((const lgfx::rgb565_t*)big_buf, bw * h * SCALE);
  M5.Display.endWrite();

  const uint32_t flush_us = micros() - flush_start_us;
  if (flush_us > flush_stats.max_us) flush_stats.max_us = flush_us;
  flush_stats.sum_us += flush_us;
  flush_stats.count++;
  lv_disp_flush_ready(drv);
}

bool displayCaptureFrame(DisplayRowSink sink, void* ctx) {
  if (!sink || !lv_disp_get_default()) return false;
  CaptureState state = {sink, ctx, 0, true};
  capture = &state;
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(NULL);
  capture = nullptr;
  return state.ok && state.next_row == DISPLAY_H_PX;
}

static bool (*touch_gesture_hook)(uint8_t points) = nullptr;
static bool touch_held_by_gesture = false;

void displaySetTouchGestureHook(bool (*hook)(uint8_t points)) {
  touch_gesture_hook = hook;
}

static void dropPressForGesture() {
  lv_indev_t* indev = lv_indev_get_act();
  if (!indev) return;
  lv_obj_t* pressed = indev->proc.types.pointer.act_obj;
  if (pressed) lv_obj_clear_state(pressed, LV_STATE_PRESSED);
  lv_indev_wait_release(indev);
}

static constexpr uint8_t TOUCH_POINTS_READ = 2;

// Which half of the panel the finger now down first touched.
enum TouchOwner : uint8_t { TOUCH_NOBODY, TOUCH_UI, TOUCH_SIDE, TOUCH_SIDE_IGNORED };
static TouchOwner touch_owner = TOUCH_NOBODY;

static void lvgl_touch(lv_indev_drv_t *drv, lv_indev_data_t *data) {
  lgfx::touch_point_t tp[TOUCH_POINTS_READ];
  const uint8_t points = M5.Display.getTouch(tp, TOUCH_POINTS_READ);
  const bool gesture = touch_gesture_hook && touch_gesture_hook(points);
  if (gesture && !touch_held_by_gesture) dropPressForGesture();
  touch_held_by_gesture = gesture;
  if (gesture) {
    data->state = LV_INDEV_STATE_REL;
    if (touch_activity_callback) touch_activity_callback();
    return;
  }
  if (points > 0 && touch_owner == TOUCH_NOBODY) {
    if ((int)tp[0].x < SIDE_COL_X) {
      touch_owner = TOUCH_UI;
    } else {
      // A touch on a dark screen only wakes it: nobody presses a button they
      // cannot see.
      touch_owner = displayIsOff() ? TOUCH_SIDE_IGNORED : TOUCH_SIDE;
    }
  }
  if (points > 0 && touch_owner != TOUCH_UI) {
    if (touch_owner == TOUCH_SIDE) {
      sidePanelViewTouch(true, (int)tp[0].x - SIDE_COL_X, (int)tp[0].y);
    }
    data->state = LV_INDEV_STATE_REL;
    if (touch_activity_callback) touch_activity_callback();
    return;
  }
  if (points > 0) {
    // Panel coordinates back to the 480x320 UI. A touch on the border is
    // pinned to the nearest edge, so a finger that slides off a button at the
    // edge does not jump.
    int x = ((int)tp[0].x - OFF_X) / SCALE;
    int y = ((int)tp[0].y - OFF_Y) / SCALE;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= DISPLAY_W_PX) x = DISPLAY_W_PX - 1;
    if (y >= DISPLAY_H_PX) y = DISPLAY_H_PX - 1;
    data->state = LV_INDEV_STATE_PR;
    data->point.x = x;
    data->point.y = y;
    if (touch_activity_callback) touch_activity_callback();
  } else {
    if (touch_owner == TOUCH_SIDE) sidePanelViewTouch(false, 0, 0);
    touch_owner = TOUCH_NOBODY;
    data->state = LV_INDEV_STATE_REL;
  }
}

bool displayHardwareBegin(void (*touch_activity_cb)()) {
  touch_activity_callback = touch_activity_cb;

  auto cfg = M5.config();
  cfg.serial_baudrate = 0;      // main.cpp has already started Serial
  cfg.output_power = false;     // every outgoing rail off; Port A gets its own below
  cfg.internal_imu = false;
  cfg.internal_mic = false;
  cfg.internal_spk = false;
  cfg.external_imu = false;
  cfg.external_rtc = false;
  M5.begin(cfg);
  // Port A's 5 V feeds the RFID2 and the Weight I2C unit.
  M5.Power.setExtOutput(true, m5::ext_PA);

  M5.Display.setRotation(3);   // landscape, as in the other Tab5 projects
  M5.Display.setBrightness(BRIGHT_NORMAL_DEFAULT);
  M5.Display.fillScreen(TFT_BLACK);

  lv_init();
  lv_color_t* buf = (lv_color_t*)heap_caps_malloc(
      DISPLAY_W_PX * DRAW_BUF_LINES * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  big_buf = (uint16_t*)heap_caps_malloc(
      DISPLAY_W_PX * SCALE * DRAW_BUF_LINES * SCALE * sizeof(uint16_t),
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf || !big_buf) {
    Serial.println("Display: no memory for the draw buffers");
    return false;
  }
  snprintf(draw_buf_info, sizeof(draw_buf_info), "psram/%u", (unsigned)DRAW_BUF_LINES);
  lv_disp_draw_buf_init(&draw_buf, buf, NULL, DISPLAY_W_PX * DRAW_BUF_LINES);
  static lv_disp_drv_t disp_drv;
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = DISPLAY_W_PX;
  disp_drv.ver_res = DISPLAY_H_PX;
  disp_drv.flush_cb = lvgl_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  static lv_indev_drv_t indev_drv;
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = lvgl_touch;
  indev_drv.feedback_cb = touchFeedback;
  lv_indev_drv_register(&indev_drv);

  sidePanelViewBegin();

  return true;
}

void displaySetBrightness(uint8_t brightness) {
  M5.Display.setBrightness(brightness);
}

void displayBacklightOff() {
  M5.Display.setBrightness(0);
}

void displayBacklightOn(uint8_t brightness) {
  M5.Display.setBrightness(brightness);
}

// Never called on the Tab5 (display_power.cpp turns the backlight off instead
// of sleeping), but part of the interface.
void displayPrepareDeepSleep() {
  M5.Display.setBrightness(0);
}

#endif  // BOARD_TAB5
