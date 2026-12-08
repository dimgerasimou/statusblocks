/* See LICENSE file for copyright and license details. */

#define _POSIX_C_SOURCE 200809L

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define MEMORY_C
#define BUF_SIZE 256
#define LEN(a)   (sizeof(a) / sizeof((a)[0]))

#include "utils.h"
#include "config.h"

struct Meminfo {
	long total;      /* KiB */
	long avail;
	long swaptotal;
	long swapfree;
};

/* Fills 'm' from /proc/meminfo. Returns 0 on success, -1 otherwise. */
static int
getmeminfo(struct Meminfo *m)
{
	static const struct {
		const char *key;
		size_t      off;
	} fields[] = {
		{ "MemTotal:",     offsetof(struct Meminfo, total)     },
		{ "MemAvailable:", offsetof(struct Meminfo, avail)     },
		{ "SwapTotal:",    offsetof(struct Meminfo, swaptotal) },
		{ "SwapFree:",     offsetof(struct Meminfo, swapfree)  },
	};

	char  buffer[BUF_SIZE];
	FILE *fp;

	m->total = m->avail = m->swaptotal = m->swapfree = -1;

	fp = fopen("/proc/meminfo", "r");
	if (!fp) {
		warn("fopen() failed for: \"/proc/meminfo\":");
		return -1;
	}

	while (fgets(buffer, sizeof(buffer), fp)) {
		for (size_t i = 0; i < LEN(fields); i++) {
			size_t len = strlen(fields[i].key);
			long  *val = (long *)((char *)m + fields[i].off);

			if (strncmp(buffer, fields[i].key, len) == 0 &&
			    sscanf(buffer + len, "%ld", val) != 1)
				*val = -1;
		}
	}

	fclose(fp);

	if (m->total <= 0 || m->avail < 0) {
		warn("Failed to parse MemTotal/MemAvailable");
		return -1;
	}

	if (m->avail > m->total)
		m->avail = m->total;

	return 0;
}

static double
gib(const long kib)
{
	return (double)kib / 1024.0 / 1024.0;
}

static void
task_manager(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	execute_term((char **)args_task_manager);
}

int
main(int argc, char *argv[])
{
	static const struct Action actions[] = {
		{ "task-manager", 3, task_manager, "open the task manager" },
	};

	const struct Action *act;
	struct Meminfo       m;
	char                 text[32];
	char                 rich[64];
	char                 tip[128] = "";
	int                  pct = NO_PERCENT;

	set_name("statusblocks-memory");

	if ((act = getaction(actions, LEN(actions), argc, argv))) {
		runaction(act, NULL, argc, argv);
		return 0;
	}

	runaction(getbutton(actions, LEN(actions)), NULL, argc, argv);

	if (getmeminfo(&m) < 0) {
		snprintf(text, sizeof(text), "--");
	} else {
		long used = m.total - m.avail;

		pct = (int)(used * 100 / m.total);
		snprintf(text, sizeof(text), "%.1fGiB", gib(used));
		snprintf(tip, sizeof(tip), "Memory: %.1f / %.1f GiB (%d%%)",
		         gib(used), gib(m.total), pct);

		if (m.swaptotal > 0 && m.swapfree >= 0) {
			size_t len = strlen(tip);

			snprintf(tip + len, sizeof(tip) - len, "\nSwap:   %.1f / %.1f GiB",
			         gib(m.swaptotal - m.swapfree), gib(m.swaptotal));
		}
	}

	snprintf(rich, sizeof(rich), "%s %s", icon_memory, text);
	output(&(struct Output){
		.cls        = "mem",
		.text       = text,
		.alt        = pct < 0 ? "error" : "memory",
		.tooltip    = tip[0] ? tip : NULL,
		.percentage = pct < 0 ? 0 : pct,
		.rich       = rich,
		.plain      = text,
	});

	return 0;
}
