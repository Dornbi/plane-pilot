# `continue` in a do-while jumps to the top of the body, not to the condition

**STATUS: FIXED** upstream in `v1.32.273-37-g546b627` ("Fix continue in do-while
loop", 2026-09-26). Still in `v1.32.272-117-ga7305f9` (2026-08-18), which this
project builds with. Checked with the attached file on `a7305f9` (FAIL),
`b86277f` and `4a19987` (PASS).

**Affects:** every optimisation level, `-O0` included
**Severity:** silent wrong code, and an endless loop

## Summary

In

```c
do {
  if (!visible(n)) {
    continue;
  }
  draw(n);
} while (--n != 0);
```

`continue` should go to `--n != 0`. It goes to `if (!visible(n))`, so a round
that is skipped is not counted, and a loop that skips them all never ends. In
`InterCodeGenerator.cpp`, `EX_DO` gave the body's first block as the continue
target. `for` and `while` loops are correct, and so is `break`.

## Symptom

fpilot hung in mission 11 on 2026-12-16. `clouds_add_candidates()` draws the
three blobs of a cloud in such a loop, and skips one that does not project. With
all three out of view it went on through the bytes after the table of offsets,
where each of the 256 places it can start from gave a blob that did not project
either. With one or two out of view it drew that many extra, from those bytes.

The host build compiles it correctly, so no host test can see it.

## Reproduction

`oscar64_bug_do_continue.c` (attached).

```
gcc -O2 -o chk oscar64_bug_do_continue.c && ./chk     # PASS
oscar64 -O2 -e oscar64_bug_do_continue.c              # FAIL
```

```
FAIL
A: 6 used in 10 rounds, not 3 in 6
B: 50 rounds, not 3
```

## Workaround

Put the rest of the body in an `if`. `tools/check_do_continue.py` fails the
tests on any `continue` that belongs to a do-while.
