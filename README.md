# PRG32-OS

PRG32-OS is a graphical desktop for the [PRG32](https://github.com/riscv-prg32/PRG32) RISC-V console. It revisits the interfaces of GEOS, the Amiga, the Macintosh and the Atari ST within the limits of a single 128 KB cartridge, and it was developed as an exercise in AI-assisted programming. The system runs over the resident firmware and is operated with a mouse, a keyboard or a game controller.

It targets the **ESP32-P4** console only and requires firmware with cartridge ABI 1.21.

![The PRG32-OS desktop](assets/screenshot.png)

A [60-second video](assets/preview.mp4) presents the principal functions.

## Documentation

- [Architecture](docs/architecture.md): the design, its constraints and its rationale.
- [Evaluation](docs/board-test.md): the behaviour observed on the hardware, and what remains unverified.
- [Distribution](docs/distribution.md): the reproducible construction of the cartridge, the video and the Store package.

## What it does

- **Desktop**: overlapping windows that move, resize, maximize, minimize and close, pull-down menus, dialogs, icons. The menu bar shows the network, a card and the time.
- **Cartridges**: lists the cartridges stored in the console's slots with their own icons, shows their details and runs them.
- **Disk**: up to eight documents of up to 12 KB each, kept in the console's save memory.
- **SD Card**: lists and runs the cartridges in `PRG32/CARTS` of the microSD card, and opens the files of PRG32-OS's own folder.
- **Cartridge Store**: the catalog of the console's Cartridge Store, with icons and descriptions. It installs a game into the first empty slot or onto the card, and runs it.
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
| PRG32-OS menu | wheel click | START | |
| Next control | | | Tab |
| Next window | Special menu | Special menu | Ctrl+T |
| Scroll | wheel | click the scroll bar | |

With a mouse connected, the arrow keys move the text cursor in Notepad. Ctrl+S saves, Ctrl+N starts a new document, Ctrl+O opens, Ctrl+I shows the details and Ctrl+W closes the window.

## Windows

The boxes on the right of the front window's title bar minimize it and maximize it; the box on the left closes it. In a maximized window the last box brings back the earlier size and place. A minimized window waits as a button along the bottom of the desktop: click it to bring the window back. A program of one size, such as the Calculator, stays that size in the middle of the maximized window.

## Teletext

The start page offers four services: NOS Teletekst (Netherlands), SVT Text (Sweden), ARD Text (Germany) and the news of CBC Lite (Canada). Type three digits to open a page, use `<` and `>` for its neighbours, or choose a link. Backspace goes back. **Go to...** takes a page number or any web address; `https://` is added when it is missing.

A page is shown as text only. A site that builds its pages with JavaScript has no text to show: RAI Televideo, ORF and teletext.ch are of that kind. Accents are dropped, because the font has none. Addresses are limited to 159 characters and pages to 256 KB.

## Coming back from a game

Running a cartridge replaces PRG32-OS. To come back, hold A+B+Down for two seconds in any game: the console restarts. Standard PRG32 firmware then opens Setup, where **Run Cartridge > PRG32-OS** starts it again. Firmware built with `PRG32_BOOT_SETUP_MODE=0` starts the default cartridge directly: turn on **PRG32-OS is the default cartridge** in the Control Panel for that. Turning it off restores the previous default.

## Limits

These come from the firmware, not from PRG32-OS:

- **On the card, a cartridge sees only `PRG32/CARTS` and its own folder**, `PRG32/DATA/org.riscv-prg32.prg32os/`.
- **A card inserted later is found on request**: open the SD Card window or choose View > Refresh.
- **Icons of stored cartridges come from the Cartridge Store.** The firmware does not let a cartridge read the icon inside another one, so PRG32-OS looks each visible cartridge up in the Store by name. This sends the names to the Store and needs the network. A cartridge the Store does not have shows the plain icon. Icons are not kept after PRG32-OS ends, and take about two seconds each to load. View > Refresh loads them again.
- **The Store installs only into an empty slot.** To replace a game, use the console's SETUP.
- **WAV and MOD files are described, not played.**
- **There is no calendar clock**: the Clock counts from power-on until you set it.

## Build

You need ESP-IDF 5.5 for the RISC-V compiler and a PRG32 checkout with **cartridge ABI 1.21** beside this one, or elsewhere with `PRG32_REPO` set to it. PRG32's `development` branch has it since commit `2379bd0`. The console needs firmware with ABI 1.21 too: older firmware refuses the cartridge.

```sh
source $HOME/esp-idf-v5.5/export.sh
./build.sh
```

This writes `dist/prg32-os-esp32p4.prg32`. Its architecture field says `esp32c6` because that is the SDK's name for the one cartridge format both boards load. Upload it and run it, with your board's port:

```sh
cd ../PRG32
python3 -m prg32 esp32p4 upload ../PRG32-OS/dist/prg32-os-esp32p4.prg32 --port PORT --slot cart8 --command run
```

`tools/gen_assets.py` redraws the icons and copies the firmware's font into `src/assets.h`, which is committed.

## Tests

```sh
tests/run.sh [directory for screenshots]
```

The tests execute the real source against simulated firmware on a computer, under the address and undefined-behaviour sanitizers. They comprise a scripted session with checks and several runs of random input.

## Publishing

`dist/prg32-os-store-1.3.0.zip` is a package ready for submission to the Cartridge Store. [Distribution](docs/distribution.md) explains how it is built and submitted.

## Licence

MIT. The font comes from the PRG32 firmware, also MIT.
