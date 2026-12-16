# oscar64 bugs, and where this project works around them

Each directory has a report and a self-checking reproduction. The project is
built with `a7305f9` (2026-08-18). "Head" is `4a19987` (2026-12-14). Statuses
were checked on 2026-12-16 by running the reproductions on both, except for
`const-table-struct-select`, whose program needs VICE: its status is the
report's.

| Bug | `a7305f9` | Head | Workaround in the code |
| --- | --- | --- | --- |
| [do-while-continue](do-while-continue/OSCAR64-BUG-REPORT.md) | **broken** | fixed | `clouds_add_candidates()` in `clouds.cc`; `tools/check_do_continue.py` finds any other |
| [const-array-ternary-guard](const-array-ternary-guard/OSCAR64-BUG-REPORT.md) | **broken** | fixed | `_sprites_draw_fin()` in `sprites.cc`, two passes; `tools/generate_sprites.py` |
| [swap-temp-reuse](swap-temp-reuse/OSCAR64-BUG-REPORT.md) | **broken** | **broken** | `_poly_trace_edge_bresenham()` in `poly.cc` |
| [striped-pointer-table](striped-pointer-table/OSCAR64-BUG-REPORT.md) | **broken** | **broken** | `main_boxes` from `lib/find_boxes.py`, not striped |
| [int8-cast-range](int8-cast-range/OSCAR64-BUG-REPORT.md) | **broken** | **worse** | none needed |
| [negate-tail-high-byte](negate-tail-high-byte/OSCAR64-BUG-REPORT.md) | fine | fixed | `vec_div_core()` in `vec_asm.cc`, `_unused_vec_div8p8()` in `vec.cc`: for versions in between |
| [const-array-biased-index](const-array-biased-index/OSCAR64-BUG-REPORT.md) | fixed | fixed | none left |
| [const-table-struct-select](const-table-struct-select/OSCAR64-BUG-2-REPORT.md) | fixed | not run | the flat `kSpriteDefCloudRung[]`, kept as it is smaller ([clouds.md](../docs/clouds.md)) |

Worked around without a report here:

- `_sound_write_through()` in `sound.cc`: a copy loop to the SID lost its index,
  so all 25 bytes went to one register.
- `_opponent_around_eye()` in `opponent.cc`: a store through
  `((uint8_t *)&array[k])[n]` in a loop over `k` was hoisted out of it.
- `(uint8_t)(u + 16) >= 32` lost its cast. This one, the one above and a few
  quirks that are not wrong code are in [ram-loop.md](../docs/ram-loop.md).

## Moving to head

Same source, both compilers, 2026-12-16:

| | `a7305f9` | Head |
| --- | --- | --- |
| `fpilot` RAM used | 64,923 B | 64,936 B (+13) |
| `ppilot` RAM used | 52,337 B | 52,246 B (-91) |
| `tools/bench.sh`, ten scenes | 1,099,655 cycles | 1,102,785 (+0.3%) |
| `target_test` | passes | 50 of 65,039 fail |

49 of the 50 are `int8-cast-range` in the test's own references. The other is
case 3, whose `(int16_t)128 << 8 >> 8` overflows a signed 16-bit value, which C
leaves undefined.
