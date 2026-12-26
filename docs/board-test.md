# Evaluation on the Target Hardware

## 1. Objective and method

This document reports the behaviour of PRG32-OS on the physical console. It complements the tests executed on a computer (`tests/run.sh`), which establish functional correctness against simulated firmware but cannot reveal defects in memory allocation, timing or real network services.

The platform was an ESP32-P4 development kit with HDMI output, running in cartridge slot `cart8`. The sessions took place on 25 and 26 December 2026. Input was produced by a game controller and by keys transmitted over the USB protocol. Observations were obtained from the console's programming interface, its log and screenshots. Statements that rest on a user's report are identified as such.

## 2. Version 1.4

The firmware was PRG32 `development` at commit `4a49eff` with the addition of cartridge ABI 1.22. The final package measures 62,753 bytes, with CRC-32 `4ec833c4`. The icons were observed on builds that differ from it only in the embedded screenshot; start, Teletext and frame rate were checked on the final package.

| Observation | Result |
| --- | --- |
| Icons of stored cartridges | shown for all 16 cartridges besides PRG32-OS, among them the three absent from the Store |
| Time to read them again | less than one second for the 15 in view, without a measurable loss of frames |
| Icons in the Cartridge Store, above a maximized Cartridges window | all six of the first page, within 20 s |
| Teletext: NOS page 100 | correct |
| Frame rate at rest | 30 frames per second |
| Heap | about 176 KB free at rest, never below 145 KB |

The evaluation revealed one defect. A maximized Cartridges window occupied all sixteen places for icons, and the Store in front of it obtained none. The front window may now displace icons of the windows behind it.

## 3. Version 1.3

The firmware was PRG32 at commit `2379bd0`, as for version 1.2. The final package measures 62,996 bytes, with CRC-32 `bf9ed08f`. The window controls and the icons were observed on builds of the same session; the last of them differed from the final package only in the embedded screenshot. The final package was checked for start, maximized windows, Teletext and frame rate.

| Observation | Result |
| --- | --- |
| Upload and start | successful; about 175 KB of heap free at rest, never below 146 KB |
| Maximize, minimize, and return from the button at the lower edge | correct; a program of fixed size is centred |
| Return from maximized to windowed | correct |
| Icons of stored cartridges | shown for the 12 cartridges with an entry in the Store that were in view; plain icon for the others |
| Icons in the Cartridge Store | all six of the first page, within 20 s |
| Teletext: NOS page 100, then page 101 by number | correct |
| Frame rate at rest | 30 frames per second |
| Frame rate while icons are loaded | between 8 and 25 frames per second |
| Audio underruns | none added while icons were loaded; about 16 during each upload |

The evaluation revealed one defect. Icons of a window in the background were fetched before those of the front window, so the Store remained without icons for a long time. The front window now takes precedence.

The icon decoder was also compared on the computer with an independent implementation: the results were identical for the icons of all 40 games then in the Store.

## 4. Version 1.2

The firmware was PRG32 `development` at commit `2379bd0`, with cartridge ABI 1.21. The program under test was the 66,573-byte package with CRC-32 `d566ea31`. The published package differs from it only in the embedded screenshot.

| Observation | Result |
| --- | --- |
| Upload and start | successful; about 175 KB of heap free |
| Revised title bars, menu shortcuts and network sign | displayed as designed |
| Teletext: NOS page 100, then page 101 by number | correct |
| Cartridge Store: catalogue | 7 pages listed |
| Frame rate | 30.3 frames per second, no audio underruns in 3 s |
| Lowest free heap since the console started | 146,156 bytes |
| A+B+Down for 200 ms | no action and no restart |
| Other cartridge slots | unchanged |

The keyboard command Ctrl+T and the sign for a present card were verified on the computer only.

## 5. Version 1.1

### 4.1 On the merged firmware

The firmware was the same as in Section 4.

| Observation | Result |
| --- | --- |
| Start and list of cartridges | successful, 14 cartridges; about 176 KB of heap free |
| Installation of a game from the Cartridge Store | successful, as reported by the user; game and slot not recorded |
| Teletext: ten NOS pages by number, twice | the correct page in 20 of 20 cases |
| Teletext: two links selected with Tab and Space | the correct pages; *Back* returned |
| Teletext: SVT, ARD and CBC Lite | displayed |
| Free heap during these requests | about 175 KB, never below 146 KB |
| Frame rate | 30.4 frames per second, no audio underruns in 3 s |
| Console log, as far as captured | no error and no restart |

### 4.2 On the development firmware

The package measured 66,253 bytes, with CRC-32 `5dc1bba9`.

| Observation | Result |
| --- | --- |
| Upload and start | successful; about 71 KB of heap free |
| Teletext: NOS, SVT, ARD and CBC Lite over HTTPS | displayed |
| Installation of Breakout from the Store | written to `cart10`, the first empty slot; other slots unchanged |
| Start of the installed game | successful |
| SD Card window without a card | absence reported, with instructions |
| A+B+Down for 200 ms | no action and no restart |
| A+B+Down for 2.5 s | restart |
| Lowest free heap | 42,704 bytes |

Slot `cart10` was emptied afterwards.

### 4.3 Defects revealed by the hardware

Four defects escaped the tests on the computer, which illustrates the value of evaluation on the target.

1. **Exhaustion of memory in secure connections.** Every HTTPS request failed, because the cryptographic driver could not obtain internal memory suitable for direct access. The first correction moved the allocations of the TLS library to external memory. Independent measurements on the Setup menu showed that occasional failures persisted; the merged firmware therefore also relocates the buffers of the wireless link.
2. **Incomplete addresses.** The firmware returned addresses with an explicit port and without their query, so page numbers were not recognised. The simulated client was subsequently changed to reproduce this behaviour.
3. **Interference with the restart combination.** A+B+Down activated the cartridge beneath the pointer.
4. **Refusal by a remote service.** The text site of NPR rejects the console with error 403. It was replaced by CBC Lite.

## 6. Version 1.0

The program was then named GUOS. The firmware was PRG32 v1.9.3, and the package measured 51,115 bytes, with CRC-32 `031619f9`.

| Observation | Result |
| --- | --- |
| Upload and start | successful; 74,888 bytes of heap free |
| Frame rate, idle desktop | 30.3 frames per second, no audio underruns in 8 s |
| Notepad: entry, saving and reopening | identical text |
| Paint: drawing and saving | `ART.BMP` stored, 11,638 bytes |
| Calculator | 12 * 3.5 = 42 |
| Start of `cart1` from its icon | successful |
| Documents after another cartridge and after a restart | preserved |
| Default-cartridge option | set and restored correctly |

These observations were made on builds of the same day. The final build differed only in the embedded screenshot and was checked for upload, start and Disk.

Two findings influenced later versions. Standard firmware opens Setup at every start, regardless of the default cartridge, and the wording of the option was corrected accordingly. A screenshot taken while the display is changing may combine two frames.

## 7. Threats to validity

The evaluation concerns one board and one display. The observation periods were short, and the network services are outside the control of the authors. The following aspects have not been verified on hardware:

- a physical SD card, including installation onto it (the computer tests use a simulated card);
- a USB mouse and a USB keyboard;
- direct start of the desktop at power-on, which requires firmware built with `PRG32_BOOT_SETUP_MODE=0`;
- pictures, sounds and cartridge files in the viewer;
- the remaining stack of the firmware's web task.
