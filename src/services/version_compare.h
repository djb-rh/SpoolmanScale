#pragma once

#include <stdint.h>

// Turn a firmware tag such as "v0.6.0-beta.4" into a number that can be
// compared with >. Shared by the manual check on the GitHub OTA screen and by
// the background check, so both agree on what counts as newer.
uint64_t parseVersion(const char* v);

// Whether a tag names a build for the board this firmware was compiled for.
// A port's builds carry its mark ("-tab5.N") and nothing else may be offered
// to or flashed onto that board: an image for another chip looks like any
// other release until it is written. The original board takes every tag
// without such a mark.
bool versionIsForThisBoard(const char* v);
