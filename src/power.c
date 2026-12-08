/* See LICENSE file for copyright and license details. */

#define _POSIX_C_SOURCE 200809L

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <signal.h>
#include <unistd.h>

#define POWER_C
#define MENU_SIZE 512
#define LEN(a)    (sizeof(a) / sizeof((a)[0]))

#include "gpuprofile.h"
#include "powerprofile.h"
#include "utils.h"
#include "config.h"


static int
confirmed(void)
{
	return getxmenuopt(menu_yes_no) == 1;
}

static void
shutdown_now(void *ctx, const char *arg)
{
	static char *const args[] = { "shutdown", "now", NULL };

	(void)ctx;
	(void)arg;
	execute((char **)args);
}

static void
reboot_now(void *ctx, const char *arg)
{
	static char *const args[] = { "shutdown", "-r", "now", NULL };

	(void)ctx;
	(void)arg;
	execute((char **)args);
}

static void
logout(void *ctx, const char *arg)
{
	pid_t pid = getpidof("dwm");

	(void)ctx;
	(void)arg;

	if (pid < 0)
		warn("failed to get the pid of dwm");
	else if (kill(pid, SIGTERM) < 0)
		warn("kill() for dwm:");
}

static void
lock(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	/* Lets the menu or the click release the pointer grab first. */
	sleep(1);
	execute((char **)args_lockscreen);
}

static void
restart_bar(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	unsetenv("BLOCK_BUTTON");
	execute((char **)args_dwmblocks_restart);
}

#ifdef CLIPBOARD
static void
clip_pause(void *ctx, const char *arg)
{
	unsigned int seconds = 60;
	pid_t        pid;

	(void)ctx;

	if (arg && (sscanf(arg, "%u", &seconds) != 1 || seconds == 0)) {
		warn("clip-pause: '%s' is not a number of seconds", arg);
		return;
	}

	switch (fork()) {
	case -1:
		warn("fork:");
		return;

	case 0:
		setsid();

		pid = getpidof("clipmenud");
		if (pid < 0)
			pid = getpidof("bash");

		if (pid < 0) {
			warn("could not find clipmenud");
			_exit(EXIT_FAILURE);
		}

		if (kill(pid, SIGUSR1) < 0) {
			warn("kill() for clipmenud:");
			_exit(EXIT_FAILURE);
		}

		notify("Clipboard", "clipmenu is now disabled.",
		       "com.github.davidmhewitt.clipped");

		sleep(seconds);

		if (kill(pid, SIGUSR2) < 0)
			warn("kill() for clipmenud:");

		notify("Clipboard", "clipmenu is now enabled.",
		       "com.github.davidmhewitt.clipped");

		_exit(EXIT_SUCCESS);

	default:
		break;
	}
}

static void
clip_clear(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	execute((char **)args_clipboard_delete);
}

static void
clipmenu(void)
{
	switch (getxmenuopt(menu_clipboard)) {
	case 0:
		clip_pause(NULL, NULL);
		break;

	case 1:
		clip_clear(NULL, NULL);
		break;

	default:
		break;
	}
}
#endif

#ifdef GPU_PROFILE
static void
gpu_profile(void *ctx, const char *arg)
{
	size_t mode = gpuprofile_mode_find(arg);

	(void)ctx;

	if (!mode) {
		warn("gpu-profile: unknown mode '%s'", arg ? arg : "");
		return;
	}
	gpuprofile_switch(mode);
}

static void
gpuprofilemenu(void)
{
	char menu[MENU_SIZE];
	int  opt;

	if (gpuprofile_menu(menu, sizeof(menu)) < 0)
		return;

	opt = getxmenuopt(menu);
	if (opt <= 0)
		return;

	if (confirmed())
		gpuprofile_switch((size_t)opt);
}
#endif

#ifdef POWERPROFILE
static void
power_profile(void *ctx, const char *arg)
{
	size_t mode = powerprofile_mode_find(arg);

	(void)ctx;

	if (!mode) {
		warn("power-profile: unknown mode '%s'", arg ? arg : "");
		return;
	}
	powerprofile_switch(mode);
}

static void
powerprofilemenu(void)
{
	char menu[MENU_SIZE];
	int  opt;

	if (powerprofile_menu(menu, sizeof(menu)) < 0)
		return;

	/* No confirmation, unlike the GPU switch: this takes effect at once
	 * and the previous profile is one more pick away. */
	opt = getxmenuopt(menu);
	if (opt > 0)
		powerprofile_switch((size_t)opt);
}
#endif

/* Appends 'item' to the menu being built. Returns 1 if it did not fit. */
static int
addmenu(char *menu, const size_t menusz, size_t *off, const char *item)
{
	int n = snprintf(menu + *off, menusz - *off, "%s", item);

	if (n < 0 || (size_t)n >= menusz - *off) {
		warn("power menu too long");
		return 1;
	}
	*off += (size_t)n;
	return 0;
}

static void
mainmenu(void *ctx, const char *arg)
{
	char   menu[MENU_SIZE];
	size_t off = 0;

	if (addmenu(menu, sizeof(menu), &off, menu_power))
		return;
#ifdef GPU_PROFILE
	if (addmenu(menu, sizeof(menu), &off, menu_power_gpu_profile))
		return;
#endif
#ifdef POWERPROFILE
	if (addmenu(menu, sizeof(menu), &off, menu_power_profile))
		return;
#endif
#ifdef CLIPBOARD
	if (addmenu(menu, sizeof(menu), &off, menu_power_clipboard))
		return;
#endif

	switch (getxmenuopt(menu)) {
	case 0:
		if (confirmed())
			shutdown_now(ctx, arg);
		break;

	case 1:
		if (confirmed())
			reboot_now(ctx, arg);
		break;

	case 2:
		if (confirmed())
			logout(ctx, arg);
		break;

	case 3:
		lock(ctx, arg);
		break;

	case 4:
		restart_bar(ctx, arg);
		break;

#ifdef GPU_PROFILE
	case 5:
		gpuprofilemenu();
		break;
#endif

#ifdef CLIPBOARD
	case 6:
		clipmenu();
		break;
#endif

#ifdef POWERPROFILE
	case 7:
		powerprofilemenu();
		break;
#endif

	default:
		break;
	}
}

int
main(int argc, char *argv[])
{
	/* Subcommands act at once: whatever calls them asks for confirmation. */
	static const struct Action actions[] = {
		{ "menu",          1, mainmenu,      "xmenu with everything below" },
		{ "shutdown",      0, shutdown_now,  "power off" },
		{ "reboot",        0, reboot_now,    "reboot" },
		{ "logout",        0, logout,        "end the dwm session" },
		{ "lock",          0, lock,          "lock the screen" },
		{ "restart-bar",   0, restart_bar,   "restart dwmblocks" },
#ifdef GPU_PROFILE
		{ "gpu-profile",   0, gpu_profile,   "<mode>: switch GPU at next session" },
#endif
#ifdef POWERPROFILE
		{ "power-profile", 0, power_profile, "<mode>: apply a power profile" },
#endif
#ifdef CLIPBOARD
		{ "clip-pause",    0, clip_pause,    "[seconds]: pause clipmenu, 60 by default" },
		{ "clip-clear",    0, clip_clear,    "clear the clipboard history" },
#endif
	};

	const struct Action *act;

	set_name("statusblocks-power");

	if ((act = getaction(actions, LEN(actions), argc, argv))) {
		runaction(act, NULL, argc, argv);
		return 0;
	}

	runaction(getbutton(actions, LEN(actions)), NULL, argc, argv);
	output(&(struct Output){
		.cls = "pwr", .text = "", .alt = "power", .percentage = NO_PERCENT,
		.rich = icon_power, .plain = ascii_power,
	});

	return 0;
}
