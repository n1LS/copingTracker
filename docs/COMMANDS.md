# Commands per instrument

Current state of the phrase commands (`Token::InstrumentCommand*`, list in `sources/Application/Instruments/CommandList.cpp`) for each instrument type. Written from the code on 2026-12-30. Update it whenever a `ProcessCommand` or the player dispatch changes.

## How a command is handled

- **Instrument** (`x`): the instrument's `ProcessCommand(channel, token, value)` has a `case` for the command.
- **Player** (`p`): handled before or outside the instrument, so it works for every instrument. `Tempo`, `TapeSlowdown`, `Table`, `Groove`, `Stop` and `Kill` are in `Player::ProcessChannelCommand` and `TablePlayback`. The register commands (see below) run in phrases, instrument tables and flow tables. `Delay` and `Maybe` are checked when a note starts (`Player.cpp`). `Hop` is positional in table playback. In a flow table `Hop` moves every track instead (`Player::flowHop`): value `ABCD`, `A` 0 = relative / 1 = absolute, `B` 0 = chain steps / 1 = song rows, `CD` the value (signed when relative: `FF` = -1). Relative moves every track by the same offset from where it is, absolute to the same chain step / song row (song rows always start at the first chain step). A track with nothing to play at its target stops. A target the leading track cannot reach, a relative value of `00` or an `A` / `B` other than 0 / 1 make it do nothing (absolute `00` is the first chain step / song row). Flagged before it hops right away (before the phrase plays), flagged after it decides where the tracks go once the phrase is over; at most 8 hops in one tick. `Stop` in a flow table stops the whole playback (once the tracks have moved on in that tick, the columns after it don't run), the way the end of the song stops it with stop at end (`Player::stopFromPlayer`). `Kill`, `Groove`, `Stop`, `TapeSlowdown` and `Table` also run inside tables. `Stop` `0000` in a phrase stops only its track (`Player::stopTrack`): the note and the track's tables end. The track stays stopped until playback is started again, it is queued again in live mode or a song row `Hop` of the flow track moves it. With any other value `Stop` in a phrase stops the whole playback at that step. Either way the second column of the step does not run. In an instrument table `Stop` only stops the table. `Kill` is a countdown in the player, in phrases and instrument tables alike: the note of the track is cut after the value's low byte + 1 table ticks, the instrument itself does not get the command.
- **Table only** (`t`): handled only inside table playback (`TablePlayback.cpp`), not in a phrase step.
- **Not implemented** (`-`): no handling in the instrument or the player. The step is ignored.

## Register commands

Every track has 16 registers of 8 bits (bank 0 is the flow track, banks 1-8 are the tracks 1-8). They are cleared when playback starts. See `sources/Application/Player/Registers.h`.

In the value `ABCD`, `A` is the bank (`0` the bank of the track running the command, `1`-`8` that track's bank, `F` the flow track, `9`-`E` the command is ignored), `B` the register (`0`-`F`) and `CD` a byte.

| Command | Picker | Effect |
|---|---|---|
| `InstrumentCommandRegisterAdd` | `Add` | register `B` of bank `A` + `CD`, wraps around |
| `InstrumentCommandRegisterSub` | `Sub` | register `B` of bank `A` - `CD`, wraps around |
| `InstrumentCommandRegisterMul` | `Mul` | register `B` of bank `A` * `CD`, wraps around |
| `InstrumentCommandRegisterDiv` | `Div` | register `B` of bank `A` / `CD`, dividing by 0 gives `FF` |
| `InstrumentCommandRegisterSet` | `Set` | register `B` of bank `A` = `CD` |
| `InstrumentCommandRegisterCopy` | `Cpy` | copies register `B` of bank `A` to register `D` of bank `C` |
| `InstrumentCommandRegisterIfGreater` | `If>` | condition: register `B` of bank `A` > `CD` |
| `InstrumentCommandRegisterIfLess` | `If<` | condition: register `B` of bank `A` < `CD` |
| `InstrumentCommandRegisterIfEqual` | `Eql` | condition: register `B` of bank `A` == `CD` |
| `InstrumentCommandRegisterIfNotEqual` | `Neq` | condition: register `B` of bank `A` != `CD` |

A condition gates the command columns after it in the same row. Skipped commands do not run at all.

- Table, column 1: true runs column 2 and skips column 3, false skips column 2 and runs column 3.
- Table, column 2: false skips column 3.
- Table, column 3: no effect.
- Phrase (2 columns): column 1 false skips column 2, there is no else.

## Matrix

| Command | Rompler | Midi | Chiptune | Stack | Drum | LSDJKit | None |
|---|---|---|---|---|---|---|---|
| `InstrumentCommandArpeggiator` | x | - | x | x | x | x | - |
| `InstrumentCommandChordBidirectional` | - | x | - | x | - | - | - |
| `InstrumentCommandChordDown` | - | x | - | x | - | - | - |
| `InstrumentCommandChordUp` | - | x | - | x | - | - | - |
| `InstrumentCommandCrush` | - | - | x | x | x | x | - |
| `InstrumentCommandDelay` | p | p | p | p | p | p | p |
| `InstrumentCommandFilterCut` | x | x | - | - | - | - | - |
| `InstrumentCommandFilterResonance` | x | x | - | - | - | - | - |
| `InstrumentCommandGateOff` | x | x | x | x | x | x | - |
| `InstrumentCommandGroove` | p | p | p | p | p | p | p |
| `InstrumentCommandHop` | p | p | p | p | p | p | p |
| `InstrumentCommandInstrumentRetrigger` | t | t | x | x | x | x | - |
| `InstrumentCommandKill` | p | p | p | p | p | p | p |
| `InstrumentCommandLegato` | x | x | x | x | x | x | - |
| `InstrumentCommandLoopOffset` | x | - | - | - | - | - | - |
| `InstrumentCommandLowPassFilter` | x | x | - | - | - | - | - |
| `InstrumentCommandMaybe` | p | p | p | p | p | p | p |
| `InstrumentCommandMidiCC` | - | x | - | - | - | - | - |
| `InstrumentCommandMidiPC` | - | x | - | - | - | - | - |
| `InstrumentCommandPan` | x | x | x | x | x | x | - |
| `InstrumentCommandPitchFineTune` | x | - | x | x | x | x | - |
| `InstrumentCommandPitchSlide` | x | x | x | x | x | x | - |
| `InstrumentCommandPlayOfset` | x | - | - | - | - | - | - |
| `InstrumentCommandRegisterAdd` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterCopy` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterDiv` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterIfEqual` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterIfGreater` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterIfLess` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterIfNotEqual` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterMul` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterSet` | p | p | p | p | p | p | p |
| `InstrumentCommandRegisterSub` | p | p | p | p | p | p | p |
| `InstrumentCommandRetrigger` | x | x | x | x | x | x | - |
| `InstrumentCommandStop` | p | p | p | p | p | p | p |
| `InstrumentCommandSetInstrumentParameter` | x | x | x | x | x | x | x |
| `InstrumentCommandTable` | p | p | p | p | p | p | p |
| `InstrumentCommandTapeSlowdown` | p | p | p | p | p | p | p |
| `InstrumentCommandTempo` | p | p | p | p | p | p | p |
| `InstrumentCommandTimeStretch` | x | - | - | - | - | - | - |
| `InstrumentCommandVelocity` | - | x | - | - | - | - | - |
| `InstrumentCommandVibrato` | x | - | x | x | x | x | - |
| `InstrumentCommandVolume` | x | x | x | x | x | x | - |

Counts (player commands are not counted, every instrument gets them; table-only commands count as not in the instrument):

| Instrument | In the instrument | Not in the instrument |
|---|---|---|
| Rompler | 16 | 8 |
| Midi | 17 | 8 |
| Chiptune | 13 | 12 |
| Stack | 16 | 9 |
| Drum | 13 | 12 |
| LSDJKit | 13 | 12 |
| None | 1 | 23 |

## Not in the instrument, per instrument

- **Rompler** (8): ChordBidirectional, ChordDown, ChordUp, Crush, InstrumentRetrigger (table only), MidiCC, MidiPC, Velocity
- **Midi** (8): Arpeggiator, Crush, InstrumentRetrigger (table only), LoopOffset, PitchFineTune, PlayOfset, TimeStretch, Vibrato
- **Chiptune** (12): ChordBidirectional, ChordDown, ChordUp, FilterCut, FilterResonance, LoopOffset, LowPassFilter, MidiCC, MidiPC, PlayOfset, TimeStretch, Velocity
- **Stack** (9): FilterCut, FilterResonance, LoopOffset, LowPassFilter, MidiCC, MidiPC, PlayOfset, TimeStretch, Velocity
- **Drum** (12): ChordBidirectional, ChordDown, ChordUp, FilterCut, FilterResonance, LoopOffset, LowPassFilter, MidiCC, MidiPC, PlayOfset, TimeStretch, Velocity
- **LSDJKit** (12): ChordBidirectional, ChordDown, ChordUp, FilterCut, FilterResonance, LoopOffset, LowPassFilter, MidiCC, MidiPC, PlayOfset, TimeStretch, Velocity
- **None** (23): Arpeggiator, ChordBidirectional, ChordDown, ChordUp, Crush, FilterCut, FilterResonance, GateOff, InstrumentRetrigger, Legato, LoopOffset, LowPassFilter, MidiCC, MidiPC, Pan, PitchFineTune, PitchSlide, PlayOfset, Retrigger, TimeStretch, Velocity, Vibrato, Volume

## Notes

- TapeSlowdown (`TAP aabb`) is global, whatever channel or table it is on: the whole engine (sequencer, instruments, delay, metronome) runs slower, so tempo and pitch drop together, like a slowing tape. `bb` is the speed, (bb + 1) / 256 (00 near standstill, FF normal), `aa` the ticks the ramp takes (at the tempo when the command runs, 00 jumps). It lasts until another `TAP` or the playback stops. `AudioOutDriver` renders fewer engine samples per block and `TapeSpeed` (`Services/Audio/TapeSpeed.h`) stretches them to the block length. MIDI out follows the slower timing but not the pitch. The song render writes the output after the slowdown (`AudioOutDriver::EndBlock`), so the file has it; the stems are written by the channel buses before it and play at full speed.
- `I_Instrument::SupportsCommand(token)` is implemented by every instrument and returns `true` for the `x` cells of this matrix (the same commands as the `case`s in its `ProcessCommand`; Rompler and None handle `SetInstrumentParameter` with an `if` before their `switch`), and for `InstrumentCommandNone`, the empty command, which every instrument supports. `p` and `t` cells return `false`, because the instrument does not handle them.
- The command picker (`CommandView`) draws the commands that the effective instrument of the step does not support in the inactive color. The effective instrument is the one the step plays (the last instrument set in the phrase, or `None` if there is none). The player commands (`p`, see `CommandList::IsPlayerCommand`) are always active. Inactive commands can still be picked.
- MIDI instrument: Pan, FilterCut, FilterResonance and LowPassFilter send control changes through `MidiInstrument::SendControlChange` (CC 10 pan, CC 74 cutoff, CC 71 resonance). The values are scaled to 7 bit (`value / 2` of the low byte). LowPassFilter sends cutoff and resonance together. The speed in the high byte of Pan and FilterCut is not sent, so there is no glide.
- Chiptune, Stack, Drum and LSDJKit restart the note every N ticks (the value's low byte, 0 is off). The restart calls `Start`, so the envelope starts again. The offset in the high byte, which the rompler uses for sample playback, is not used. A new note or a Stop clears the retrigger.
- Keep `SupportsCommand` in step with `ProcessCommand` when a command is added or removed.
- `None` is the empty instrument. Most commands do nothing there, by design.
- Findings are from the code, not a run on the device. A command can still behave differently at runtime.

## Checking the table again

1. For each instrument, list the `case Token::InstrumentCommand*` labels in its `ProcessCommand` (`sources/Application/Instruments/*Instrument*.cpp`).
2. Check that the labels in each `SupportsCommand` (same files) match the same list, that `SetInstrumentParameter` is included, and that `InstrumentCommandNone` is included.
3. Check `Player::ProcessChannelCommand`, `Player.cpp` (Delay, Maybe, Hop) and `TablePlayback.cpp` for the player commands.
4. Update the matrix and the counts.
