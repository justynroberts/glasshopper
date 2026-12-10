# Design

Flat and solid, like a piece of hardware. It is deliberately not glass: the last projects in `~/work` (jsm-migrate, klaxon, grandpaknows) all went glass.

- **Palette:** Obsidian Depth. Background `#0f0f0f`, surfaces `#1a1a1a`, 1px borders `#333333`, text `#f5f5f5`, secondary text `#9a9a9a`.
- **Accent:** teal `#00d4aa` marks active things only (a held pad, an active step, a ready connection). Pink `#ff6b9d` is reserved for the playhead and the touch marker.
- **Type:** Spleen, a monospaced bitmap font from U8g2 (`u8g2_font_spleen8x16_mr`). One family throughout.
- **Shape:** 6px corners on pads and buttons, 8px on the one dialog. No shadows and no gradients. Elements are told apart by fill and border.
- **Layout:** 480×320 landscape. A 40px top bar (name, uptime, USB state, info button), then the working area. Pads fill the full width along the bottom, so they are easy to reach with a thumb.
- **Recognisable idea:** a pad lights up solid teal while you hold it. Lit cells are the only colour on the screen, so the pattern you are playing is the picture.
- **Motion:** none. The screen redraws on state changes and once a second for the uptime counter.
- **Identity:** the "i" button at the top right opens a dialog with "Made by FintonLabs" and fintonlabs.com, plus Update mode (reboot into the bootloader).
