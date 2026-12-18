// Zee's Recovery for the Walkman NW-A45: the menu of the rescue system in the
// RECOVERY partition. See README.md.

#include "device.h"
#include "input.h"
#include "log.h"
#include "storage.h"
#include "style.h"
#include "ui.h"

#include "lvgl/lvgl.h"

#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static uint32_t tick_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

#ifdef HOST_BUILD
int sim_main(int argc, char **argv); // sim_platform.c
#endif


int main(int argc, char **argv) {
	(void)argc;
	(void)argv;
	log_open();
	LOG("Zee's Recovery %s for the %s", ZEES_RECOVERY_VERSION, DEVICE_NAME);
	// A popen()ed writer that dies must not take this process with it.
	signal(SIGPIPE, SIG_IGN);

	lv_init();
	lv_tick_set_cb(tick_ms);

#ifdef HOST_BUILD
	return sim_main(argc, argv);
#else

	// The display driver may not have probed yet.
	for (int i = 0; i < 100 && access("/dev/fb0", F_OK) != 0; i++) {
		usleep(50 * 1000);
	}
	lv_display_t *disp = lv_linux_fbdev_create();
	if (!disp || lv_linux_fbdev_set_file(disp, "/dev/fb0") != LV_RESULT_OK) {
		LOG("no framebuffer, giving up");
		return 1;
	}
	int32_t w = lv_display_get_horizontal_resolution(disp), h = lv_display_get_vertical_resolution(disp);
	LOG("display %dx%d", (int)w, (int)h);
	if (w != PANEL_W || h != PANEL_H) {
		LOG("warning: the %s's panel is %dx%d", DEVICE_NAME, PANEL_W, PANEL_H);
	}

	style_init();
	lv_indev_t *keys = input_init(disp);
	// A card left dirty is asked about by the first page (ui.c).
	ui_init(disp, keys);
	// The backlight comes on once the menu is on the screen.
	lv_refr_now(disp);
	device_backlight_on();

	for (;;) {
		uint32_t idle = lv_timer_handler();
		if (idle > 20) {
			idle = 20;
		}
		usleep(idle * 1000);
	}
#endif
}
