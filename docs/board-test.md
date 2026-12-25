# Board test, 2026-12-25

## Version 1.1

ESP32-P4 dev kit, HDMI output, PRG32 development firmware with cartridge ABI 1.21,
PRG32OS in slot `cart8`. Final package: 66,253 bytes, CRC-32 `5dc1bba9`. Input was keys sent
over the USB protocol. Results come from the console's API and screenshots.

| Check | Result |
| --- | --- |
| Upload and start | runs; about 71 KB of heap left |
| Frame rate, Teletext page on screen | 30.4 fps, no audio underruns in 3 s |
| Teletext: NOS 100, SVT 100, ARD 100, CBC Lite over HTTPS | shown |
| Teletext: typing `101` on NOS page 100 | page 101 |
| Cartridge Store: catalog | 7 pages, titles and descriptions |
| Install Breakout from the Store | in `cart10`, the first empty slot; other slots unchanged |
| Run it from the Store window | the game starts |
| SD Card window without a card | says so, and how to add one |
| A+B+Down, 200 ms | nothing is opened, no restart |
| A+B+Down, 2.5 s | the console restarts |
| Lowest free heap during all of this | 42,704 bytes |

`cart10` was emptied again afterwards.

Found here and fixed:

- Every HTTPS request failed: the connection used up the internal DMA memory. The
  firmware now gives it PSRAM.
- Page numbers did not work: the firmware returned addresses with `:443` and without
  the part after `?`.
- A+B+Down opened the cartridge under the pointer.
- NPR's text site refuses the console (error 403). CBC Lite took its place.

Not tested on the board: a real SD card, installing onto a card, a USB mouse and a USB
keyboard. The host tests cover the first two with stand-ins.

### On the merged PRG32 firmware

The checks above ran on a development build. The same package then ran on PRG32
`development` at commit `2379bd0`, on the same board:

| Check | Result |
| --- | --- |
| PRG32OS starts and lists the cartridges | yes, 14 cartridges; about 176 KB of heap left |
| Install a game from the Cartridge Store | works, reported by the user; game and slot not noted |
| Teletext: 10 NOS pages by number, twice | the right page 20 times out of 20 |
| Teletext: two links on NOS page 101, chosen with Tab and Space | the right pages; Back returns |
| Teletext: SVT, ARD and CBC Lite | shown |
| Cartridge Store: catalog | shown |
| Free heap during these requests | about 175 KB, never below 146 KB |
| Frame rate | 30.4 fps, no audio underruns in 3 s |
| Console log, as far as captured | no error, no restart |

This matters because, with the first build's memory settings, repeated HTTPS requests
from the Setup menu still failed now and then. The merged firmware changes those
settings. Not measured: how much stack the web task has left.

## Version 1.0

The program was called GUOS then.

ESP32-P4 dev kit, HDMI output, PRG32 firmware v1.9.3, GUOS in slot `cart8`.
Final package: 51,115 bytes, CRC-32 `031619f9`. Input was a controller, and keys
sent over the USB protocol. Results come from the console's API and screenshots.

| Check | Result |
| --- | --- |
| Upload and start | runs; 74,888 bytes of heap left |
| Frame rate, idle desktop | 30.3 fps, no audio underruns in 8 s |
| Cartridges window | lists all 12 stored cartridges |
| Notepad: type, save, open in the viewer | text identical |
| Paint: draw a line, save | `ART.BMP` stored, 11,638 bytes |
| Calculator | 12 * 3.5 = 42 |
| Run `cart1` from its icon | the game starts |
| Documents after another cartridge ran, and after a restart | still there |
| Default cartridge option | on: `cart8`; off: the previous default again |

The functional checks ran on builds from the same day. The last build differs only
in the embedded screenshot; it was checked for upload, start and Disk.

### Found here

The option was first named "Start PRG32OS at power-on". Standard firmware is built
with `PRG32_BOOT_SETUP_MODE=1` and opens Setup at every boot, whatever the default
cartridge is. The option and the instructions now say so.

A screenshot taken while the screen changes can mix two frames.

### Not tested on the board

- A USB mouse and a USB keyboard: none was connected.
- The SD card: none was inserted. The host tests cover it with a simulated card.
- Direct start at power-on: it needs firmware with `PRG32_BOOT_SETUP_MODE=0`.
- Opening a saved picture, WAV, MOD or `.prg32` file in the viewer: host tests only.
