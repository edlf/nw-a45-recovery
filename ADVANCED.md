# Zee's Recovery: advanced topics

How the recovery works inside, for developers. For everyday use see
[README.md](README.md).

- [Source layout](#source-layout)
- [What is still to do](#what-is-still-to-do)
- [Look](#look)
- [Build details](#build-details)
- [Simulator (PC)](#simulator-pc)

## Source layout

| File | What it does |
|---|---|
| `src/main.c` | start-up: the framebuffer (`/dev/fb0`), input, interface, main loop |
| `src/ui.c` | every screen, the menus and the card-repair flow |
| `src/device.c` | battery (`/sys/class/power_supply`), backlight (`/sys/class/backlight`), reboot, reboot to the bootloader, power off |
| `src/storage.c` | the microSD card: found by type, mounted read-only, the dirty check and `fsck` |
| `src/input.c` | keys and touch from `/dev/input/event*` |
| `src/style.c`, `src/battery.c`, `src/battery_icons.c` | colours, font, the battery widget |
| `src/sim_platform.c`, `src/sim_device.c` | the PC simulator (in place of `device.c`, `storage.c` and `input.c`) |
| `src/log.c`, `src/common.c` | the log, and `run()` for shell commands |

The device's name and panel size are in `src/device.h` (`DEVICE_NAME`,
`PANEL_W`, `PANEL_H`).

## What is still to do

The placeholders in `src/ui.c` (`install`, `show_reset`, `show_backup`,
`show_restore`) open a "Not available yet" page. Things to decide for each:

- **Install update**: the package format and which partitions it writes
  (BOOTIMG, `mmcblk0p8`, for the kernel; ANDSYSIMG, `mmcblk0p19`, for the
  root file system), with a read-back check.
- **Factory reset**: what it erases (the userdata partition, `mmcblk0p28`,
  holds the player's settings).
- **Backup and restore**: raw copies of the eMMC partitions to the card.
  The card stays read-only except while a backup writes
  (`storage_set_writable()`), and a card that wasn't repaired is never
  written (`storage_writes_blocked()`).
- **Reboot to U-Boot**: U-Boot should read the `bootloader` restart command
  (for example from a TOPRGU or RTC register the kernel's reboot-mode driver
  sets) and stay in fastboot or its menu.
- **Font**: MiSans (6.5 MB) doesn't fit RECOVERY's 16 MiB, so the device
  draws with the built-in Montserrat. A subset of MiSans with only the
  characters the app uses would be a few tens of KB.

## Look

- Sonix Player's layout (GNOME Adwaita, 12 px rounded cards) in a dark
  violet palette picked for contrast: background `#1b1525`, cards
  `#2c2340`, text `#f5f1fb` (16:1), secondary text `#bdb2d6` (8.9:1).
- Accent `#8257e5` for buttons and the focus ring (white on it 4.7:1); text
  in the accent colour (titles) uses the lighter `#c4a7ff` (8.7:1). Red
  stays for buttons that act at once.
- Font is MiSans via FreeType (`/usr/share/zees-recovery/default.otf`). If
  it's missing, LVGL's built-in Montserrat is used.
- The battery icon is the player's own top-bar icon, with the percentage
  next to it (red at 15% and under, unless charging).
- Main menu rows grow to fill the screen (up to 100 px each).

## Build details

br2-walkman's package `zees-recovery` builds this checkout
(`../recovery`) and puts the app and `S95recovery` into the RECOVERY
initramfs only (`images/rescue-overlay/`, added by `mkrescue.py`). By
hand, the device build takes Buildroot's compiler, FreeType and LVGL
(`sonix-lvgl`):

```sh
make CROSS_CC=... CROSS_STRIP=... PKG_CONFIG_TARGET=... LVGL_DIR=...
```

It writes `build/device/zees_recovery` (stripped) and
`zees_recovery.debug`. The Makefile refuses a device build without
`CROSS_CC`.

The simulator (`make host`) fetches into `deps/` (not in git) on first use:

- LVGL: the commit br2-walkman's `sonix-lvgl` package pins
  (`../br2-walkman/package/sonix-lvgl/sonix-lvgl.mk`), or the `v9.6.0` tag
  when this repository is on its own
- FreeType 2.13.3 (downloaded and checked against its sha256, `FT_SHA256`;
  built static for the PC in `build/host-freetype/`)

`make clean` removes `build/`; `make distclean` also removes `deps/`.

## Simulator (PC)

The interface also runs on a PC against a simulated device: a folder acts
as the card. Nothing outside that folder is touched.

```sh
make host                     # needs libsdl2-dev for the window
mkdir -p build/sim/sd
SIM_DIR=build/sim build/host/zees_recovery_sim
```

Controls:

| PC | Player |
|---|---|
| Mouse | touch |
| Up / Down / Tab | Volume keys |
| Enter | Play/Pause |
| Esc / Backspace | Power |

Reboot and power off quit the simulator.

| Path or variable | Meaning |
|---|---|
| `SIM_DIR` | the simulated device, default `./sim` |
| `$SIM_DIR/sd/` | the card; present if the folder exists |
| `$SIM_DIR/sd_dirty` | the card wasn't unmounted cleanly; a repair removes it |
| `SIM_BATTERY=12` | battery level (default 80) |
| `SIM_CHARGING=1` | on USB power |
| `SIM_CARD_SIZE=bytes` | card capacity in the main menu (default 31914983424, 32 GB) |
| `SIM_FONT=path` | use a different font |

### Screenshots without a window

`--shots DIR` runs a key script and saves PNG screenshots. `make shots`
walks every screen into `build/shots/`. Your own script:

```sh
build/host/zees_recovery_sim --shots /tmp/shots --script "s:main n n e s:advanced"
```

| Command | Meaning |
|---|---|
| `n` / `p` / `e` / `x` | Next / Prev / Enter / Power |
| `s:NAME` | take a screenshot |
| `t:MS` | wait MS milliseconds |
