#pragma once

#include <Arduino.h>
#include <IPAddress.h>
#include <stdint.h>

// ============================================================
//  SIDE PANEL
//
//  A board whose screen is wider than the 480x320 interface has a column left
//  over (see display_tab5.cpp). This is what goes into it: a short list of
//  cards that another machine on the network keeps up to date, each with a
//  mark, a title, a line or two of text and, where it wants one, a button.
//
//  The scale knows nothing about what the cards mean. A home automation
//  server pushes them (POST /api/panel, see web/web_side_panel.cpp) and decides
//  what is worth showing: a printer bed that still has a print on it, a spool
//  that is running low. A button, when pressed, sends an empty POST back to
//  the machine the cards came from, to a path that came with the card.
//
//  One address may feed the panel, stored on the scale. Nothing is accepted
//  from anywhere else, and a button can only ever call that same address, so
//  a feed cannot point the scale at a third machine.
//
//  Loop task only, except where it says otherwise.
// ============================================================

#define SIDE_ITEMS_MAX   12
#define SIDE_TITLE_MAX   28
#define SIDE_TEXT_MAX    72
#define SIDE_LABEL_MAX   28
#define SIDE_PATH_MAX    160
// How long a feed counts as current when it does not say so itself.
#define SIDE_TTL_DEFAULT_S  180
// The largest body /api/panel reads.
#define SIDE_FEED_MAX_BYTES 8192

enum SideLevel : uint8_t { SIDE_INFO = 0, SIDE_OK, SIDE_WARN, SIDE_ALERT };

struct SideItem {
  char      title[SIDE_TITLE_MAX];
  char      text[SIDE_TEXT_MAX];
  char      sub[SIDE_TEXT_MAX];
  SideLevel level;
  bool      has_action;
  bool      confirm;                 // the button asks for a second tap
  char      label[SIDE_LABEL_MAX];
  char      path[SIDE_PATH_MAX];     // starts with '/', on the feeding machine
};

struct SideFeed {
  char     title[SIDE_TITLE_MAX];
  uint16_t port;                     // where the buttons call, on the source
  uint32_t ttl_s;
  uint8_t  count;
  SideItem items[SIDE_ITEMS_MAX];
};

// The one address that may feed the panel, as dotted IPv4, "" when none is
// set. Setting "" switches the panel off; anything that is not an IPv4
// address is refused.
const char* sidePanelSource();
bool        sidePanelSetSource(const char* ip);
bool        sidePanelSourceIs(const IPAddress& ip);

// Takes a feed. False with a reason in err when it is not one; the cards on
// screen stay as they were then.
bool sidePanelFeedJson(const char* body, char* err, size_t err_size);

bool            sidePanelHasFeed();
const SideFeed& sidePanelFeed();
// Counts up with every feed taken, so a view knows when to draw again.
uint32_t        sidePanelFeedSerial();
uint32_t        sidePanelFeedAgeMs();
// No feed for longer than the last one said it would stay current.
bool            sidePanelStale();

// A pressed button. The request runs on a task of its own, because a server
// that does not answer would otherwise hold the display for seconds.
enum SideActionState : uint8_t { SAS_IDLE = 0, SAS_SENDING, SAS_OK, SAS_FAILED };

// False when one is already on its way, the item has no action, or there is
// no network to send it over.
bool            sidePanelActionStart(uint8_t item);
SideActionState sidePanelActionState();
uint8_t         sidePanelActionItem();
int             sidePanelActionCode();   // HTTP code, negative when none came
void            sidePanelActionClear();  // back to idle, once the result is shown
