# OpenAM-Pulse changes

## 1.4.1
- Add top-level MIDI Learn / MIDI Unlearn items to every parameter right-click and selector menu (including Analog Unison controls), an in-editor MIDI Learn status and confirmation banner (Esc or click to cancel), and friendly parameter names in the hover info bar while learning.
- Route MIDI Learn and mapped CCs ahead of inverted Sustain (CC 64) with immediate parameter application (including Analog Unison parameters) while ignoring Channel Mode Messages (CC 120-127) during MIDI Learn.

## 1.4.0
- Reduced polyphonic real-time CPU load through `MC68HC11E1` Slave `$B61F` SPI poll-loop fast-forwarding, zero-base SRAM and internal EEPROM `$B600..$B7FF` fast memory paths, single-test IRQ and timer-horizon gating, branchless CCR updates, and joint Jacobian inversion with vectorized 4-stage Padé evaluation in the ZDF transistor ladder filter.

## 1.3.8
- Switched Windows builds to `ClangCL` (`/O2 /clang:-O3`), added `68HC11` direct internal-RAM fast-memory pointers across the polyphonic rack, added bounded audio-thread lock spin-retry, and moved state serialization compression outside `hwMutex_`.

## 1.3.7
- Display the plugin version in the bottom-right corner of the hover info bar, clear of the window resize grip.

## 1.3.6
- Expanded OpenAM-Pulse into a 24-voice polyphonic multi-board rack (`kRackBoards = 24`) enabled by default, with lazy cloning, lazy patch/CC synchronization, and lazy sleeping of boards 1..23 below -80 dBFS so monophonic playback runs on Board 0 at 1-board CPU cost and loudness while chords engage up to 24 full hardware voices.
- Excluded `python`, `python3*`, and `pythonw` helper processes from `LastSessionState` auto-save and updated the toolbar voice telemetry to report live polyphonic voice count.
- Hardened the Windows CI workflow to verify the `Contents/x86_64-win/*.vst3` binary is present and non-empty before `pluginval` and packaging.

## 1.3.5
- Updated the random-program toolbar button label to `P.rn`, added faceplate hover tooltips, widened the `A>B` button, and refreshed preview screenshots with active output metering.
- Direct value entry pre-fills and parses formatted parameter text, popup menus anchor to their target controls, and resetting to default clears active MIDI CC overrides.
- Guarded QWERTY capture during text entry and overlays, released off-keybed glissando drags cleanly, and hardened async dialog lifetimes.

## 1.3.4
- Modulation source 5 reads "LFO 2 * Env 1" on the panel chart, in value text and in menus, as the manual and the firmware give it (it read Env 2).
- With the Pulse firmware, GLB knobs 5 and 6 are labelled Mastertune / Ctrl X and MIDI Channel / ID, and they show, automate and open the menu for those globals. The Pulse+ keeps Select / Value.
- The glide parameter is named "Portamento Time" in hosts and in the hover bar (it read "Glide Rate"; a higher value glides longer). Automation and saved sessions are unchanged.
- LFO 2 Delay at 0 reads OFF, as the hardware display shows it.
- With the Pulse+ firmware, the MOD Select knob shows its fifth unit as CV2, and knobs 4 and 5 then set the CV 2 output source and amount (they changed Mod 1).
- The README says a knob double-click resets it to its default, and its images show the new chart and GLB labels.
- Right-click and Alt-click on a toolbar button or the master volume do nothing. Before, they ran the button, moved the volume to the pointer or reset it to 0 dB.

## 1.3.3
- A note-off that the host sends in an empty (zero-sample) block now ends the note.
- OSC 1 at its lowest pitches no longer drops out for part of each cycle.
- Bypassing the plugin while a ROM loads no longer stalls the audio thread.
- Master Tune sets the restored global tune, so a session reloads at the pitch it was saved at (reloads played 39 cents sharp).
- The SoftClip limiter passes audio below 0.70 of its ceiling unchanged.
- The LIM button stays lit only while the limiter is on.
- Switch parameters restore as fully on or off when a session loads.
- Extended Settings no longer shows tuning and CC profile buttons that Pulse does not use.
- Standalone crash recovery checks the settings file the app writes, and validator runs no longer overwrite the last-session file.
- The ROM search no longer looks for file names that carry a manufacturer name.
- The Guide and the browser hint name the file types the window accepts, and the README lists the CLAP format.
- Cross Mod is the XOR of the OSC 2 and OSC 3 squares, as the firmware produces it, so its level no longer changes with the OSC 3 shape.
- Right-click or Alt-click on a panel knob opens the parameter menu (Alt-click started a value drag).
- The ROM programs P41 to P99 are named "Factory ROM" instead of names that described sounds they do not make.
- The ANALOG quick menu has Lock and MIDI CC items like the other controls.
- Report a 154 s tail, which covers the longest release and the Post-FX delay, so offline bounces keep the whole ring.
- The Alan M Bank A pluck program is renamed "PLK MiniSeven", and the presets README gives the names file's correct SHA-256.
- The README images show the default Master Output level.
