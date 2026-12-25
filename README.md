# PRG32OS

PRG32OS is an AI-assisted programming exercise: a Graphical User Interface Operating System, that is a GEOS-like desktop for the [PRG32](https://github.com/riscv-prg32/PRG32) console, in the manner of GEOS, the Amiga, the Mac and the Atari ST. It is a cartridge that runs over the resident firmware and is driven with a mouse, a keyboard or a game controller.

It targets the **ESP32-P4** console only.

![The PRG32OS desktop](assets/screenshot.png)

## What it does

- **Desktop**: overlapping windows that move, resize and close, pull-down menus, dialogs, icons.
- **Cartridges**: lists the cartridges stored in the console's slots, shows their details and runs them.
- **Disk**: up to eight documents of up to 12 KB each, kept in the console's save memory.
- **SD Card**: lists and runs the cartridges in `PRG32/CARTS` of the microSD card, and opens the files of PRG32OS's own folder.
- **Cartridge Store**: the catalog of the console's Cartridge Store, with descriptions. It installs a game into the first empty slot or onto the card, and runs it.
- **Teletext**: a 40-column browser for teletext-like web sites, with colours, links and page numbers.
- **Viewer**: text, BMP pictures, WAV and MOD details, the header of a `.prg32` file, and anything else in hexadecimal.
- **Programs**: Notepad, Paint, Calculator, Clock, Puzzle, Key Caps (an on-screen keyboard), Control Panel.

## Controls

| Action | Mouse | Controller | Keyboard |
|---|---|---|---|
| Move the pointer | move | stick or pad | arrow keys |
| Click, drag | left button | A | Space |
| Open (double click) | right button | B | Enter |
| Cancel a dialog | right button | B | Esc |
| PRG32OS menu | wheel click | START | |
| Next control | | | Tab |
| Scroll | wheel | click the scroll bar | |

With a mouse connected, the arrow keys move the text cursor in Notepad. Ctrl+S saves, Ctrl+N starts a new document, Ctrl+O opens, Ctrl+I shows the details and Ctrl+W closes the window.

## Teletext

The start page offers four services: NOS Teletekst (Netherlands), SVT Text (Sweden), ARD Text (Germany) and the news of CBC Lite (Canada). Type three digits to open a page, use `<` and `>` for its neighbours, or choose a link. Backspace goes back. **Go to...** takes a page number or any web address; `https://` is added when it is missing.

A page is shown as text only. A site that builds its pages with JavaScript has no text to show: RAI Televideo, ORF and teletext.ch are of that kind. Accents are dropped, because the font has none. Addresses are limited to 159 characters and pages to 256 KB.

## Coming back from a game

Running a cartridge replaces PRG32OS. To come back, hold A+B+Down for two seconds in any game: the console restarts. Standard PRG32 firmware then opens Setup, where **Run Cartridge > PRG32OS** starts it again. Firmware built with `PRG32_BOOT_SETUP_MODE=0` starts the default cartridge directly: turn on **PRG32OS is the default cartridge** in the Control Panel for that. Turning it off restores the previous default.

## Limits

These come from the firmware, not from PRG32OS:

- **On the card, a cartridge sees only `PRG32/CARTS` and its own folder**, `PRG32/DATA/org.riscv-prg32.prg32os/`.
- **A card inserted later is found on request**: open the SD Card window or choose View > Refresh.
- **The Store installs only into an empty slot.** To replace a game, use the console's SETUP.
- **WAV and MOD files are described, not played.**
- **There is no calendar clock**: the Clock counts from power-on until you set it.

## Build

You need ESP-IDF 5.5 for the RISC-V compiler and a PRG32 checkout with **cartridge ABI 1.21** beside this one, or elsewhere with `PRG32_REPO` set to it. PRG32's `development` branch has it since commit `2379bd0`. The console needs firmware with ABI 1.21 too: older firmware refuses the cartridge.

```sh
source $HOME/esp-idf-v5.5/export.sh
./build.sh
```

This writes `dist/prg32os-esp32p4.prg32`. Its architecture field says `esp32c6` because that is the SDK's name for the one cartridge format both boards load. Upload it and run it, with your board's port:

```sh
cd ../PRG32
python3 -m prg32 esp32p4 upload ../PRG32OS/dist/prg32os-esp32p4.prg32 --port PORT --slot cart8 --command run
```

`tools/gen_assets.py` redraws the icons and copies the firmware's font into `src/assets.h`, which is committed.

## Tests

```sh
tests/run.sh [directory for screenshots]
```

It runs the real source against a stub firmware on the computer, under the address and undefined-behaviour sanitizers: a scripted session with checks, and random input. What was checked on a board is in [docs/board-test.md](docs/board-test.md), and the design in [docs/architecture.md](docs/architecture.md).

## Licence

MIT. The font comes from the PRG32 firmware, also MIT.
