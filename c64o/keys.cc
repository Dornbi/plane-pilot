#include "keys.h"

#ifdef __MAX_RAM__
#pragma bss(bss2)
#endif
uint8_t joy2_state;
#ifdef __MAX_RAM__
#pragma bss(bss)
#endif

#ifdef __OSCAR64__
#include <c64/cia.h>

void keys_poll(void) {
  // Read Port 2 joystick with both ports set to input so held keys cannot pull
  // Port A low through Port B.
  cia1.ddrb = 0x00;
  cia1.ddra = 0x00;
  joy2_state = (uint8_t)(~cia1.pra & 0x1f);

  // All rows deselected, so port B reads only a Port 1 joystick — plus any key
  // bridged to a Port A line grounded externally by a Port 2 joystick switch
  // (notably Port 2 Fire on PA4, which shares Row 4 with I/J/K/M).
  cia1.pra = 0xff;
  cia1.ddra = 0xff;
  uint8_t base = cia1.prb;
  if (base == 0xff || joy2_state != 0) {
    uint8_t mask = (uint8_t)~base;
    uint8_t row = 0xfe;
    for (uint8_t i = 0; i < 8; ++i) {
      cia1.pra = row;
      uint8_t val = cia1.prb;
      if (joy2_state != (uint8_t)~row) {
        val |= mask;
      }
      keyb_matrix[i] = val;
      row = (row << 1) | 1;
    }
  }
  cia1.pra = ciaa_pra_def;
}

__noinline bool keys_pressed(enum KeyScanCode key) {
  return !(keyb_matrix[key >> 3] & kBit[key & 7]);
}
#endif

__noinline uint8_t keys_scan(const uint8_t *keys, uint8_t count) {
  uint8_t down = 0;
  while (count != 0) {
    down <<= 1;
    if (keys_pressed((enum KeyScanCode)keys[--count])) {
      down |= 1;
    }
  }
  return down;
}

inline uint8_t keys_edges(uint8_t current, uint8_t *prev) {
  uint8_t edges = current & ~*prev;
  *prev = current;
  return edges;
}

__noinline void keys_wait_release(enum KeyScanCode key) {
  while (keys_pressed(key)) {
    keys_poll();
  }
}
