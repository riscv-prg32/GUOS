# Architecture

PRG32OS is one portable cartridge: `prg32os_init`, `prg32os_update` and `prg32os_draw`, called by the firmware about 30 times a second. The cartridge builder compiles a single file, so `src/prg32os.c` includes the rest.

| File | Holds |
|---|---|
| `base.h` | helpers in place of libc, the palette |
| `gfx.h` | framebuffer, clipping, text, the transfer to the screen |
| `vol.h` | settings, the three volumes, the file cache |
| `ui.h` | events, widgets, the window list |
| `dialog.h` | modal dialogs |
| `apps_files.h`, `apps_docs.h`, `apps_desk.h`, `apps_net.h` | the programs |
| `prg32os.c` | pointer, menus, desktop, event routing, the entries |

## Constraints of a cartridge

- 128 KB hold code, constants and variables together. PRG32OS uses all but about 500 bytes of them; there is no heap. Anything new must first free some.
- No library, so no 64-bit division (`udiv64` in the calculator).
- No relocations: a static table must not hold pointers. String tables are arrays of characters.
- There is room for one picture. Paint and the Viewer share `canvas`; `canvas_view` says whose picture it is, and the Viewer asks before it takes the canvas from an open Paint.
- The firmware's main task has a 3.5 KB stack. Buffers are static.

## Drawing

PRG32OS composes the screen in its own 320x200, 16-colour framebuffer (32,000 bytes) and sends only the rows whose hash changed, as 4-bit indexed sprites. Nothing is drawn when nothing happened, apart from a refresh five times a second for clocks and cursors. Redrawing everything from back to front removes the need for damage rectangles.

## Widgets

Widgets are immediate mode: a program is one function that draws its window and tests its controls. It runs twice, in an input pass with drawing muted (`live`, `muted`) and in a draw pass, so what is drawn is what can be clicked. The draw pass also records where the front layer's controls are, for the Tab key.

The window that was pressed keeps the pointer until the button is released. Keys go to the front window, or to the one under Key Caps when that is in front. An Enter or Space no program wants becomes a double or a single click.

## Input

The firmware gives one register of buttons for every device, so PRG32OS separates them:

- A keyboard's letters also press buttons (H is A, W is Up). Buttons that arrive with a typed character are ignored until released.
- Mouse movement also moves the stick axes. They are ignored for 200 ms after the mouse moves.

## Storage

Save slot 0 holds the settings and the Disk's directory; slots 1 to 8 hold one document each. A document is written before the directory, and at start the save slots win over the directory: after a power cut between the two writes, the document comes back as `RESCUEDn`. The firmware refuses a second write to a slot within a second, so settings are written with a retry.

All readers ask `fptr()` for a range of a file. It keeps one 12,000-byte window of the current file, which also serves to compose a BMP and as the flood fill's queue.

## Running a cartridge

`prg32_cart_select_slot()` called from a cartridge only records the request. The firmware loads the new cartridge once the entry has returned.

A cartridge on the card is started the same way with `prg32_cart_card_run()`.

## The network

The firmware does one web request at a time and keeps the answer (`prg32_web_*`). `net_poll()` runs once a frame: it starts the waiting request, again if the firmware is still busy with the last one, and hands the result to `net_done()`. `net_body` says whose answer the firmware holds. The Teletext window keeps the visible page itself, so the Store can use the network without disturbing it; scrolling then fetches the page again.

**Teletext** reads the HTML once, a byte at a time through the file cache (`web_layout`). Words fill a 40-character line, and only the lines in the window are kept, as a letter, a colour pair and a link number. Colours come from class names such as `yellow` and `bg-blue`. A page with a `<pre>` is taken as a teletext page and shown alone, line by line. Links are kept as positions in the page and resolved when they are chosen.

**The Store** asks for six games at a time. `shop_read()` walks the JSON and takes only the top-level strings of the objects in `games`, because each game carries kilobytes of other data.

## What it needs from the firmware

PRG32 cartridge ABI 1.21: the features `sd_carts` (list and run the card's cartridges) and `web` (web requests and Store installs), besides those of ABI 1.20.
