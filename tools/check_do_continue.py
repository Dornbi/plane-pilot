#!/usr/bin/env python3
"""Fails on a `continue` that belongs to a do-while loop.

oscar64 compiles it as a jump to the top of the loop, at every optimization
level, where C has it go to the condition. So `do { if (x) continue; ... }
while (--n != 0)` does not count the rounds it skips, and never ends if it
skips them all. That hung fpilot in clouds_add_candidates(). The host compiler
gets it right, so no host test can see it: hence a look at the source.

Usage: check_do_continue.py <source files>
"""

import re
import sys

BLANK = re.compile(r"//[^\n]*|/\*.*?\*/|\"(?:\\\\.|[^\"\\\\\n])*\"|'(?:\\\\.|[^'\\\\\n])'", re.S)
TOKEN = re.compile(r"[{}();]|\b(?:do|for|while|switch|continue)\b")


def find(text):
    """The line numbers of the `continue`s in `text` that a do-while owns."""
    text = BLANK.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), text)
    found = []
    blocks = []  # what each open brace belongs to: "do", "loop" or None
    unbraced = []  # (depth, kind) of loops whose body has no braces, innermost last
    pending = None  # the loop whose body comes next
    parens = 0
    for m in TOKEN.finditer(text):
        t = m[0]
        if t == "(":
            parens += 1
        elif t == ")":
            parens -= 1
        elif parens:
            continue
        elif t == "do":
            if pending:
                unbraced.append((len(blocks), pending))
            pending = "do"
        elif t in ("for", "while"):
            if pending:
                unbraced.append((len(blocks), pending))
            # The `while (...);` closing a do-while is dropped at its `;`.
            pending = "loop"
        elif t == "{":
            blocks.append(pending)
            pending = None
        elif t == "}":
            if blocks:
                blocks.pop()
            while unbraced and unbraced[-1][0] >= len(blocks) and unbraced[-1][1] == "loop":
                unbraced.pop()
        elif t == "continue":
            owner = pending
            if owner is None and unbraced and unbraced[-1][0] == len(blocks):
                owner = unbraced[-1][1]
            if owner is None:
                owner = next((b for b in reversed(blocks) if b), None)
            if owner == "do":
                found.append(text.count("\n", 0, m.start()) + 1)
        elif t == ";":
            pending = None
            while unbraced and unbraced[-1][0] >= len(blocks):
                unbraced.pop()
    return found


def self_test():
    cases = (
        ("do { if (a) continue; } while (--n);", 1),
        ("do { if (a) { continue; } b(); } while (--n);", 1),
        ("for (;;) { do { x(); } while (--n); if (a) continue; }", 0),
        ("do { for (i = 0; i < 3; ++i) { if (a) continue; } } while (--n);", 0),
        ("do { while (a) { continue; } if (b) { continue; } } while (--n);", 1),
        ("do { for (;;) if (a) continue; } while (--n);", 0),
        ("while (a) { if (b) { continue; } }", 0),
        ("do { // continue;\n x(); } while (--n);", 0),
    )
    for text, want in cases:
        got = len(find(text))
        if got != want:
            sys.exit("check_do_continue: self-test: %d, not %d, in %s" % (got, want, text))


def main():
    self_test()
    bad = 0
    for path in sys.argv[1:]:
        with open(path) as f:
            for line in find(f.read()):
                print("%s:%d: `continue` in a do-while: oscar64 skips the condition" % (path, line))
                bad += 1
    if bad:
        sys.exit(1)
    print("check_do_continue: %d files ok" % (len(sys.argv) - 1))


if __name__ == "__main__":
    main()
