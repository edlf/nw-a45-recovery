#include "device.h"

#include "log.h"

#include <dirent.h>
#include <linux/reboot.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef POWER_SUPPLY_DIR // overridable for testing on a PC against a made-up tree
#define POWER_SUPPLY_DIR "/sys/class/power_supply"
#endif
#define BACKLIGHT_DIR "/sys/class/backlight"

static int read_int_file(const char *path, int *out) {
	FILE *f = fopen(path, "r");
	if (!f) {
		return -1;
	}
	int ok = fscanf(f, "%d", out) == 1;
	fclose(f);
	return ok ? 0 : -1;
}

static int read_str_file(const char *path, char *out, size_t size) {
	FILE *f = fopen(path, "r");
	if (!f) {
		return -1;
	}
	char *r = fgets(out, (int)size, f);
	fclose(f);
	if (!r) {
		return -1;
	}
	out[strcspn(out, "\r\n")] = '\0';
	return 0;
}

static int write_int_file(const char *path, int v) {
	FILE *f = fopen(path, "w");
	if (!f) {
		return -1;
	}
	int rc = fprintf(f, "%d\n", v) > 0 ? 0 : -1;
	return fclose(f) == 0 ? rc : -1;
}

// The first supply of type Battery with a capacity gives the level; charging
// is its status (Charging or Full), or any other supply online.
void battery_read(battery_t *out) {
	out->capacity = -1;
	out->charging = false;
	DIR *d = opendir(POWER_SUPPLY_DIR);
	if (!d) {
		return;
	}
	struct dirent *e;
	char path[300], buf[32];
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') {
			continue;
		}
		snprintf(path, sizeof(path), POWER_SUPPLY_DIR "/%s/type", e->d_name);
		if (read_str_file(path, buf, sizeof(buf)) < 0) {
			continue;
		}
		if (strcmp(buf, "Battery") == 0) {
			int v;
			snprintf(path, sizeof(path), POWER_SUPPLY_DIR "/%s/capacity", e->d_name);
			if (out->capacity < 0 && read_int_file(path, &v) == 0) {
				out->capacity = v < 0 ? 0 : v > 100 ? 100 : v;
			}
			snprintf(path, sizeof(path), POWER_SUPPLY_DIR "/%s/status", e->d_name);
			if (read_str_file(path, buf, sizeof(buf)) == 0 &&
				(strcmp(buf, "Charging") == 0 || strcmp(buf, "Full") == 0)) {
				out->charging = true;
			}
		} else {
			int online;
			snprintf(path, sizeof(path), POWER_SUPPLY_DIR "/%s/online", e->d_name);
			if (read_int_file(path, &online) == 0 && online) {
				out->charging = true;
			}
		}
	}
	closedir(d);
}

void device_reboot(void) {
	LOG("rebooting");
	sync();
	reboot(RB_AUTOBOOT);
}

void device_poweroff(void) {
	LOG("powering off");
	sync();
	reboot(RB_POWER_OFF);
}

void device_reboot_bootloader(void) {
	LOG("rebooting to the bootloader");
	sync();
	syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART2, "bootloader");
	reboot(RB_AUTOBOOT); // RESTART2 refused: a plain reboot
}

// Every backlight that is off goes to half its range; one already on is
// left as it is.
void device_backlight_on(void) {
	DIR *d = opendir(BACKLIGHT_DIR);
	if (!d) {
		LOG("backlight: no " BACKLIGHT_DIR);
		return;
	}
	struct dirent *e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') {
			continue;
		}
		char path[300];
		int cur = 0, max = 0;
		snprintf(path, sizeof(path), BACKLIGHT_DIR "/%s/bl_power", e->d_name);
		write_int_file(path, 0); // FB_BLANK_UNBLANK
		snprintf(path, sizeof(path), BACKLIGHT_DIR "/%s/max_brightness", e->d_name);
		read_int_file(path, &max);
		snprintf(path, sizeof(path), BACKLIGHT_DIR "/%s/brightness", e->d_name);
		if (read_int_file(path, &cur) == 0 && cur > 0) {
			LOG("backlight: %s already on (%d)", e->d_name, cur);
			continue;
		}
		int want = max > 1 ? max / 2 : 1;
		if (write_int_file(path, want) == 0) {
			LOG("backlight: %s on (%d of %d)", e->d_name, want, max);
		} else {
			LOG("backlight: %s cannot be written", e->d_name);
		}
	}
	closedir(d);
}
