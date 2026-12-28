#ifndef KEYS_H
#define KEYS_H

#include <stdint.h>

#include "bool.h"
#include "fmath.h"

#ifdef __OSCAR64__
#include <c64/keyboard.h>
#else
enum KeyScanCode {
  KSCAN_SPACE,
  KSCAN_1,
  KSCAN_2,
  KSCAN_3,
  KSCAN_4,
  KSCAN_A,
  KSCAN_B,
  KSCAN_C,
  KSCAN_D,
  KSCAN_E,
  KSCAN_F,
  KSCAN_G,
  KSCAN_H,
  KSCAN_I,
  KSCAN_J,
  KSCAN_K,
  KSCAN_L,
  KSCAN_M,
  KSCAN_N,
  KSCAN_P,
  KSCAN_Q,
  KSCAN_R,
  KSCAN_S,
  KSCAN_T,
  KSCAN_V,
  KSCAN_PLUS,
  KSCAN_MINUS,
  KSCAN_RETURN,
  KSCAN_CONTROL,
};

inline void keyb_poll() {}
inline void keys_poll() {}
inline bool key_pressed(enum KeyScanCode key) { return false; }
inline bool keys_pressed(enum KeyScanCode key) { return false; }
#endif

// Port 2 joystick bits (active-high, updated by keys_poll()).
static const uint8_t kJoyUp = 0x01;
static const uint8_t kJoyDown = 0x02;
static const uint8_t kJoyLeft = 0x04;
static const uint8_t kJoyRight = 0x08;
static const uint8_t kJoyFire = 0x10;
extern uint8_t joy2_state;

#ifdef __OSCAR64__
// keyb_poll() without the parts nothing here reads: it fills keyb_matrix the
// same way, but does not decode the last new key into keyb_key, which is most
// of oscar64's routine. Also reads Port 2 joystick into joy2_state. A joystick
// held in port 1 still leaves the matrix alone, as there.
void keys_poll(void);
#endif

#ifdef __OSCAR64__
// key_pressed() for a scan code that is not a constant. oscar64's own shifts
// 1 by the code's low bits, and that shift pulls in its bitshift table.
// Called, not inlined: written out at every key table's loop it was ~20 B a
// time, and the keys are polled a few times a frame at most.
bool keys_pressed(enum KeyScanCode key);
#endif

// Which of the `count` scan codes in `keys` are down, entry i as bit i (so
// `count` is at most 8). The menu's keys, the flight loop's toggles and the
// help screen's keys all go through it, rather than each writing it out.
uint8_t keys_scan(const uint8_t *keys, uint8_t count);

// Returns which bits of `current` were not set in `*prev` (i.e. the keys
// that transitioned from released to pressed since the last call), and
// updates `*prev` to `current`. Shared by every screen that has toggle keys
// (menu selection, pause, debug view, map, help, ...) so they act once per
// key press instead of once per polled frame while the key is held.
uint8_t keys_edges(uint8_t current, uint8_t *prev);

// Polls the keyboard until `key` is no longer pressed. Used after handling
// a momentary key (map, help, quit) so the same press isn't seen again on
// the next loop iteration.
void keys_wait_release(enum KeyScanCode key);

#pragma compile("keys.cc")

#endif