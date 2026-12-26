# The Architecture of PRG32-OS

## 1. Introduction

PRG32-OS investigates how much of a classical graphical desktop can be reconstructed inside a single PRG32 cartridge. The historical references are GEOS, the Amiga Workbench, the Macintosh Finder and Atari's GEM, all of which offered overlapping windows, menus and direct manipulation on machines with very little memory. The question remains instructive today, because a PRG32 cartridge imposes comparable limits: 128 KB for code, constants and variables, no operating system underneath other than the resident firmware, and a 320x200 display.

The system is not an operating system in the strict sense. Scheduling, device drivers, networking and storage belong to the PRG32 firmware, and PRG32-OS reaches them through the cartridge ABI. What it contributes is the layer that users of the historical systems would have recognised as the system itself: a desktop, a window manager, a file browser, a program launcher and a set of accessories.

This document describes the design and the reasons behind it. The companion document, [board-test.md](board-test.md), reports the evaluation.

## 2. The execution environment

The design follows from five properties of a portable cartridge.

1. **Memory is a single budget.** Code, constants and variables share 128 KB, and there is no heap. Version 1.4 leaves 1,064 bytes unused. Every addition must therefore be paid for by a simplification elsewhere.
2. **There is no C library.** The few primitives required are supplied in `base.h`. The absence of compiler support routines also excludes 64-bit division, which the calculator performs by shift and subtraction.
3. **There are no relocations.** A static table must not contain pointers, so tables of strings are stored as two-dimensional arrays of characters.
4. **The stack is small.** Cartridge code runs on the firmware's main task, whose stack is 3.5 KB. Large buffers are static.
5. **One source file is compiled.** `src/prg32os.c` includes the other files, which are divided by responsibility.

| File | Responsibility |
|---|---|
| `base.h` | Freestanding helpers and the palette |
| `gfx.h` | Framebuffer, clipping, text and transfer to the display |
| `vol.h` | Settings, storage volumes and the file cache |
| `ui.h` | Events, widgets and the window list |
| `dialog.h` | Modal dialogs |
| `apps_files.h`, `apps_docs.h`, `apps_desk.h`, `apps_net.h` | Programs |
| `png.h` | Cartridge icons: a PNG reader and a small cache |
| `prg32os.c` | Pointer, menus, desktop, event routing and the three cartridge entry points |

The firmware calls `prg32os_init` once, and `prg32os_update` and `prg32os_draw` about thirty times a second.

## 3. Rendering

The screen is composed in a private framebuffer of 32,000 bytes, with sixteen colours at four bits per pixel. Historical systems tracked damaged rectangles in order to redraw as little as possible. PRG32-OS adopts the opposite strategy: whenever something may have changed, it repaints the entire scene from back to front. It then computes a hash of each row and transmits only those rows whose hash differs from that of the previous frame.

This division places the economy where the cost lies. Painting in internal memory is cheap, whereas transfer to the display is not. The approach also removes the bookkeeping of damage regions, a traditional source of defects in window managers. When no event has occurred, nothing is painted, apart from a refresh five times a second for clocks and cursors.

## 4. The interaction model

### 4.1 Immediate-mode widgets

Each program is a single function that both draws its window and interprets its input. The function is executed twice. In the input pass, drawing is suppressed and events are visible; in the drawing pass, the reverse holds. Since the same code determines where a control appears and where it responds, the two cannot diverge. The method also dispenses with persistent widget objects, for which there would be no memory.

### 4.2 Windows

There is one window of each kind, so an index suffices as its identity. An array records the order from back to front. The window in which a button was pressed retains the pointer until release, the wheel acts on the window beneath the pointer, and keys are delivered to the front window. The on-screen keyboard is an exception: when it is in front, its keys go to the window behind it.

Version 1.2 revises the visual hierarchy. The front window carries a solid dark title bar and the others a grey one, a distinction that is easier to perceive at this resolution than the striped bars used previously. The menu bar reports the presence of a card and the state of the network, and the menus display the keyboard equivalents of their commands. The command *Next Window* (Ctrl+T) raises the rearmost window, so repeated use visits every window without a pointing device.

Version 1.3 adds controls to minimize and maximize a window. A minimized window leaves the stacking order and is represented by a button at the lower edge of the desktop. A maximized window remembers its former geometry, and nothing behind it is painted. Programs with a fixed layout are centred rather than stretched.

### 4.3 Unification of input devices

The firmware reports a controller, a keyboard and a mouse through one register of buttons. This is convenient for games and ambiguous for a desktop, because a typed letter may also appear as a button and mouse movement as a deflection of the stick. PRG32-OS separates the sources by two rules:

- a button that arrives together with a typed character is ignored until it is released;
- the stick is ignored for 200 ms after any movement of the mouse.

A third rule reserves A and B pressed together, which form part of the console's restart combination and must not activate whatever lies beneath the pointer.

Every function is reachable without a mouse. The drawing pass records the position of each visible control, and the Tab key moves the pointer from one to the next.

## 5. Storage

Three volumes are presented. *Cartridges* reflects the slots of the console. *Disk* holds up to eight documents in the cartridge's save memory. *SD Card* combines the cartridges in `PRG32/CARTS` with the documents in the folder reserved for this program.

Save slot 0 contains the settings and the directory of the Disk, and slots 1 to 8 contain one document each. Consistency after a loss of power is obtained by ordering alone. A document is written before the directory that refers to it, and at start-up the contents of the slots prevail over the directory. An interrupted operation consequently leaves a recoverable document, named `RESCUEDn`, rather than a missing one.

All readers obtain their data through one function, which maintains a window of 12,000 bytes over the current file. The same memory serves to compose a picture for saving and to hold the queue of the flood-fill algorithm. These uses never coincide.

The program's identifier, `org.riscv-prg32.prg32os`, names both the save area and the folder on the card. It was deliberately preserved when the project was renamed, so that documents created with earlier versions remain accessible.

## 6. Execution of other cartridges

A cartridge cannot return to its caller, because the new program occupies the same memory. A request to run a cartridge is therefore only recorded, and the firmware performs the substitution once the current entry point has returned. PRG32-OS asks for confirmation when unsaved work would be lost. The user returns to the desktop by restarting the console.

## 7. Networking

The firmware performs one web request at a time, in a task of its own, and retains the answer. A small state machine, advanced once per frame, starts the pending request, repeats it if the firmware is still occupied and passes the result to its owner. The interface consequently never blocks.

### 7.1 The Teletext browser

Several European broadcasters continue to publish teletext as simple web pages. The browser interprets such pages, and text-oriented sites in general, on a grid of forty columns. The document is read once, one byte at a time, without the construction of a tree. Only the visible lines are retained, each cell holding a character, a pair of colours and the number of a link. Links are stored as positions within the document and resolved when they are selected. Pages whose content is generated by scripts lie outside the scope of this method.

### 7.2 The Cartridge Store

The catalogue is requested six entries at a time. A streaming reader of JSON extracts the few fields required and discards the remainder, which amounts to several kilobytes for each game. Installation is delegated to the firmware, which verifies the cartridge and writes it to the first empty slot or to the card.

### 7.3 Cartridge icons

The icon of a cartridge is a PNG image of arbitrary size. That of a stored cartridge is read from its slot through `prg32_cart_icon_read`, which ABI 1.22 introduced for this purpose; that of a game in the Store is downloaded. Version 1.3 lacked the first means. It searched the Store for the name of each stored cartridge, which disclosed the names, required the network, and failed for cartridges absent from the catalogue.

Requests originate in the drawing pass: an icon that is drawn and not available is asked for, one at a time. A slot is read in the next frame; the Store is consulted only while no other program requires the connection. Sixteen icons are retained. A new one replaces the one unused for longest. The front window may also displace icons still visible behind it, since a maximized window can occupy every place.

The decoder needs a window of 32 KB, which the cartridge cannot spare. It borrows the framebuffer, since the scene is repainted in full afterwards, and places its tables in the file cache. Each icon is averaged to 24x24 pixels and reduced to the sixteen colours of the desktop.

### 7.4 Economies of code

The space for these functions was obtained from the machine code. The kit links without relaxation, so an ordinary call occupies eight bytes; a macro in `base.h` replaces it by a single jump, which spans the whole cartridge. The entry and exit sequences of functions are shared (`-msave-restore`), and the built-in icons are stored as runs of equal pixels.

## 8. Security considerations

Web connections are encrypted and authenticated by the firmware. A cartridge has access only to its own folder on the card and to the directory of cartridges. Installation never overwrites an occupied slot. The names of stored cartridges do not leave the console. Images are treated as untrusted: every length, distance and size is checked, and damaged files are part of the tests. The browser executes no scripts, stores no cookies and submits no forms.

## 9. Limitations

PRG32-OS targets the ESP32-P4 and requires cartridge ABI 1.22, specifically the features `sd_carts`, `web` and `cart_icon`. Programs do not run concurrently with cartridges. Sound files are described and not played, and the console provides no calendar clock. The remaining memory is insufficient for a further program of significant size without a reduction elsewhere.
