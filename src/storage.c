#include "storage.h"

#include "device.h"
#include "log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

// The card is the first /dev/mmcblkN whose MMC device says "SD": the eMMC
// (mmcblk0 on the Walkman, type "MMC") holds the system and is never
// touched here. Its first partition is tried before the whole disk (a card
// formatted without a partition table).
#define MAX_DISKS 4
static char card_disk[16]; // "mmcblk1", "" when there is no card
static char CANDIDATES[2][32];
#define N_CANDIDATES 2

static bool is_sd(const char *disk) {
	char p[64], type[16] = "";
	snprintf(p, sizeof(p), "/sys/block/%s/device/type", disk);
	FILE *f = fopen(p, "r");
	if (!f) {
		return false;
	}
	int ok = fscanf(f, "%15s", type) == 1;
	fclose(f);
	return ok && strcmp(type, "SD") == 0;
}

// Finds the card again (it may have come or gone) and fills CANDIDATES.
static bool find_card(void) {
	card_disk[0] = '\0';
	CANDIDATES[0][0] = CANDIDATES[1][0] = '\0';
	for (int i = 0; i < MAX_DISKS; i++) {
		char disk[16], dev[32];
		snprintf(disk, sizeof(disk), "mmcblk%d", i);
		snprintf(dev, sizeof(dev), "/dev/%s", disk);
		if (access(dev, F_OK) == 0 && is_sd(disk)) {
			snprintf(card_disk, sizeof(card_disk), "%s", disk);
			snprintf(CANDIDATES[0], sizeof(CANDIDATES[0]), "/dev/%sp1", disk);
			snprintf(CANDIDATES[1], sizeof(CANDIDATES[1]), "/dev/%s", disk);
			return true;
		}
	}
	return false;
}

static const char *const FSTYPES[] = {"vfat", "exfat"};

static bool mounted_here;
static bool writes_blocked; // a repair was skipped: see storage_block_writes()
static char cur_mnt[256]; // where the card is mounted, "" when it is not

static int remount(const char *dir, bool rw) {
	if (!rw) {
		sync();
	}
	unsigned long flags = MS_REMOUNT | MS_NOATIME | (rw ? 0 : MS_RDONLY);
	if (mount(NULL, dir, NULL, flags, NULL) != 0) {
		LOG("storage: remount %s %s: %s", dir, rw ? "rw" : "ro", strerror(errno));
		return -1;
	}
	LOG("storage: %s %s", dir, rw ? "writable" : "read-only");
	return 0;
}

bool storage_card_present(void) { return find_card(); }

long long storage_card_size(void) {
	if (!find_card()) {
		return -1;
	}
	char p[64];
	snprintf(p, sizeof(p), "/sys/block/%s/size", card_disk);
	FILE *f = fopen(p, "r");
	if (!f) {
		return -1;
	}
	long long sectors = -1;
	int ok = fscanf(f, "%lld", &sectors) == 1;
	fclose(f);
	return ok && sectors > 0 ? sectors * 512 : -1; // always 512-byte units in sysfs
}

// Where the card is already mounted, if it is (the rescue system's mdev
// automount puts it under /media).
static int find_existing(char *mnt, size_t mnt_size) {
	if (!find_card()) {
		return -1;
	}
	size_t dl = strlen(card_disk);
	FILE *f = fopen("/proc/mounts", "r");
	if (!f) {
		return -1;
	}
	char dev[128], dir[256];
	int rc = -1;
	while (fscanf(f, "%127s %255s %*s %*s %*d %*d", dev, dir) == 2) {
		if (strncmp(dev, "/dev/", 5) == 0 && strncmp(dev + 5, card_disk, dl) == 0 &&
			(dev[5 + dl] == '\0' || dev[5 + dl] == 'p')) {
			snprintf(mnt, mnt_size, "%s", dir);
			rc = 0;
			break;
		}
	}
	fclose(f);
	return rc;
}

int storage_mount(int timeout_s, char *mnt, size_t mnt_size) {
	if (find_existing(mnt, mnt_size) == 0) {
		LOG("storage: card already mounted at %s", mnt);
		snprintf(cur_mnt, sizeof(cur_mnt), "%s", mnt);
		remount(mnt, false); // whoever mounted it, read-only from here on
		return 0;
	}
	mkdir("/tmp/mnt", 0755);
	mkdir(SD_MOUNT, 0755);

	// The wait is only for the card's node to appear (the MMC driver probes
	// it a moment after boot); once there is one and nothing on it mounts,
	// waiting longer changes nothing.
	for (int waited = 0; waited <= timeout_s * 10; waited++) {
		bool any = false;
		find_card();
		for (size_t i = 0; i < N_CANDIDATES; i++) {
			if (!CANDIDATES[i][0] || access(CANDIDATES[i], F_OK) != 0) {
				continue;
			}
			any = true;
			for (size_t t = 0; t < sizeof(FSTYPES) / sizeof(FSTYPES[0]); t++) {
				if (mount(CANDIDATES[i], SD_MOUNT, FSTYPES[t], MS_NOATIME | MS_RDONLY, NULL) == 0) {
					LOG("storage: %s (%s) mounted read-only at %s", CANDIDATES[i], FSTYPES[t], SD_MOUNT);
					mounted_here = true;
					snprintf(cur_mnt, sizeof(cur_mnt), "%s", SD_MOUNT);
					snprintf(mnt, mnt_size, "%s", SD_MOUNT);
					return 0;
				}
			}
			LOG("storage: %s: cannot mount as vfat or exfat (%s)", CANDIDATES[i], strerror(errno));
		}
		if (any) {
			break;
		}
		usleep(100 * 1000);
	}
	LOG("storage: no card could be mounted");
	return -1;
}

void storage_block_writes(bool block) {
	writes_blocked = block;
	LOG("storage: writing to the card %s", block ? "blocked until it is repaired" : "allowed");
}

bool storage_writes_blocked(void) { return writes_blocked; }

int storage_set_writable(bool rw) {
	if (rw && writes_blocked) {
		LOG("storage: the card was not repaired, so it stays read-only");
		return -1;
	}
	if (!cur_mnt[0]) {
		LOG("storage: no card mounted to make %s", rw ? "writable" : "read-only");
		return -1;
	}
	return remount(cur_mnt, rw);
}

void storage_unmount(void) {
	sync();
	if (cur_mnt[0]) {
		remount(cur_mnt, false); // a card left mounted (not ours) stays read-only
	}
	if (mounted_here) {
		if (umount(SD_MOUNT) == 0) {
			mounted_here = false;
		} else {
			LOG("storage: umount %s: %s", SD_MOUNT, strerror(errno));
		}
	}
	if (!mounted_here) {
		cur_mnt[0] = '\0';
	}
}

// An exFAT boot sector: the "EXFAT   " file system name at offset 3. Its
// VolumeDirty bit is bit 1 of VolumeFlags, little-endian at offset 106.
static bool exfat_volume(const unsigned char *boot, bool *dirty) {
	if (memcmp(boot + 3, "EXFAT   ", 8) != 0) {
		return false;
	}
	*dirty = ((boot[106] | (unsigned)boot[107] << 8) & 0x0002) != 0;
	return true;
}

// A FAT12/16/32 boot sector's FAT_STATE_DIRTY bit (0x01 in its state byte),
// which the kernel's vfat driver sets when it mounts the volume writable and
// clears on a clean unmount. The state byte follows the drive number in the
// extended BPB: offset 37 on FAT12/16, 65 on FAT32 (whose 16-bit FAT size at
// offset 22 is 0); it is only that when the extended boot signature (0x29, or
// the older 0x28) comes after it. The BPB checks keep a partition table -- the
// card's whole disk, read after its first partition -- and an exFAT boot
// sector (zeros where the BPB would be) from passing for one.
static bool fat_volume(const unsigned char *boot, bool *dirty) {
	unsigned bps = boot[11] | (unsigned)boot[12] << 8;
	unsigned spc = boot[13];
	unsigned reserved = boot[14] | (unsigned)boot[15] << 8;
	unsigned fats = boot[16];
	unsigned media = boot[21];
	if ((bps != 512 && bps != 1024 && bps != 2048 && bps != 4096) || spc == 0 ||
		(spc & (spc - 1)) != 0 || reserved == 0 || fats == 0 || fats > 2 ||
		(media != 0xF0 && media < 0xF8)) {
		return false;
	}
	unsigned state = (boot[22] | boot[23]) == 0 ? 65 : 37;
	// Without an extended BPB there is no state byte: a FAT volume, never
	// marked dirty.
	bool ext = boot[state + 1] == 0x29 || boot[state + 1] == 0x28;
	*dirty = ext && (boot[state] & 0x01) != 0;
	return true;
}

// What repairs a card left dirty, and how its exit status reads.
typedef struct {
	const char *fs;   // for the log
	const char *prog; // the fsck
	const char *opt;  // answer everything: the user agreed to the repair as a whole
	bool fat;         // fsck.fat's exit status, not fsck.exfat's
} card_fsck_t;

static const card_fsck_t FSCK_EXFAT = {"exFAT", "/usr/sbin/fsck.exfat", "-y", false};
static const card_fsck_t FSCK_FAT = {"FAT", "/sbin/fsck.fat", "-a", true};

// The fsck for dev's file system, with whether it is marked dirty, or NULL
// for one this does not check (or no volume at all). One 512-byte read.
static const card_fsck_t *volume_fsck(const char *dev, bool *dirty) {
	int fd = open(dev, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		return NULL;
	}
	unsigned char boot[512];
	ssize_t got = pread(fd, boot, sizeof(boot), 0);
	close(fd);
	if (got != (ssize_t)sizeof(boot)) {
		return NULL;
	}
	if (exfat_volume(boot, dirty)) {
		return &FSCK_EXFAT;
	}
	if (fat_volume(boot, dirty)) {
		return &FSCK_FAT;
	}
	return NULL;
}

// The first card node holding an exFAT or FAT volume, in CANDIDATES' order
// (the partition before the whole disk).
static const char *card_volume(const card_fsck_t **fsck, bool *dirty) {
	find_card();
	for (size_t i = 0; i < N_CANDIDATES; i++) {
		if (!CANDIDATES[i][0] || access(CANDIDATES[i], F_OK) != 0) {
			continue;
		}
		*fsck = volume_fsck(CANDIDATES[i], dirty);
		if (*fsck) {
			return CANDIDATES[i];
		}
	}
	return NULL;
}

bool storage_card_dirty(int timeout_s) {
	char mnt[256];
	if (find_existing(mnt, sizeof(mnt)) == 0) {
		return false; // somebody else's mount: not checked under it
	}
	for (int waited = 0; waited <= timeout_s * 10; waited++) {
		if (storage_card_present()) {
			const card_fsck_t *fsck;
			bool dirty = false;
			const char *dev = card_volume(&fsck, &dirty);
			if (!dev || !dirty) {
				return false; // the card is there and nothing on it is dirty
			}
			if (access(fsck->prog, X_OK) != 0) {
				LOG("storage: %s (%s) was not unmounted cleanly and there is no %s", dev, fsck->fs, fsck->prog);
				return false;
			}
			LOG("storage: %s (%s) was not unmounted cleanly", dev, fsck->fs);
			return true;
		}
		usleep(100 * 1000);
	}
	return false;
}

int storage_repair(void) {
	const card_fsck_t *fsck;
	bool dirty = false;
	const char *dev = card_volume(&fsck, &dirty);
	if (!dev) {
		LOG("storage: no exFAT or FAT card to repair");
		return -1;
	}
	if (access(fsck->prog, X_OK) != 0) {
		LOG("storage: no %s to repair %s", fsck->prog, dev);
		return -1;
	}
	// fsck works on the device, not through a mount.
	storage_unmount();
	char mnt[256];
	if (find_existing(mnt, sizeof(mnt)) == 0 && umount(mnt) != 0) {
		LOG("storage: umount %s: %s", mnt, strerror(errno));
		return -1;
	}

	LOG("storage: repairing %s (%s%s)", dev, fsck->fs, dirty ? ", not unmounted cleanly" : "");
	int rc = run("%s %s %s", fsck->prog, fsck->opt, dev);
	bool ok;
	const char *how;
	if (fsck->fat) {
		// fsck.fat: 0 nothing changed, 1 repaired -- clearing the dirty bit
		// is a change, so a dirty card nearly always gets 1 -- or stopped by
		// an error it could not get past (its output says which), 2 usage.
		ok = rc == 0 || rc == 1;
		how = rc == 0 ? "found nothing wrong" : rc == 1 ? "repaired it" : "could not repair it";
	} else {
		// fsck.exfat: 0 clean, 1 errors corrected, 4 errors left, 8 failed.
		ok = rc == 0 || rc == 1;
		how = rc == 0 ? "found nothing wrong" : rc == 1 ? "corrected errors" : "could not repair it";
	}
	LOG("storage: %s: %s %s (%d)", dev, fsck->prog, how, rc);
	if (ok && writes_blocked) {
		storage_block_writes(false);
	}
	return ok ? 0 : 1;
}
