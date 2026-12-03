#pragma once

#include <WebServer.h>

// The side panel's routes (services/side_panel.h), on boards that have the
// column:
//
//   POST /api/panel          the feed. Not behind a gate of the web
//                            interface: it answers the one address stored as
//                            the panel's source and nobody else, and only a
//                            request no browser page sent.
//   GET  /api/panel/source   which address that is, and how old the feed is
//   POST /api/panel/source   sets it (text/plain, dotted IPv4; empty = off)
//   GET  /api/panel.bmp      the column as it is drawn right now
//   POST /api/panel/tap      a tap at ?x=&y= in the column, for testing
void registerSidePanelRoutes(WebServer& srv);
