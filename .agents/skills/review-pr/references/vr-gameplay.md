# VR gameplay code

## State

Most state is in file-level variables and in small structs like `Swing`. For each new one, check these events:

- level change and loading a save (`resetVRLevelState()`), new game, quitting to the menu;
- tracking of a hand lost and found again, grip pose invalid, session lost;
- weapon drawn, put away, broken, or swapped, main hand changed in the settings;
- menu, cutscene, book, note, container, or inventory opened in the middle of the action, or in the same frame;
- a spell that changes the controls, such as Flying Eye, Telekinesis or Levitate;
- the setting that controls it switched while playing;
- the action aborted halfway, or its target killed or deleted.

Also check:

- **Jumps of the tracked point.** Putting the weapon away moves it from the tip to the hand in one frame, which looked
  like a punch at 22 m/s.
- **Values of the wrong frame.** Vertices are those of the last drawn frame, and zero before the first one. While running
  or snap turning they are several centimeters off.
- **Corrections that feed back.** A clamp stored in a value that the next frame starts from adds up.
- **Global state around a call.** If a function that is called for one hit can cause another one, save and restore it.
- **Zero as "never".** Shortly after the start, a time of 0 is not long ago.

## Rules for movements

For every condition on speed, distance, angle or time, go through two lists.

Movements that must not trigger it: turning with the stick, turning the body, stepping, walking, crouching, only looking
around, the wind-up, pulling back, waving without a pause, holding still while the enemy moves, the other hand, a hand
that trails behind. For anything that follows the position of the player: elevators, ladders, stairs, levitation, the
start of a jump or a fall, and landing.

Movements that must still trigger it: slow and short ones, the next one without a rest, one that starts very close to the
target or inside of it, thin and low targets, long and short weapons, two hands on the handle, the left hand as main hand,
sitting.

Then:

- One movement has one effect, for example it cannot both parry and hit. The next movement counts at once.
- A rule that waits for something needs an end. A swing that never slows down or a zone that is never left keeps the
  player blocked for good.
- Compare "before" too. The change may be worse than the old behavior in a case it was not made for.

## Buttons

- A button has one meaning at a time. The grip that holds a weapon or the book is not also a right click, and the trigger
  that selects does not also start magic.
- Check a button pressed before a mode starts and released in it, and the other way round, for each hand.
- Two actions in the same frame, and a panel that is still sliding in or out.

## Time

- Use the real time between two poses, not the display period. Dropped frames otherwise change the speed.
- Chances and smoothing per frame depend on the frame rate. Make them per time.
- `dt` can be zero, and very large after loading.

## Enemies and the original game

- Not every creature has every animation, or room for it. Setting an animation again in each frame freezes the pose.
- Large creatures do not stagger. Casters and archers move in other code than fighters.
- Enemies outside of the view are animated less, so their weapons may not be where they seem.
- A blow with no damage still needs its sound, pulse and cost, and must not count as a hit elsewhere. Guard against
  damage of zero or less.
- If a hit has several targets, the result of the last one must not hide a real hit.

## What must not change

- The flat game, VR with keyboard and mouse, and *Melee combat: Classic*, unless the PR says so.
- Files that include VR code also build without OpenXR (`ARX_HAVE_OPENXR`).
- Saves load in older and newer versions. New data only goes into unused parts of the format.

## New settings

- `src/core/Config.h` and all four places in `Config.cpp`: default, key, writing, reading.
- `src/gui/MainMenu.cpp`, with the option disabled if the device cannot do it.
- All `data/core/localisation/xtext_*` files that have the other VR settings, and README-VR.md.
- An existing `cfg.ini` keeps old values of known keys, but gets the default for a new key. The description should say
  what changes for existing players, on Quest and on PC.

## Tests

Rules without the engine belong into a header with a test in `tests/vr`, at 36, 72, 90 and 120 Hz. Check that a new test
fails without the change. If an existing check was changed, find out why: it may have been weakened to pass.
