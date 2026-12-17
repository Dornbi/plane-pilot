#!/bin/bash
# Record the clip in screens/, from the current sources, in the screens/
# pictures' look.
#
#   tools/make_video.sh [out.mov]        # default: screens/screen03_crt.mov
#
# The clip is the segments below, one after another, each faded in and out
# through black. A segment is a stretch of one tools/make_shots.sh scene: the
# scene is built as make_shots.sh builds it, run in VICE, and from the frame
# <skip> on, <frames> frames are taken (tools/vice_record.py), one per frame
# the game draws, at 50 a second. Each goes through tools/shot_crt.py's tube,
# and ffmpeg makes them a 960x540 H.264 clip with the picture between black
# bars, as the clips already in screens/ are. No sound.
#
# The emulation is deterministic: the same sources and table make the same
# clip. Retuning a segment means editing its scene's script in tools/shot.cc,
# or its numbers here, and running this again - about two minutes.
# docs/emulator.md has how the scenes were tuned.
#
# Needs what make_shots.sh does, and ffmpeg.
set -eu

REPO=$(cd "$(dirname "$0")/.." && pwd)
OUT="${1:-$REPO/screens/screen03_crt.mov}"
case "$OUT" in /*) ;; *) OUT="$PWD/$OUT" ;; esac
# Short, as make_shots.sh explains for its own.
BUILD="${VIDEO_BUILD_DIR:-/tmp/ppilot-video}"
FFMPEG="${FFMPEG:-$(command -v ffmpeg || echo /opt/local/bin/ffmpeg)}"

# scene, the first frame taken, and how many. Frame 0 is the first one the
# game draws after the autostart; the menu takes about 100 of them before a
# mission is under way.
SEGMENTS='
vrunway     150  1000   low across runway 1 at 45 degrees: ahead, to the left, behind
vdusk       175   400   07 AIRSHOW at sunset: level, then rolled inverted
vrain       200   400   18 STORM RUN: a steep turn through the rain, lightning
fscramble  4420   600   fpilot 04 SCRAMBLE: on the tail of a bandit, leading it: hits, then down
vlake      8350   600   a long way round to a lake, a steep turn over it, the map
vcloud      330   400   dusk: steep turns under the deck, then on under a cloud
fbombers   1950   600   fpilot 02 BOMBER RAID: banking after bombers that fire back
vfog       1050   420   13 LOST IN FOG: banked on final, runway 1 out of the murk
vsun        145   600   desert: a steep turn through the sun, then the debug view
'

scenes=$(echo "$SEGMENTS" | awk 'NF { print $1 }' | sort -u | tr '\n' ' ')
rm -rf "$BUILD.still"
mkdir -p "$BUILD.still"
KEEP=1 SHOT_BUILD_ONLY=1 SHOT_BUILD_DIR="$BUILD" SHOT_OUT_DIR="$BUILD.still" \
  "$REPO/tools/make_shots.sh" $scenes >/dev/null

# Every segment in its own VICE, all at once.
n=0
pids=
while read -r scene skip frames _; do
  [ -n "${scene:-}" ] || continue
  n=$((n + 1))
  python3 "$REPO/tools/vice_record.py" "$BUILD/$scene.prg" "$BUILD/$scene.lbl" \
    _gfx_switch_to_terrain,gfx_wait_vsync "$skip" "$frames" \
    "$BUILD/raw/$(printf %02d $n)" >/dev/null &
  pids="$pids $!"
done <<EOF
$SEGMENTS
EOF
for p in $pids; do wait "$p"; done

python3 - "$REPO/tools" "$BUILD/raw" "$BUILD/crt" <<'EOF'
import os, sys
import multiprocessing
sys.path.insert(0, sys.argv[1])
from PIL import Image
import shot_crt

FADE = 12  # frames of fade at each end of a segment

def one(job):
    src, dst, k, count = job
    # shot_crt.py's own defaults, the ones screens/ is made with.
    im = shot_crt.crt(Image.open(src), 5, 0.12, 0.06, 0.50, 0.42)
    level = min(1.0, (k + 1) / FADE, (count - k) / FADE)
    if level < 1.0:
        im = im.point(lambda v: int(v * level))
    im.save(dst)

if __name__ == "__main__":
    raw, crt = sys.argv[2], sys.argv[3]
    os.makedirs(crt, exist_ok=True)
    jobs = []
    for seg in sorted(os.listdir(raw)):
        names = sorted(os.listdir(os.path.join(raw, seg)))
        for k, name in enumerate(names):
            jobs.append((os.path.join(raw, seg, name),
                         os.path.join(crt, "frame%05d.png" % len(jobs)),
                         k, len(names)))
    # Forked rather than spawned, as macOS does by default: a spawned worker
    # has to import this script again, and a script on stdin cannot be.
    with multiprocessing.get_context("fork").Pool() as pool:
        pool.map(one, jobs, chunksize=16)
    print("%d frames" % len(jobs))
EOF

"$FFMPEG" -loglevel error -y -framerate 50 -i "$BUILD/crt/frame%05d.png" \
  -vf "scale=-2:540:flags=lanczos,pad=960:540:(ow-iw)/2:0" \
  -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p -movflags +faststart \
  "$OUT"
echo "wrote $OUT"

[ -n "${KEEP:-}" ] || rm -rf "$BUILD" "$BUILD.still"
