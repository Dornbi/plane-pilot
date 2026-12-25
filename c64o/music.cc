#include "music.h"

#ifdef __ENABLE_SOUND__

#include "mem.h"
#include "sound.h"

// Phases 2 to 5 of ../docs/music.md: the player skeleton, the ownership guard,
// and all three voices. Runs only on the menu screen, never during flight.
#pragma optimize(push, 0, size, outline)

#pragma bss(bss2)
bool music_playing;
#pragma bss(bss)

// --- The row clock ---------------------------------------------------------
//
// One tick is one video frame. kMusicSpeed frames make a row, kMusicRowsPerBar
// rows make a bar, and the whole tune is kMusicTotalRows rows.
//
// Counted rather than derived: the C64 has no divide, and this is the
// innermost thing the player does. There is deliberately no frame counter -
// nothing reads one, and unused state is what section 4 warns about.
//
// The row is kept within its bar rather than as one 16-bit count, because
// every lookup splits it into bar and row-in-bar anyway (musicdef.h's _IN
// macros); together the two still count kMusicTotalRows rows.
static uint8_t _music_row;       // 0 .. kMusicRowsPerBar-1, within the bar
static uint8_t _music_row_frame; // 0 .. kMusicSpeed-1
static uint8_t _music_bar;       // 0 .. kMusicBars-1
static_assert(kMusicTotalRows == (uint16_t)kMusicBars * kMusicRowsPerBar,
              "the row clock counts whole bars");

// The pulse width sweep, a triangle over 0x800 in steps of 8, i.e. 256
// frames per cycle - one full wrap of a uint8_t counter - which divides the
// 2304-frame loop exactly nine times. A step that did not divide the loop
// would leave the pulse width somewhere different on every pass. See
// ../docs/music.md section 6.
static const uint16_t kMusicPwmBase = 0x0300;
#pragma bss(bss2)
static uint8_t _music_pwm_phase;
#pragma bss(bss)

// --- Voice 3 ----------------------------------------------------------------
//
// Shared between the arpeggio and the drums, which is how every SID tune got
// four parts out of three voices. The arpeggio is a texture and loses 40 to
// 100 ms without anyone noticing; a kick that is not on the beat is not a kick.
//
// _music_v3_owner is kMusicV3Arp, kMusicV3Restart, or MUSIC_DRUM_AT()'s code (1
// kick, 2 snare, 3 hat) while a drum holds the voice. There is no priority
// logic between the drums themselves - get_flattened_drums() resolves that when
// it builds the table, so a row carries at most one hit.
//
// kMusicV3Restart is the state between a hit ending and the arpeggio coming
// back, and it exists because of the SID's ADSR delay bug. Gating a voice on
// while its envelope counter is somewhere awkward does not restart the
// envelope; the counter has to wrap its full 15-bit range first, which can take
// the best part of a second. The cure every SID player uses is the *hard
// restart*: hold the gate low with the attack/decay and sustain/release
// registers at zero for a couple of frames, which forces the counter down, and
// only then gate on.
//
// Handing straight back from a hit to the arpeggio skipped that. The gate went
// low for one frame with the drum's sustain still in the register, and the
// arpeggio's envelope never climbed. On hardware the symptom was an arpeggio
// audible only in bars 1 to 4 - the one stretch preceded by a real hard
// restart, because music_start() zeroes every envelope register before the
// first gate rises - and, after a loop, silent for two more bars while the
// counter wrapped.
static const uint8_t kMusicV3Arp = 0;
static const uint8_t kMusicV3Restart = 0xFF;

#pragma bss(bss2)
static uint8_t _music_v3_owner;
static uint8_t
    _music_v3_timer; // frames left in the current hit, or in the restart
static uint16_t
    _music_v3_freq; // swept down by _music_v3_step while a drum holds it
static uint16_t _music_v3_step;

// Which chord tone the arpeggio is on, 0..2. Advanced once per frame, but only
// while the arpeggio actually owns the voice - a hit does not move it, so the
// shimmer resumes where it left off instead of jumping.
static uint8_t _music_arp_idx;
#pragma bss(bss)

// --- Volume ----------------------------------------------------------------
//
// The tune's per-bar ramp and the player's V-key setting both want $D418's low
// nibble, and neither may override the other. Three closed forms, no multiply:
// "sound off" is 0, the low setting halves the ramp to a ceiling of 7 instead
// of clipping it, which is what keeps the opening fade a fade, and full is the
// identity. v >> 1 equals round(v * 7 / 15) on all sixteen inputs.
//
// This used to be a 3 x 16 table; arithmetic frees 45 bytes and runs once
// per bar. See ../docs/music.md section 3.
static_assert(kSoundVolumeSteps == 3 && kSoundVolumeDefault == 2,
              "music_master_volume() knows three steps, default full");

uint8_t music_master_volume(uint8_t bar_volume, uint8_t setting) {
  uint8_t v = bar_volume & 0x0F;
  if (setting == 0) {
    return 0;
  }
  if (setting == 1) {
    return v >> 1;
  }
  return v;
}

// --- Pitch -----------------------------------------------------------------
//
// A SID frequency halves exactly per octave, so twelve entries for octave 6
// and a right shift cover the whole range. Worst error over the notes this
// tune uses is 0.090%, against 5.95% for a semitone.
//
// MIDI 84 is C6, so the shift is (6 - octave) where octave = midi/12 - 1,
// i.e. 12 - midi/12. Notes above octave 6 would need a left shift and would
// overflow; the arrangement does not have any and the exporter rejects them,
// so this clamps instead of shifting the wrong way.
uint16_t music_note_freq(uint8_t midi) {
  if (midi < 12) {
    return 0;
  }
  uint8_t shift = 6;
  while (midi >= 24) {
    midi -= 12;
    if (shift) {
      --shift;
    }
  }
  uint16_t f = kMusicNoteTable[midi - 12];
  while (shift--) {
    f >>= 1;
  }
  return f;
}

// --- Voice writes ----------------------------------------------------------
//
// **$D400-$D418 are WRITE-ONLY.** Reading them on real hardware returns
// whatever was last on the data bus, not what was written there. So the player
// may never read a SID register back, and it needs the one piece of register
// state it makes decisions from - the control byte, for its gate bit - kept in
// RAM instead.
//
// This is the same reason sound.cc keeps sound_shadow[]: that module's blit is
// a pure store sequence and it decides everything from the shadow. This one
// needs only three bytes, because the gate bit is the only thing it ever asks
// the chip about.
//
// The failure mode when this is got wrong is not a crash and not silence: it
// is a voice that sounds in some bars and not others, depending on what the
// VIC-II happened to leave on the bus. It is also invisible to every host
// test, because on the host SID_REGS points at ordinary RAM and reads back
// exactly what was written.
#pragma bss(bss2)
static uint8_t _ctrl[3];
#pragma bss(bss)

// Voice indices, deliberately distinct from the kSoundRegV* register offsets:
// _ctrl is indexed by voice, the chip by register.
static const uint8_t kVoice1 = 0;
static const uint8_t kVoice2 = 1;
static const uint8_t kVoice3 = 2;
static const uint8_t kVoiceRegs = 7;

// The control register, to the chip and to the shadow, always together.
static void _write_ctrl(uint8_t voice, uint8_t ctrl) {
  _ctrl[voice] = ctrl;
  SID_REGS[voice * kVoiceRegs + kSoundVoiceCtrl] = ctrl;
}

// The control register goes last. Not for sound.cc's torn-read reason - that
// cannot happen here - but because the SID latches sustain on the gate edge,
// so a gate raised before its envelope registers are in place latches whatever
// was there before.
static inline void _set_voice(uint8_t voice, uint16_t freq, uint8_t ctrl,
                              uint8_t attdec, uint8_t susrel) {
  const uint8_t base = voice * kVoiceRegs;
  SID_REGS[base + kSoundVoiceFreqLo] = (uint8_t)freq;
  SID_REGS[base + kSoundVoiceFreqHi] = (uint8_t)(freq >> 8);
  SID_REGS[base + kSoundVoiceAttDec] = attdec;
  SID_REGS[base + kSoundVoiceSusRel] = susrel;
  _write_ctrl(voice, ctrl);
}

static __noinline void _clear_voices(void) {
  for (uint8_t i = 0; i < 3 * kVoiceRegs; ++i) {
    SID_REGS[i] = 0;
  }
  _ctrl[0] = _ctrl[1] = _ctrl[2] = 0;
}

static __noinline void _gate_arp(void) {
  SID_REGS[kSoundRegV3 + kSoundVoiceAttDec] = kMusicInsArp.ad;
  SID_REGS[kSoundRegV3 + kSoundVoiceSusRel] = kMusicInsArp.sr;
  _write_ctrl(kVoice3, kMusicInsArp.wave | SID_CTRL_GATE);
}

static __noinline uint8_t _lead_start(uint8_t bar, uint8_t r) {
  return MUSIC_LEAD_START_IN(bar, r);
}

static __noinline uint8_t _bass_step(uint8_t bar, uint8_t r) {
  return MUSIC_BASS_STEP_IN(bar, r);
}

static __noinline uint8_t _drum_at(uint8_t bar, uint8_t r) {
  return MUSIC_DRUM_AT_IN(bar, r);
}

static void _set_freq(uint8_t voice, uint16_t freq) {
  const uint8_t base = voice * kVoiceRegs;
  SID_REGS[base + kSoundVoiceFreqLo] = (uint8_t)freq;
  SID_REGS[base + kSoundVoiceFreqHi] = (uint8_t)(freq >> 8);
}

static void _gate_off(uint8_t voice) {
  _write_ctrl(voice, (uint8_t)(_ctrl[voice] & ~SID_CTRL_GATE));
}

static bool _gated(uint8_t voice) {
  return (_ctrl[voice] & SID_CTRL_GATE) != 0;
}

// Hard restart. On the frame before a new note, drop the gate and zero the
// envelope registers so the counter is forced down and the next gate edge
// starts from silence. Without it a new note begins wherever the previous
// envelope happened to be, and the SID does not reliably retrigger on a gate
// that goes low and high within a few cycles.
//
// Applied only where the *next* row actually starts a note, so held notes
// never pay for it. See ../docs/music.md section 3.
static void _music_hard_restart_restart(uint8_t voice) {
  const uint8_t base = voice * kVoiceRegs;
  _gate_off(voice);
  SID_REGS[base + kSoundVoiceAttDec] = 0;
  SID_REGS[base + kSoundVoiceSusRel] = 0;
}

static __noinline void _v3_enter_restart(uint8_t frames) {
  _music_hard_restart_restart(kVoice3);
  _music_v3_owner = kMusicV3Restart;
  _music_v3_timer = frames;
}

// --- Public interface ------------------------------------------------------

static_assert((kMusicBassPw & 0xFF) == 0, "bass pw low byte is zero");

void music_start(void) {
  _music_row = 0;
  _music_row_frame = 0;
  _music_bar = 0;
  _music_pwm_phase = 0;
  // Voice 3 starts in the restart state, not straight into the arpeggio - the
  // same state the loop point puts it in. That is what makes "the loop is
  // identical to a fresh start" true rather than nearly true, and it is the
  // property test_loop_identity checks.
  _music_v3_owner = kMusicV3Restart;
  _music_v3_timer = kV3LoopRestartFrames;
  _music_v3_freq = 0;
  _music_v3_step = 0;
  _music_arp_idx = 0;

  // The chip already arrives silent - gfx_stop_raster_irqs() calls
  // sound_silence(), which write-throughs zeros to $D400 on its way to the
  // sei - so this is belt and braces. It is kept because the dependency runs
  // through two modules and a screen transition, and the failure it guards
  // against is a voice from the previous flight droning under the menu.
  _clear_voices();
  SID_REGS[kSoundRegV2 + kSoundVoicePwHi] = (uint8_t)(kMusicBassPw >> 8);

  // The filter, explicitly. music_tick() never touches $D415-$D417, so
  // whatever is in them when the tune starts stays there for its whole run -
  // and the low nibble of $D417 routes voices *into* the filter. A voice
  // routed into a filter whose cutoff is 0 is silent, which sounds exactly
  // like that voice not being written at all.
  //
  // Until now this worked only because sound.cc keeps the same three registers
  // at zero all through a flight (sound_init() zeroes them and the blit never
  // writes them), and sound_silence() zeroes them on the way to the menu. That is a dependency on another module's
  // housekeeping, running through a screen transition, for a register this one
  // never writes - which is the shape of a bug that appears years later when
  // something else starts using the filter. ../docs/music.md section 3 says
  // the design does not depend on the filter; this is what makes that true
  // rather than merely intended.
  SID_REGS[kSoundRegCutoffLo] = 0;
  SID_REGS[kSoundRegCutoffHi] = 0;
  SID_REGS[kSoundRegResFilt] = 0;

  music_playing = true;
}

void music_stop(void) {
  music_playing = false;
  _clear_voices();
  SID_REGS[kSoundRegModeVol] = 0;
}

void music_tick(void) {
  // The guard that keeps the in-flight help screen silent. See music.h.
  if (!music_playing) {
    return;
  }

  const bool last_frame_of_row = (_music_row_frame == kMusicSpeed - 1);
  uint8_t next_row = _music_row + 1;
  uint8_t next_bar = _music_bar;
  if (next_row == kMusicRowsPerBar) {
    next_row = 0;
    if (++next_bar == kMusicBars) {
      next_bar = 0;
    }
  }

  // --- voice 1: lead ---
  //
  // Two independent conditions, not an if/else chain. They are mutually
  // exclusive only because kMusicSpeed is 6; writing them as alternatives
  // would quietly stop being correct at speed 1.
  if (last_frame_of_row && _lead_start(next_bar, next_row) != 0) {
    _music_hard_restart_restart(kVoice1);
  }
  if (_music_row_frame == 0) {
    const uint8_t note = _lead_start(_music_bar, _music_row);
    if (note != 0) {
      _set_voice(kVoice1, music_note_freq(note),
                 kMusicInsLead.wave | SID_CTRL_GATE, kMusicInsLead.ad,
                 kMusicInsLead.sr);
    } else if (!MUSIC_LEAD_ON_IN(_music_bar, _music_row)) {
      _gate_off(kVoice1);
    }
  }

  // The pulse width moves every frame, independently of the note, so a held
  // note keeps changing timbre. It is the only movement the design allows
  // itself - the SID filter is chip-dependent and off limits.
  {
    uint8_t tri = ++_music_pwm_phase;
    if (tri & 0x80) {
      tri = (uint8_t)(0 - tri);
    }
    SID_REGS[kSoundRegV1 + kSoundVoicePwLo] = (uint8_t)(tri << 2);
    SID_REGS[kSoundRegV1 + kSoundVoicePwHi] =
        (uint8_t)((kMusicPwmBase >> 8) + (tri >> 6));
  }

  // --- voice 2: bass ---
  //
  // Same shape as the lead, and deliberately so: one row clock, one hard
  // restart rule, one note-start rule. The differences are the instrument, a
  // fixed pulse width instead of a swept one, and that the bass never rests -
  // MUSIC_BASS_ON(row) is the constant 1, because the 384-byte array it
  // replaced held nothing else.
  //
  // This voice is the one the hard restart was kept for. Its rhythm patterns
  // drop to single rows in the push bars, and a bass pickup whose envelope
  // starts halfway up is a note with no front edge - on the one voice whose
  // front edge *is* the rhythm.
  if (last_frame_of_row && _bass_step(next_bar, next_row) != 0) {
    _music_hard_restart_restart(kVoice2);
  }
  if (_music_row_frame == 0) {
    const uint8_t step = _bass_step(_music_bar, _music_row);
    if (step != 0) {
      _set_voice(kVoice2,
                 music_note_freq(MUSIC_BASS_NOTE(_music_bar, step)),
                 kMusicInsBass.wave | SID_CTRL_GATE, kMusicInsBass.ad,
                 kMusicInsBass.sr);
    }
    // No gate-off branch. There is no row at which the bass is silent, so a
    // held note simply runs until the next one restarts it. If that ever stops
    // being true, MUSIC_BASS_ON(row) stops being 1 and this needs the same
    // else-branch the lead has - the generator asserts the premise and
    // music_test.cc re-checks it.
  }

  // --- voice 3: arpeggio, stolen by drums ---
  //
  // The hard restart has to be remembered, not just performed. It lands on the
  // LAST frame of a row and the hand-back below can fire on any frame, so
  // without the flag a hit arriving next row would be un-gated by the same
  // tick that just prepared it. That was a real bug in the reference player.
  // kMusicV3RestartFrames of hard restart before an incoming hit, not one.
  //
  // This used to fire only on the last frame of the row, which gave a drum the
  // same single frame of gate-low that left the arpeggio unable to climb. The
  // drums had the identical bug and the identical symptom: the percussion was
  // inaudible. A hit is 2 to 5 frames of noise at full sustain, so an envelope
  // that takes longer than that to start never produces anything at all.
  bool v3_restarted = false;
  if (_music_row_frame >= kMusicSpeed - kMusicV3RestartFrames &&
      _drum_at(next_bar, next_row) != 0) {
    _music_hard_restart_restart(kVoice3);
    v3_restarted = true;
  }

  const uint8_t hit = _drum_at(_music_bar, _music_row);
  if (_music_row_frame == 0 && hit != 0) {
    const music_instrument_t *d = &kMusicDrumIns[hit - 1];
    _music_v3_owner = hit;
    _music_v3_timer = d->frames;
    _music_v3_freq = d->freq_from;
    _music_v3_step = d->freq_step;
    _set_voice(kVoice3, _music_v3_freq, d->wave | SID_CTRL_GATE, d->ad,
               d->sr);
  } else if (_music_v3_owner == kMusicV3Restart && _music_v3_timer == 0 &&
             !v3_restarted) {
    // The hard restart has run its course. Now the gate may rise, and the
    // envelope starts from a counter that has actually been forced down.
    _music_v3_owner = kMusicV3Arp;
    _gate_arp();
  }

  if (_music_v3_owner == kMusicV3Arp) {
    // One chord tone per frame with the gate HELD. Rewriting the frequency
    // does not retrigger the envelope, and that is the whole trick: at 50 Hz
    // it reads as a chord shimmering rather than as three notes being played
    // very fast. Re-gating here would turn it into a machine gun.
    _set_freq(kVoice3,
              music_note_freq(MUSIC_CHORD(_music_bar).triad[_music_arp_idx]));
    if (++_music_arp_idx == 3) {
      _music_arp_idx = 0;
    }
    // The one exception: a row boundary is allowed to re-gate, because that is
    // where a hard restart from the previous frame has to be undone if no hit
    // actually arrived. Restricting it to _music_row_frame == 0 is what stops
    // it cancelling the restart on the frame the restart happened.
    if (_music_row_frame == 0 && !_gated(kVoice3)) {
      _gate_arp();
    }
  } else if (_music_v3_owner == kMusicV3Restart) {
    // Holding the gate low with the envelope registers at zero. Nothing to
    // write - _music_hard_restart_restart() already put the chip in this state
    // - just count the frames out.
    //
    // Guarded, because the hand-back above can be blocked by v3_restarted: a
    // restart that expires on the same frame a pre-drum restart fires stays in
    // this state with the counter already at zero, and an unguarded decrement
    // would wrap it to 255 and hold voice 3 silent for five seconds.
    if (_music_v3_timer != 0) {
      --_music_v3_timer;
    }
  } else {
    // A drum holds the voice. Write the current sweep value, then step it: the
    // first frame therefore emits freq_from, which is what makes the kick's
    // descent start where the instrument says.
    _set_freq(kVoice3, _music_v3_freq);
    _music_v3_freq -= _music_v3_step; // zero for the flat drums
    if (--_music_v3_timer == 0) {
      // Not just a gate-off: a full hard restart, which zeroes the envelope
      // registers too. Then kMusicV3RestartFrames frames before the arpeggio is
      // allowed back. See the ADSR delay bug note above.
      _v3_enter_restart(kMusicV3RestartFrames);
    }
  }

  // --- master volume ---
  SID_REGS[kSoundRegModeVol] =
      music_master_volume(kMusicVolMap[_music_bar], sound_volume);

  // --- advance the clock ---
  if (++_music_row_frame == kMusicSpeed) {
    _music_row_frame = 0;
    if (++_music_row == kMusicRowsPerBar) {
      _music_row = 0;
      ++_music_bar;
    }
    if (_music_bar == kMusicBars) {
      _music_bar = 0;
      // Reset with the row counter so the loop point is identical. 2304 is a
      // multiple of 3, so a free-running index would in fact land back on 0 -
      // but that is a coincidence of the bar count, and the loop-identity test
      // would start failing the next time the arrangement is resized.
      _music_arp_idx = 0;

      // Make the loop point a real start for voice 3, the way music_start() is.
      // The other two voices get this for free from the note-ahead rule; voice
      // 3 does not, because bars 1-4 have no drums to ask for it. See
      // kV3LoopRestartFrames in music.h.
      _v3_enter_restart(kV3LoopRestartFrames);
      // _music_pwm_phase is deliberately not reset: kMusicPwmStep divides the
      // loop, so it is already back where it started. The test asserts that
      // rather than trusting it.
    }
  }
}

#pragma optimize(pop)

#endif // __ENABLE_SOUND__
