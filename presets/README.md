# Bundled Presets

**Alan M Bank A** is a 40-patch monophonic bank authored by Alan Marcero and embedded read-only as the default startup bank (first in the OpenAM-Pulse Patch & Bank Browser and quick patch menu, opening on `P01 - BA AlwaysMoog` when no saved session is restored). No proprietary Waldorf ROMs or factory dumps are included.

## Files

| File | Size | SHA-256 | Notes |
|---|---|---|---|
| `Alan_M_Pulse_Bank_A.syx` | 3,080 bytes | `f92634ac62e2c4fdb0f0fa9ad51f24bfc6cf7bf11d0c07db4a289287a37dd5ea` | 40 x 77-byte Waldorf Pulse `SNDP` frames (`P01..P40`, slots `0..39`, broadcast device ID `0x7F`, exact `sum(msg[6..74]) & 0x7F` checksums) |
| `Alan_M_Pulse_Bank_A_names.txt` | 479 bytes | `b745ec60a530fba178c3c503702ca031035be0c665edf71c56c33498c5bdfaa7` | 40 ASCII patch names (one per line); raw Waldorf Pulse 77-byte SysEx carries no name field |

## Contents

- **40 monophonic slots** curated from 50 4-pole (24 dB/oct) Moog Phatty patches, tuned and mapped for the Waldorf Pulse / Pulse+ v2.01 hardware engine.
- **Categories:** 20 Bass (`P01..P20`), 18 Lead (`P21..P38`), 2 Pluck (`P39..P40`).
- **License:** Authored by Alan Marcero; released under the repository's [MIT License](../LICENSE).

## Loading notes

- **In OpenAM-Pulse:** On fresh startup, OpenAM-Pulse automatically loads slot 0 (`P01 - BA AlwaysMoog`) into the edit buffer via a single 77-byte `SNDP` frame (leaving 93C66 User RAM slots `P01..P40` untouched). Step through `P01..P40` with `<` / `>` or the patch banner scroll wheel, or open the quick patch menu / Patch & Bank Browser to switch between **Alan M Bank A**, User RAM, and Factory ROM. Audio output still requires a user-supplied Pulse / Pulse+ v2.01 EPROM; if no ROM is loaded yet, selecting a patch degrades gracefully and applies automatically once a ROM is loaded.
- **Manual `.syx` import / hardware:** When importing the full 3,080-byte `.syx` file manually into OpenAM-Pulse, use an audio buffer size of `<= 256` samples (or send individual 77-byte frames) so the post-load sync request does not interleave mid-stream. On real Waldorf Pulse hardware, allow ~180 ms between messages when storing to EEPROM.
