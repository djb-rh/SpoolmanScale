#pragma once

#include <stdint.h>

// The column beside the 480x320 interface on a wide panel, drawn at the
// panel's own resolution. What it shows comes from services/side_panel.h.
// Tab5 only; everything here runs on the loop task.

// Where the column sits on the panel, and its size.
static constexpr int SIDE_COL_X = 960;
static constexpr int SIDE_COL_W = 320;
static constexpr int SIDE_COL_H = 720;

// Once, after the panel is up. False without memory for the column's picture;
// the column then stays black and everything else works.
bool sidePanelViewBegin();

// Every loop pass: draws the column again when something in it changed.
void sidePanelViewTick();

// A finger in the column, in the column's own coordinates. down=false is the
// release, where x and y are not looked at.
void sidePanelViewTouch(bool down, int x, int y);

// One row of the column as it is drawn, for a picture of it: SIDE_COL_W
// pixels, three bytes each, blue first. False when there is no picture.
static constexpr int SIDE_ROW_BYTES = SIDE_COL_W * 3;
bool sidePanelViewRow(int y, uint8_t* bgr);
