#ifndef DEBRIEF_H
#define DEBRIEF_H

// The debrief: the text page Q leaves the flight through, on the way back to
// the menu; Q goes on to the menu. Everything it shows is the attempt's since
// the mission was started or restarted (R).
//
// fpilot's shows how far the attempt got with the mission's goals, what shape
// the player's aircraft is in, the rounds fired - reloads included - and
// those on target, and the aircraft shot down: gun.cc and opponent.cc count
// it, and gun_reset() and opponent_reset() zero it.
//
// ppilot's shows the goals met, each with the time the panel's clock showed
// when it was (timer.h), the time flown, and whether the aircraft is in one
// piece.
//
// Like the help screen it is a static page (screen_begin_text_page()), so
// the caller restores its own display afterwards - here the menu does, as
// it always does.
void debrief_run(void);

#pragma compile("debrief.cc")

#endif
