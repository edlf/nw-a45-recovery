// The device, simulated for the PC build (make host). Replaces device.c and
// storage.c; nothing here touches the machine beyond $SIM_DIR.
//
//   $SIM_DIR            default ./sim (relative to where it is started)
//   $SIM_DIR/sd/        the microSD card: present when the folder exists
//   $SIM_DIR/sd_dirty   the card was not unmounted cleanly (a repair removes it)
//   SIM_BATTERY=N       battery percentage (default 80)
//   SIM_CHARGING=1      on USB power
//   SIM_CARD_SIZE=N     the card's size in bytes
//
// Reboot and power off log what the device would do and quit.

#include "device.h"
#include "log.h"
#include "storage.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *sim_dir(void) {
	const char *d = getenv("SIM_DIR");
	return d && d[0] ? d : "sim";
}

static void sim_path(char *out, size_t size, const char *name) { snprintf(out, size, "%s/%s", sim_dir(), name); }

// --- device.h

void battery_read(battery_t *out) {
	const char *b = getenv("SIM_BATTERY");
	out->capacity = b ? atoi(b) : 80;
	out->charging = getenv("SIM_CHARGING") != NULL;
}

void device_reboot(void) {
	LOG("sim: the device would reboot now");
	exit(0);
}

void device_reboot_bootloader(void) {
	LOG("sim: the device would reboot to U-Boot now");
	exit(0);
}

void device_poweroff(void) {
	LOG("sim: the device would power off now");
	exit(0);
}

void device_backlight_on(void) { LOG("sim: backlight on"); }

// --- storage.h

bool storage_card_present(void) {
	char p[512];
	struct stat st;
	sim_path(p, sizeof(p), "sd");
	return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

// SIM_CARD_SIZE=bytes, default a 32 GB card's 31914983424.
long long storage_card_size(void) {
	if (!storage_card_present()) {
		return -1;
	}
	const char *e = getenv("SIM_CARD_SIZE");
	return e && e[0] ? atoll(e) : 31914983424LL;
}

// Read-only as on the player: the card folder (not what is in it) loses its
// write bit, so making a file or folder in its top fails as a read-only mount
// would. Writes deeper down are not caught.
static int sim_card_mode(bool rw) {
	char p[512];
	sim_path(p, sizeof(p), "sd");
	if (chmod(p, rw ? 0755 : 0555) != 0) {
		LOG("sim: chmod %s: %s", p, strerror(errno));
		return -1;
	}
	LOG("sim: card %s", rw ? "writable" : "read-only");
	return 0;
}

// The simulator's card is a folder; it is "dirty" while a file named sd_dirty
// sits beside it, which a repair removes.
static bool sim_writes_blocked;

bool storage_card_dirty(int timeout_s) {
	(void)timeout_s;
	char p[512];
	sim_path(p, sizeof(p), "sd_dirty");
	return storage_card_present() && access(p, F_OK) == 0;
}

int storage_repair(void) {
	if (!storage_card_present()) {
		return -1;
	}
	LOG("sim: repairing the card");
	sleep(2); // something to watch
	char p[512];
	sim_path(p, sizeof(p), "sd_dirty");
	remove(p);
	if (sim_writes_blocked) {
		storage_block_writes(false);
	}
	return 0;
}

void storage_block_writes(bool block) {
	sim_writes_blocked = block;
	LOG("sim: writing to the card %s", block ? "blocked until it is repaired" : "allowed");
}

bool storage_writes_blocked(void) { return sim_writes_blocked; }

int storage_mount(int timeout_s, char *mnt, size_t mnt_size) {
	(void)timeout_s;
	if (!storage_card_present()) {
		LOG("sim: no card (%s/sd does not exist)", sim_dir());
		return -1;
	}
	sim_path(mnt, mnt_size, "sd");
	sim_card_mode(false);
	return 0;
}

int storage_set_writable(bool rw) {
	if (rw && sim_writes_blocked) {
		LOG("sim: the card was not repaired, so it stays read-only");
		return -1;
	}
	return storage_card_present() ? sim_card_mode(rw) : -1;
}

void storage_unmount(void) {
	if (storage_card_present()) {
		sim_card_mode(false);
	}
}
