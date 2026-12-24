# OpenAM-Pulse changes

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
- The Alan M Bank A program "PLK MogsSeven" is now "PLK MiniSeven", and the presets README gives the names file's correct SHA-256.
- The README images show the default Master Output level.
