# Distribution and Reproducibility

## 1. Purpose

A program is reusable by others only if its artefacts can be reconstructed from their sources. This document describes the three artefacts of PRG32-OS, namely the cartridge, the preview video and the Cartridge Store package, and states how each is produced and verified.

## 2. The cartridge

`build.sh` compiles the source to assembly with the options of the PRG32 development kit and a few that reduce its size, has the kit assemble and link it, and appends the metadata, the colophon, the icon and a screenshot. The result is `dist/prg32-os-esp32p4.prg32`. The architecture recorded in the file is `esp32c6`, which is the kit's designation for the RISC-V format shared by both PRG32 boards. The program itself is intended for the ESP32-P4.

## 3. The preview video

`tools/preview/make_preview.py` produces `assets/preview.mp4`, of exactly sixty seconds at thirty frames per second. The console can export still images but not a continuous recording, so the video is generated on a computer. The method compiles the unmodified source of PRG32-OS against the test harness and operates it by means of a script (`tools/preview/film.c`). Every pixel within the display is therefore drawn by the program itself.

The surroundings are partly simulated, and a viewer should be aware of the difference. The cartridge slots, the card and the installation of a game are stand-ins, and the delay of the network is fixed. The web page, the Store's catalogue and the icons are authentic, retrieved from the PRG32 site and the public Store. The captions below the display are added afterwards, and the sounds reproduce the notes requested by the interface.

## 4. The Store package

`tools/make_store_bundle.py` assembles `dist/prg32-os-store-VERSION.zip` together with its SHA-256 digest. The archive contains the manifest, the icon, a screenshot, the video and the cartridge. File dates are fixed, so identical inputs yield an identical archive. The tool verifies the cartridge against the limits of the format before writing anything.

The complete procedure is as follows, with a PRG32 checkout that provides ABI 1.22 in `../PRG32` or in `PRG32_REPO`:

```sh
source $HOME/esp-idf-v5.5/export.sh
tests/run.sh
./build.sh
tools/preview/make_preview.py        # needs Pillow, curl and ffmpeg
tools/make_store_bundle.py
```

Publication is a separate and deliberate act. It requires an account on the Store, and submissions are examined by an editor before they appear in the public catalogue:

```sh
cd ../PRG32
python3 -m prg32 store publish-bundle ../PRG32-OS/dist/prg32-os-store-1.4.0.zip --store-url URL --token TOKEN
```

## 5. A note on compatibility

The Store distinguishes cartridges by architecture and not by board or firmware version. A console whose firmware lacks ABI 1.22 may consequently be offered the package, and will refuse to run it. This applies to PRG32 releases up to `v1.9.4`; `v1.9.5` is the first that runs it. The package of version 1.3, which requires ABI 1.21 only, is therefore retained in `dist/`. The description in the catalogue states the requirement for this reason.
