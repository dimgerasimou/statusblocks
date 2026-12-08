/* See LICENSE file for copyright and license details. */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>

#define KERNEL_C

#include "utils.h"
#include "config.h"

int
main(int argc, char *argv[])
{
	struct utsname un;
	char           rich[sizeof(icon_kernel) + sizeof(un.release) + 1];
	char           tip[sizeof(un.sysname) + sizeof(un.release) + 2];

	set_name("statusblocks-kernel");
	getaction(NULL, 0, argc, argv);

	if (uname(&un) != 0) {
		warn("uname():");
		snprintf(un.sysname, sizeof(un.sysname), "Linux");
		snprintf(un.release, sizeof(un.release), "--");
	}

	snprintf(tip, sizeof(tip), "%s %s", un.sysname, un.release);

	/* strip a suffix like "-arch1-1" */
	un.release[strcspn(un.release, "-")] = '\0';

	snprintf(rich, sizeof(rich), "%s %s", icon_kernel, un.release);
	output(&(struct Output){
		.cls        = "sys_nrm",
		.text       = un.release,
		.alt        = "kernel",
		.tooltip    = tip,
		.percentage = NO_PERCENT,
		.rich       = rich,
		.plain      = un.release,
	});

	return 0;
}
