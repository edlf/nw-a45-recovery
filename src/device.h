#ifndef DEVICE_H
#define DEVICE_H

#include <stdbool.h>
#include <stddef.h>

// The player under the recovery: battery, backlight, reboots. The simulator
// (sim_device.c) has its own copy of all of it.

// The name shown on the screen.
#define DEVICE_NAME "Walkman NW-A45"

// The panel: only checked, to warn about a wrong framebuffer.
#define PANEL_W 480
#define PANEL_H 800

// Battery, from /sys/class/power_supply. capacity is -1 when unknown.
typedef struct {
	int capacity;
	bool charging; // charging, full, or on external power
} battery_t;
void battery_read(battery_t *out);

// sync(), then reboot / power off. Do not return on the device.
void device_reboot(void);
void device_poweroff(void);

// Reboots with "bootloader" as the restart command, for U-Boot's menu and
// fastboot. U-Boot does not read the command yet: until it does, this is a
// plain reboot, which lands in U-Boot when its walkman_start is "fastboot"
// (or with Volume down held for the menu). Does not return on the device.
void device_reboot_bootloader(void);

// The backlight on, if it is off: called once the first frame is drawn.
void device_backlight_on(void);

// system() with the command logged and its exit status returned (-1 when it
// did not run).
int run(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif /* DEVICE_H */
