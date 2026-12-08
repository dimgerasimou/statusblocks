/* See LICENSE file for copyright and license details. */

#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <errno.h>
#include <linux/netlink.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define BATTERY_C

#include "gpuprofile.h"
#include "powerprofile.h"
#include "utils.h"
#include "config.h"

#define LEN(a)    (sizeof(a) / sizeof((a)[0]))
#define BODY_SIZE 256

/* Not every battery reports capacity steps as uevents. */
#ifndef BATTERY_POLL_MS
#define BATTERY_POLL_MS 60000
#endif


/*
 * Locates the first battery device in sysfs. On success writes its
 * directory into 'out' and returns 0; returns 1 if none was found.
 */
static int
getbatterypath(char *out, const size_t outsz)
{
	static const char base[] = "/sys/class/power_supply";

	DIR           *d;
	struct dirent *e;
	char           buf[64];
	char           path[PATH_MAX];

	d = opendir(base);
	if (!d)
		return 1;

	while ((e = readdir(d))) {
		FILE *fp;
		int   n;

		if (e->d_name[0] == '.')
			continue;

		if (strncmp(e->d_name, "BAT", strlen("BAT")) != 0)
			continue;

		n = snprintf(path, sizeof(path), "%s/%s/type", base, e->d_name);
		if (n < 0 || (size_t)n >= sizeof(path))
			continue;

		fp = fopen(path, "r");
		if (!fp)
			continue;

		if (fgets(buf, sizeof(buf), fp)) {
			buf[strcspn(buf, "\n")] = '\0';

			if (strcmp(buf, "Battery") == 0) {
				fclose(fp);
				closedir(d);

				n = snprintf(out, outsz, "%s/%s", base, e->d_name);
				return (n < 0 || (size_t)n >= outsz) ? 1 : 0;
			}
		}

		fclose(fp);
	}

	closedir(d);
	return 1;
}

/*
 * Reads the single-line sysfs attribute 'attr' under 'base' into 'out',
 * stripping the trailing newline. Returns 0 on success, 1 otherwise.
 */
static int
readattr(const char *base, const char *attr, char *out, const size_t outsz)
{
	FILE *fp;
	char  path[PATH_MAX];
	int   n;

	n = snprintf(path, sizeof(path), "%s/%s", base, attr);
	if (n < 0 || (size_t)n >= sizeof(path))
		return 1;

	fp = fopen(path, "r");
	if (!fp)
		return 1;

	if (!fgets(out, (int)outsz, fp)) {
		fclose(fp);
		return 1;
	}

	fclose(fp);

	out[strcspn(out, "\n")] = '\0';
	return 0;
}

static unsigned int
getcapacity(const char *base)
{
	char         buf[16];
	unsigned int cap;

	if (readattr(base, "capacity", buf, sizeof(buf)) != 0) {
		warn("failed to read capacity under %s", base);
		return 0;
	}

	if (sscanf(buf, "%u", &cap) != 1)
		return 0;

	return cap > 100 ? 100 : cap;
}

static void
getstatus(const char *base, char *out, const size_t outsz)
{
	if (readattr(base, "status", out, outsz) != 0) {
		warn("failed to read status under %s", base);
		snprintf(out, outsz, "Unknown");
	}
}

/* Reads a numeric sysfs attribute; returns -1 if it is missing. */
static long
readnum(const char *base, const char *attr)
{
	char buf[32];
	long v;

	if (readattr(base, attr, buf, sizeof(buf)) != 0 || sscanf(buf, "%ld", &v) != 1)
		return -1;
	return v;
}

/*
 * Minutes until empty while discharging, or until full while charging;
 * -1 when the battery reports no usable rate. Batteries expose either
 * energy (µWh, µW) or charge (µAh, µA); the ratio is the same.
 */
static long
minutesleft(const char *base, const int charging)
{
	long now  = readnum(base, "energy_now");
	long full = readnum(base, "energy_full");
	long rate = readnum(base, "power_now");

	if (now < 0 || rate < 0) {
		now  = readnum(base, "charge_now");
		full = readnum(base, "charge_full");
		rate = readnum(base, "current_now");
	}

	if (now < 0 || rate <= 0)
		return -1;

	if (charging)
		return full > now ? (full - now) * 60 / rate : -1;
	return now * 60 / rate;
}

struct Status {
	unsigned int cap;
	const char  *st;
	long         minutes;
	int          charging;
};

/* Appends one "<label><value>" line to 'buf'. */
static void
addline(char *buf, const size_t bufsz, const char *label, const char *value)
{
	const size_t len = strlen(buf);
	const int    n   = snprintf(buf + len, bufsz - len, "%s%-15s%s",
	                             len ? "\n" : "", label, value);

	if (n < 0 || (size_t)n >= bufsz - len)
		warn("battery details truncated");
}

/* The text of both the tooltip and the notification. */
static void
details(const struct Status *s, char *buf, const size_t bufsz)
{
	char tmp[32];

	buf[0] = '\0';

	snprintf(tmp, sizeof(tmp), "%u%%", s->cap);
	addline(buf, bufsz, "Capacity:", tmp);
	addline(buf, bufsz, "Status:", s->st);

	if (s->minutes >= 0) {
		snprintf(tmp, sizeof(tmp), "%ldh %02ldm", s->minutes / 60, s->minutes % 60);
		addline(buf, bufsz, s->charging ? "Until full:" : "Remaining:", tmp);
	}

#ifdef POWERPROFILE
	addline(buf, bufsz, "Power profile:",
	        powerprofile_state_label(powerprofile_state()));
#endif

#ifdef GPU_PROFILE
	addline(buf, bufsz, "GPU in use:",
	        gpuprofile_state_label(gpuprofile_state()));
#endif
}

static void
info(void *ctx, const char *arg)
{
	const struct Status *s = ctx;
	char                 body[BODY_SIZE];

	(void)arg;

	if (!s->st) {
		notify("Power", "No battery found.", icon_battery_notif);
		return;
	}

	details(s, body, sizeof(body));
	notify("Power", body, icon_battery_notif);
}

static size_t
battery_icon_index(const unsigned int cap)
{
	if (cap < 10)
		return 0;
	if (cap < 30)
		return 1;
	if (cap < 50)
		return 2;
	if (cap < 75)
		return 3;
	return 4;
}

/*
 * Formats the ASCII fallback into 'out': ascii_bat_chg while charging,
 * otherwise ascii_bat_tag followed by the live percentage.
 */
static void
ascii_format(char *out, const size_t outsz, const unsigned int cap, const int charging)
{
	int n;

	if (charging)
		n = snprintf(out, outsz, "%s", ascii_bat_chg);
	else
		n = snprintf(out, outsz, "%s%u%%", ascii_bat_tag, cap);

	if (n < 0 || (size_t)n >= outsz)
		warn("battery ascii string truncated");
}

/* Reads the battery into 's' and prints it unless 'quiet'. */
static void
show(struct Status *s, const int quiet)
{
	/* Colour per icon index, parallel to icons_battery in config.h. */
	static const char *const icon_colors[] = {
		"bat_crt", "bat_low", "bat_nrm",
		"bat_nrm", "bat_nrm", "bat_chg"
	};

	static char base[PATH_MAX];
	static char st[64];
	char        text[16];
	char        plain[16];
	char        alt[64];
	char        tip[BODY_SIZE];
	size_t      i;

	if (getbatterypath(base, sizeof(base)) != 0) {
		/*
		 * No battery is a normal state on a desktop, so render the
		 * empty state rather than leaving the bar blank.
		 */
		s->st = NULL;
		if (!quiet)
			output(&(struct Output){
				.cls = icon_colors[0], .text = "", .alt = "none",
				.tooltip = "No battery", .percentage = 0,
				.rich = icons_battery[0], .plain = ascii_bat_none,
			});
		return;
	}

	s->cap = getcapacity(base);
	getstatus(base, st, sizeof(st));
	s->st = st;

	s->charging = (strcmp(st, "Charging") == 0);
	s->minutes  = minutesleft(base, s->charging);

	if (quiet)
		return;

	i = s->charging ? 5 : battery_icon_index(s->cap);
	if (i >= LEN(icons_battery))
		i = 0;

	snprintf(text, sizeof(text), "%u%%", s->cap);
	ascii_format(plain, sizeof(plain), s->cap, s->charging);
	details(s, tip, sizeof(tip));
	output(&(struct Output){
		.cls        = icon_colors[i],
		.text       = text,
		.alt        = statekey(alt, sizeof(alt), st),
		.tooltip    = tip,
		.percentage = (int)s->cap,
		.rich       = icons_battery[i],
		.plain      = plain,
	});
}

/* Kernel uevents on the netlink socket; only power_supply ones matter. */
static int
ispowersupply(const char *msg, size_t len)
{
	for (size_t i = 0; i < len; i += strlen(msg + i) + 1)
		if (strcmp(msg + i, "SUBSYSTEM=power_supply") == 0)
			return 1;
	return 0;
}

static int
openuevents(void)
{
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK, .nl_groups = 1 };
	int                fd;

	fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
	if (fd < 0 || bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		warn("uevent socket:");
		if (fd >= 0)
			close(fd);
		return -1;
	}
	return fd;
}

static int
watch(void)
{
	struct Status s;
	struct pollfd pfd = { .events = POLLIN };
	char          msg[4096];

	/* Without uevents the poll timeout alone keeps the block current. */
	pfd.fd = openuevents();

	for (;;) {
		show(&s, 0);

		for (;;) {
			int n = poll(&pfd, 1, BATTERY_POLL_MS);
			ssize_t len;

			if (n < 0 && errno != EINTR)
				return 1;
			if (n <= 0)
				break;

			len = recv(pfd.fd, msg, sizeof(msg) - 1, 0);
			if (len <= 0)
				continue;
			msg[len] = '\0';
			if (ispowersupply(msg, (size_t)len))
				break;
		}
	}
}

int
main(int argc, char *argv[])
{
	static const struct Action actions[] = {
		{ "info", 1, info, "notify capacity, status, power profile and GPU" },
	};

	const struct Action *act;
	struct Status        s;

	set_name("statusblocks-battery");

	if ((act = getaction(actions, LEN(actions), argc, argv))) {
		show(&s, 1);
		runaction(act, &s, argc, argv);
		return 0;
	}

	if (persistent())
		return watch();

	show(&s, 1);
	runaction(getbutton(actions, LEN(actions)), &s, argc, argv);
	show(&s, 0);

	return 0;
}
