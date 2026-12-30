#ifndef LANDMARKS_H
#define LANDMARKS_H

#include <stdint.h>

#ifdef __ENABLE_LANDMARKS__

// Builds the landmark sprite bitmaps (4 solid runway centerline dots + 8
// medium-short tree trunks) in the $D000-$D2FF RAM window under I/O. Called
// from sprites_init() on every entry to flight and return from map/help.
void landmarks_init(void);

// Offers visible runway centerline dots and low-altitude scattered trees to
// the viewport sprite stack. Call between sprites_stack_reset() and
// sprites_stack_commit().
void landmarks_add_candidates(void);

#pragma compile("landmarks.cc")

#else

inline void landmarks_init(void) {}
inline void landmarks_add_candidates(void) {}

#endif

#endif
