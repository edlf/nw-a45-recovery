// What the device and the simulator (sim_device.c) share.

#include "device.h"

#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>

int run(const char *fmt, ...) {
	char cmd[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(cmd, sizeof(cmd), fmt, ap);
	va_end(ap);
	LOG("run: %s", cmd);
	int rc = system(cmd);
	if (rc == -1 || !WIFEXITED(rc)) {
		LOG("run: did not complete (%d)", rc);
		return -1;
	}
	if (WEXITSTATUS(rc) != 0) {
		LOG("run: exit status %d", WEXITSTATUS(rc));
	}
	return WEXITSTATUS(rc);
}
