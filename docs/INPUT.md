# Input model

The tracker is played with two hands. The left hand works the cursor and the modifiers, the right hand
works the actions. This describes what the hardware can press and how the code reads it. The single
key chords of each view are in [KEY_COMBINATIONS.md](KEY_COMBINATIONS.md).

Status: the hand rules were given by the author on 2026-12-12. The chord tables were read from the code
the same day. Items marked **not reachable** cannot be pressed with the rules below.

## Buttons

| Button | Left hand | Right hand |
|---|---|---|
| UP, DOWN, LEFT, RIGHT | yes | no |
| ALT | yes | yes |
| NAV | yes | yes |
| EDIT | no | yes |
| PLAY | no | yes |
| ENTER | no | yes |

`BM_*` in [ButtonTypes.h](../sources/Foundation/Types/ButtonTypes.h).

## Rules

- **Left hand:** holds one of: one direction, ALT, NAV, or ALT + NAV. It can press one direction while
  the right hand holds ALT or NAV.
- **Right hand:** presses one button at a time, or one of the pairs ALT + NAV, NAV + PLAY, PLAY + EDIT,
  EDIT + ENTER. It can not press ALT + EDIT as a pair.
- **Two hands together:** any combination is fine if the left-hand rule and the right-hand rule both hold.
  This includes three-button chords such as ALT (left) + EDIT + ENTER (right), and LEFT + EDIT (left + right).

A held direction repeats. A second direction is not held together with the first.

## Dispatch

Every press calls `ButtonDown(newButton, mask)`. `newButton` is the button that was pressed and `mask`
is the set of the other buttons that are held. A release calls `ButtonUp(button, mask)` with what is still
held. Chords are matched exactly, so `IsChord(newButton, mask, trigger, held)` means "trigger pressed while
exactly `held` was down". Entry point: `View::ProcessButton` in
[View.cpp](../sources/Application/Views/BaseClasses/View.cpp).

`NAV + direction` is routed to `NavigationDown()` before `ButtonDown()`. `NAV + NAV` (a double tap) is routed
to `OnNavDoubleTap()`. Both are described in KEY_COMBINATIONS.md.

## Undo menu

An ALT tap followed by ALT pressed again and held within 300 ms opens the undo menu. While it is held:

| Key in the menu | Needs | Reachable |
|---|---|---|
| LEFT (undo) / RIGHT (redo) | ALT held by the right hand after the tap and hold, then a direction pressed by the left hand | yes |

`ALT + EDIT` opens a separate menu of actions (clone, selection). Its LEFT / RIGHT are not undo / redo, because the left hand would have to hold ALT and press a direction. Its keys:

| Key in the menu | Needs | Reachable |
|---|---|---|
| ENTER (clone) | ALT (left) + EDIT and ENTER (right) | yes |
| UP / DOWN (selection) | ALT held, then a direction pressed | **no**: the same reason as above |

Plain ALT + LEFT / RIGHT (no tap first) keeps its own meaning, tempo in the song view and field edits in the piano roll.

## Chords in the code

| Chord | Reachable | How |
|---|---|---|
| ALT + NAV | yes | left holds one, right presses the other |
| NAV + PLAY | yes | right hand pair |
| PLAY + EDIT | yes | right hand pair |
| EDIT + ENTER | yes | right hand pair |
| ALT + EDIT | yes | left holds ALT, right presses EDIT (opens the undo menu) |
| ALT + ENTER | yes | left holds ALT, right presses ENTER |
| NAV + ENTER | yes | left holds NAV, right presses ENTER |
| NAV + EDIT | yes | left holds NAV, right presses EDIT |
| PLAY while NAV is held | yes | left holds NAV, right presses PLAY |
| DIRECTION + EDIT | yes | left holds a direction, right presses EDIT |
| DIRECTION + ENTER | yes | left holds a direction, right presses ENTER |
| DIRECTION + ALT | yes | left holds a direction, right presses ALT |
| DIRECTION + NAV | yes | left holds a direction, right presses NAV |
| EDIT + ENTER held, then a DIRECTION | yes | right holds the pair, left presses the direction |
| ALT + EDIT held, then ENTER | yes | left holds ALT, right holds EDIT and presses ENTER |
| ALT + EDIT held, then LEFT / RIGHT | **no** | not undo / redo, see the undo menu above |
| ALT + EDIT held, then UP / DOWN | **no** | selection in the menu, see the undo menu above |

## Open questions

1. Selection in the `ALT + EDIT` menu (UP / DOWN) cannot be pressed. Which keys should it use instead?
2. The tap and hold window is 300 ms, a starting value. It needs testing on the device.
