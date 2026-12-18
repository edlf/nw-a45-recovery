# Zee's Recovery for the Walkman NW-A45

A recovery menu for the Sony Walkman NW-A45 on the mainline kernel, made
from Zee's Recovery for the HiBy players with everything HiBy-specific
taken out. It's a small LVGL app, controlled by touch or the side keys.

**Status: a template.** The menu, the battery and microSD status, the card
repair and the reboots work. Installing updates, factory reset, backup and
restore are placeholders that say "Not available yet" until they're written
for the Walkman's eMMC.

br2-walkman builds it (package `zees-recovery`) into the RECOVERY
initramfs only, where `S95recovery` starts it. It isn't in the normal
system.

<p>
  <img src="assets/screenshots/main.png" width="160" alt="Main menu">
  <img src="assets/screenshots/advanced.png" width="160" alt="Advanced menu">
  <img src="assets/screenshots/reboot-uboot.png" width="160" alt="Reboot to U-Boot">
</p>

For internals, build details and the PC simulator, see
[ADVANCED.md](ADVANCED.md).

## Entering the recovery

The recovery is the rescue system in the RECOVERY partition (br2-walkman's
`boot.img`). Start it from the U-Boot menu (hold **Volume down** at
power-on, then **Boot recovery**), or from fastboot:

```sh
fastboot oem run:"bootwalkman recovery"
```

## Controls

| Key | Action |
|---|---|
| Volume up / Previous | move up |
| Volume down / Next | move down |
| Play/Pause | select |
| Power | back |

## Menu

| Main menu | |
|---|---|
| Install update | placeholder |
| Factory reset | placeholder |
| Advanced | more options, below |
| Reboot to system | |
| Power off | |

| Advanced | |
|---|---|
| Back up partitions | placeholder |
| Restore backup | placeholder |
| Reboot to U-Boot | restarts into U-Boot, for its menu and USB fastboot |
| Repair microSD card | checks and repairs the card's FAT or exFAT file system (shown with a card in) |

Good to know:

- The microSD card is found by its type (`SD`), so the eMMC (`mmcblk0`)
  is never mounted, repaired or written here.
- The card is only ever mounted read-only.
- If the card wasn't unmounted cleanly, you're asked at start-up whether to
  repair it. A repair isn't offered below 20% battery unless the player is
  charging.
- **Reboot to U-Boot** reboots with the `bootloader` restart command.
  U-Boot doesn't read that command yet, so for now it's a plain reboot. It
  lands in U-Boot while U-Boot's `walkman_start` is `fastboot` (the
  development setting), or with Volume down held.

## On the player

| | |
|---|---|
| App | `/usr/bin/zees_recovery` |
| Start script | `/etc/init.d/S95recovery` (restarts the app if it exits) |
| Font | `/usr/share/zees-recovery/default.otf`, not installed by br2-walkman (too big for RECOVERY): LVGL's built-in Montserrat is used |
| Log | `/tmp/zees_recovery.log`; its output also in `/var/log/zees_recovery.log` |
