#include "msg.h"

#include <stdint.h>
#include <string.h>

#include "color.h"
#include "mem.h"

// Zero-initialised, so in bss2 (mem.h), which costs the .prg and the main
// region nothing: mem_init() clears it, and nothing uses these before that.
#pragma bss(bss2)
static const char *msg_text;
static uint8_t msg_duration;

// Placement of the message on row 0. Computed once in msg_show() rather than
// per frame, because the sprite hiding test needs it every frame and strlen()
// on a 20 character message is not something to pay for 50 times a second.
static uint8_t msg_col;
static uint8_t msg_len;

uint16_t msg_span_x0;
uint16_t msg_span_x1;

// Span of the color buffer that the last msg_render() overwrote with the
// hires text color. Needs to be restored to a multicolor value, because
// nothing else does: sky and box rendering rewrite the color buffer, but
// ground rendering leaves it alone (ground uses only background registers).
static uint8_t msg_color_col;
static uint8_t msg_color_len;
#pragma bss(bss)

#pragma optimize(push, 0, size, outline)

void msg_clear(void) {
  msg_text = nullptr;
  msg_duration = 0;
}

void msg_show(const char *text, uint8_t duration, bool permanent) {
  if (text == nullptr) {
    return;
  }
  if (msg_text != nullptr && msg_duration == 0 && !permanent) {
    return;
  }
  msg_text = text;
  msg_duration = permanent ? 0 : duration;

  uint8_t len = (uint8_t)strlen(text);
  if (len > kScreenWidth) {
    len = kScreenWidth;
  }
  msg_len = len;
  msg_col = (kScreenWidth - len) >> 1;
  msg_span_x0 = (uint16_t)msg_col * 8;
  msg_span_x1 = msg_span_x0 + (uint16_t)len * 8;
}

void msg_update(void) {
  if (msg_duration != 0 && --msg_duration == 0) {
    msg_text = nullptr;
  }
}

__forceinline void msg_restore_color(void) {
  if (msg_color_len != 0) {
    memset(mem_color_buffer + msg_color_col, COLOR_SKY8, msg_color_len);
    msg_color_len = 0;
  }
}

#ifdef __OSCAR64__
__noinline
#endif
bool msg_active(void) { return msg_text != nullptr && msg_len != 0; }

void msg_render(void) {
  if (msg_text == nullptr || msg_len == 0) {
    return;
  }

  memcpy(mem_screen_row_ptrs[0] + msg_col, msg_text, msg_len);
  memset(mem_color_buffer + msg_col, kColorBlack, msg_len);
  msg_color_col = msg_col;
  msg_color_len = msg_len;
}

#pragma optimize(pop)
