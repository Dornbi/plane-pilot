<!-- STATUS: OPEN against v1.32.272-117-ga7305f9, b86277f and 4a19987 (2026-12-14). Not yet filed. -->
# An unsigned byte cast to `int8_t` keeps its unsigned range

**Versions:** `v1.32.272-117-ga7305f9`, `b86277f` and main `4a19987`
(`v1.32.273-259`), built from source on macOS arm64. Case B below is correct in
the first from `-O1` up, and wrong at every level in the other two.
**Affects:** every optimisation level, `-O0` included
**Severity:** silent wrong code

## Summary

In

```c
uint8_t g;
int8_t s = (int8_t)g;
if (s >= 16 || s < -15) {
  return 1;
}
```

the second test is dropped: `s` seems to be taken for 0 to 255, and for 0 to 15
after the first test, so it is never below -15. `a7305f9` at `-O2`:

```
LDA g
EOR #$80
CMP #$90      ; s >= 16, and nothing else
LDA #$00
ROL
RTS
```

`s < -15` or `s < 0` alone is correct. So is the pair when the byte comes from
an `int16_t`.

## Reproduction

`oscar64_bug_int8_range.c` (attached). Case A is the above. Case B is the signed
high byte of a 32-bit difference, against two such pairs.

```
gcc -O2 -o chk oscar64_bug_int8_range.c && ./chk     # PASS
oscar64 -O2 -e oscar64_bug_int8_range.c              # FAIL
```

```
FAIL                          a7305f9, -O1 and up: A only
A: 0, not 1
B: 1 1 1 1, not 0 0 2 1
```

## In this project

Nothing in either game is affected: checked on 2026-12-16 against every
`(int8_t)` cast in `c64o/`. The C versions of `_opponent_world_delta()` and
`_gun_rel()` have the pattern, but the C64 runs the assembly ones. Built with
`4a19987`, `target_test` fails 49 of its cases 17 and 18, where the assembly is
right and the test's own C reference is not.

## Workaround

Compare without the sign: `(uint8_t)(u + 15) >= 31` for `s < -15 || s >= 16`,
and read the `.asm`, as an earlier version dropped that cast too
(docs/ram-loop.md).
