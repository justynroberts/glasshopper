# Design

**Direction (since 2026-12-10): glass instrument.** The owner asked for a Teenage Engineering and Apple feel, Solar icons and a glass look. That request overrides the flat, no-glass look this project started with, and the default `uncodixfy` no-glass and no-gradient rules. What still applies: no eyebrow labels, no decorative copy, and no motion except state changes.

- **Backdrop:** two soft colour fields on near-black (`#09090C`), drawn once into PSRAM. The top-left field is the selected track's colour; the bottom-right one is a hue-rotated companion. Ordered dithering stops RGB565 banding. The backdrop is redrawn only when the selected track changes.
- **Glass:** panels lighten the backdrop through them (white at about 9%), with a bright 1px top edge and a faint border. There's no real blur: the backdrop has no detail to blur, so a lighter tint reads as frosted glass. Corner radius is 14px on keys and pads, 9px on narrow columns and 20px on circles and the dialog. Edges are antialiased.
- **Colour:** each of the 16 tracks has its own hue, spaced 22.5° apart from 18° (orange) round the wheel, at saturation 0.78. The selected track's colour fills the active tab, the track chip, lit pads, notes and slider bars. Text on those fills is ink `#0B0B0E`. Otherwise text is `#F2F2F4`, with grey `#9A9AA2` for secondary text. Red `#FF3B30` means mute, clear or replace; green `#2ED47A` means the SD card is OK.
- **Knobs:** the track page has four OP-1-style dials in blue, green, white and orange (channel, program, note, length). Each is a 270° arc with the value in the middle.
- **Type:** Spleen bitmap mono throughout. 16×32 numerals for BPM, 12×24 for slot numbers, 8×16 for names and values, 6×12 and 5×8 for labels. Labels are lowercase.
- **Icons:** Solar (480 Design, CC BY 4.0), rasterised to alpha masks by `tools/gen_icons.py` and tinted when drawn. The credit is in the info dialog.
- **Layout:** a 48px top bar (play, BPM, track chip, five view tabs, info) above one full-screen view: 4×4 step pads, a 16×12 notes grid, 16 velocity sliders, the track page, the SD files page, or the 4×4 track grid.
- **Recognisable idea:** the whole instrument takes on the colour of the track you're editing: backdrop, tabs, pads and notes.
- **Motion:** see "Motion (0.12)" below.
- **Identity:** the info tab opens a glass dialog with "Made by FintonLabs", fintonlabs.com, the Solar credit, MIDI stats and Update mode.

## Themes (0.9)

- **Glass** (default): blurred ring backdrop, frosted panels, 16 track hues, green highlight (#30D158).
- **Flat** (setup > theme): matte near-black (#121213) with a 16 px dot grid, solid panels with a 1 px edge, corners capped at 4 px, eight solid track colours (orange, blue, green, yellow, red, violet, cyan, pink), white highlight with ink text. Inspired by hardware-instrument screens; no blur, glow or gradients.
- **Studio** (setup > theme, third): neutral mid-grey (#2C2C2C), no backdrop pattern, panels outlined in dark divider lines, corners capped at 2 px, muted pastel track colours (saturation 0.5), amber highlight (#FFA82E). In the spirit of a DAW's dark mode, not a copy of any one product.

## Value panel (0.9.1)

One value fills the view below the top bar: the number in 42 px Logisoso numerals (note names and units in 16x32 Spleen) over a thin range bar, with 112 px keys either side. Tempo has "tap"; every other value has "reset", which goes back to what it was when the panel opened. "Done" is the only white key.

## Menu wheel (0.11)

The six tabs became one menu key showing the current page. It opens twelve 62 px circles on a 126 px ring, clock style, around a 120 px hub that names the item under the finger. Circles stay circles in every theme, though flat and studio cap other corners. The top bar is now four wide keys: play, tempo, track, menu.

## Automation lanes (0.10)

The velocity page has lane keys above its sliders: velocity, two automation lanes, setup. Points are solid bars in the track colour; the value in force between points is a faint white bar, so a sweep can be read at a glance.

## Motion (0.12)

The owner asked for animation. Everything that moves marks an event, lasts under 300 ms with an ease-out, and a touch cuts it short. Setup has a motion switch.

- **Page, track or pattern change:** the new page opens in a circle from the finger, with a 3 px rim in the highlight colour.
- **Bar change:** pads, notes and sliders slide sideways; the top bar and bar keys stay put.
- **Wheel:** twelve circles spiral out of the hub over the page, dimmed to a quarter. The item under the finger swells.
- **Playing:** a lit pad flashes towards white and swells as it sounds; the stop key swells on each beat.
- **Toasts:** rise from the bottom edge and drop away.

## Added in 0.13

- **Record:** holding play turns the play key solid red with "rec". Red also means mute and "sure?"; yellow means solo; orange marks unsaved edits.
- **Tracks page:** cells are 47 px tall to fit a row of four modes (select, mute, solo, rename), so several tracks can be muted or soloed with single taps.
- **Rename:** ten keys across, 45 × 48 px, the one page below the usual 55 × 50 minimum.

## Arp and rhythms (0.14)

- The wheel's "key" place went to "arp"; the key picker stays on the track page.
- A rhythm is drawn, not described: one bar per slot, height is loudness, joined bars are held. In riffs the height is the note. The same drawing is used in the library keys and, larger, on the arp page with the playhead under it.
- Every change is heard while playing, so there is no preview or apply key.

## Website (docs/)

GitHub Pages serves `docs/`: `index.html` is hand-written, `guide.md` and `device.md` go through `_layouts/default.html`. No build step.

- **Idea:** the site wears the device's themes. Glass, flat and studio set the page's colours and corner radius as well as every capture.
- **The tour:** real captures (`site/<theme>/<page>.png`) with buttons over the keys, placed with the firmware's own coordinates from `src/ui.cpp`. If the layout there changes, recapture and update `SPOTS` in `site/tour.js`.
- **Type:** Barlow Semi Condensed, self-hosted, close to the DIN-like numerals on the pads.
- **Motion:** the same circle opening as on the device, off with reduced motion.
