/* See LICENSE file for copyright and license details. */

/*
 * Shows the active keyboard layout and switches it. Two backends, picked
 * at runtime: Hyprland's IPC sockets when HYPRLAND_INSTANCE_SIGNATURE is
 * set, otherwise XKB on $DISPLAY. The X backend is compiled in only with
 * KEYBOARD_X11 (the Makefile's default), so a Wayland-only build does not
 * link libX11.
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#ifdef KEYBOARD_X11
#include <X11/XKBlib.h>
#include <X11/extensions/XKBrules.h>
#endif

#define KEYBOARD_C
#define LEN(a) (sizeof(a) / sizeof((a)[0]))

#include "utils.h"
#include "config.h"

enum { NEXT = 1, PREV = -1 };

/*
 * Return a newly allocated copy of the n-th (0-based) token in a comma-separated list.
 * Returns NULL if not found. Caller must free().
 */
static char *
nth_csv_token_dup(const char *s, unsigned int n)
{
	const char *p, *start;
	unsigned int i = 0;

	if (!s || !*s)
		return NULL;

	p = s;
	start = s;

	while (1) {
		if (*p == ',' || *p == '\0') {
			if (i == n) {
				size_t len = (size_t)(p - start);
				char *out = malloc(len + 1);
				if (!out)
					return NULL;
				memcpy(out, start, len);
				out[len] = '\0';
				return out;
			}
			if (*p == '\0')
				break;
			i++;
			start = p + 1;
		}
		p++;
	}

	return NULL;
}

/* Prints the layout: 'code' in the bar ("us"), 'name' in the tooltip. */
static void
show_layout(const char *code, const char *name)
{
	char rich[64];
	char tip[256];
	char alt[64];

	snprintf(rich, sizeof(rich), "%s %s", icon_keyboard, code);
	output(&(struct Output){
		.cls        = "kbd",
		.text       = code,
		.alt        = *statekey(alt, sizeof(alt), code) ? alt : "unknown",
		.tooltip    = name && *name ? markup_escape(tip, sizeof(tip), name) : NULL,
		.percentage = NO_PERCENT,
		.rich       = rich,
		.plain      = code,
	});
}

/* Placeholder for when no backend can tell the layout. */
static void
show_unknown(void)
{
	show_layout("--", NULL);
}

/* ============================================================
 * Hyprland backend
 * ============================================================ */

/* Connects to one of Hyprland's sockets. Returns the fd, or -1. */
static int
hypr_connect(const char *sockname)
{
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	const char        *rt  = getenv("XDG_RUNTIME_DIR");
	const char        *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
	int                fd, n;

	if (!rt || !sig) {
		warn("XDG_RUNTIME_DIR or HYPRLAND_INSTANCE_SIGNATURE is unset");
		return -1;
	}

	n = snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/hypr/%s/%s", rt, sig, sockname);
	if (n < 0 || (size_t)n >= sizeof(sa.sun_path)) {
		warn("Hyprland socket path too long");
		return -1;
	}

	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0) {
		warn("socket:");
		return -1;
	}

	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		warn("connect to %s:", sa.sun_path);
		close(fd);
		return -1;
	}

	return fd;
}

/*
 * Sends one request on the command socket, as hyprctl does, and returns
 * the whole reply, NUL-terminated. Free it. NULL on failure.
 */
static char *
hypr_request(const char *req)
{
	size_t len = strlen(req), n = 0, sz = 4096;
	char  *buf;
	int    fd;

	if ((fd = hypr_connect(".socket.sock")) < 0)
		return NULL;

	if (write(fd, req, len) != (ssize_t)len) {
		warn("write to Hyprland:");
		close(fd);
		return NULL;
	}

	buf = emalloc(sz);
	for (;;) {
		ssize_t got;

		if (sz - n < 1024)
			buf = erealloc(buf, sz *= 2);

		got = read(fd, buf + n, sz - n - 1);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		n += (size_t)got;
	}

	close(fd);
	buf[n] = '\0';
	return buf;
}

/*
 * Finds "key": in the object between 'p' and 'end' and returns a pointer
 * to its value, whitespace skipped, or NULL.
 */
static const char *
json_value(const char *p, const char *end, const char *key)
{
	char   pat[64];
	size_t len;

	snprintf(pat, sizeof(pat), "\"%s\"", key);
	len = strlen(pat);

	for (; p && p + len <= end; p++) {
		if (strncmp(p, pat, len) != 0)
			continue;

		p += len;
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
			p++;
		if (p >= end || *p != ':')
			continue;
		p++;
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
			p++;
		return p < end ? p : NULL;
	}

	return NULL;
}

/* Copies the JSON string at 'v' into 'out'. Only \" and \\ are unescaped. */
static int
json_string(const char *v, const char *end, char *out, const size_t outsz)
{
	size_t n = 0;

	if (!v || *v != '"' || !outsz)
		return 1;

	for (v++; v < end && *v != '"'; v++) {
		if (*v == '\\' && v + 1 < end)
			v++;
		if (n + 1 < outsz)
			out[n++] = *v;
	}

	out[n] = '\0';
	return 0;
}

/*
 * Reads the layout of the main keyboard (or the first one, if none is
 * marked main) from "j/devices". 'code' gets its entry in the layout list,
 * 'name' the full keymap name. Returns 0 on success.
 */
static int
hypr_layout(char *code, const size_t codesz, char *name, const size_t namesz)
{
	char       *reply, *tok;
	const char *p, *end, *v, *pick = NULL, *pickend = NULL;
	char        layouts[256];
	long        idx = 0;
	int         ret = 1;

	if (!(reply = hypr_request("j/devices")))
		return 1;

	if (!(p = strstr(reply, "\"keyboards\"")) || !(p = strchr(p, '['))) {
		warn("no keyboards in Hyprland's device list");
		goto done;
	}

	/* Keyboard objects hold no nested objects, so braces pair up simply. */
	while ((p = strchr(p, '{')) && (end = strchr(p, '}'))) {
		if (!pick) {
			pick = p;
			pickend = end;
		}
		v = json_value(p, end, "main");
		if (v && !strncmp(v, "true", 4)) {
			pick = p;
			pickend = end;
			break;
		}
		p = end + 1;
	}

	if (!pick) {
		warn("Hyprland reports no keyboard");
		goto done;
	}

	if (json_string(json_value(pick, pickend, "active_keymap"), pickend, name, namesz))
		name[0] = '\0';

	v = json_value(pick, pickend, "active_layout_index");
	if (v)
		idx = strtol(v, NULL, 10);

	if (json_string(json_value(pick, pickend, "layout"), pickend, layouts, sizeof(layouts)) == 0
	    && idx >= 0 && (tok = nth_csv_token_dup(layouts, (unsigned int)idx))) {
		snprintf(code, codesz, "%s", tok);
		free(tok);
	} else {
		snprintf(code, codesz, "%s", name[0] ? name : "--");
	}
	ret = 0;

done:
	free(reply);
	return ret;
}

static void
hypr_show(void)
{
	char code[128], name[128];

	if (hypr_layout(code, sizeof(code), name, sizeof(name)) == 0)
		show_layout(code, name);
	else
		show_unknown();
}

static void
hypr_switch(const int dir)
{
	char *reply = hypr_request(dir == NEXT ? "switchxkblayout all next"
	                                       : "switchxkblayout all prev");

	if (reply && strncmp(reply, "ok", 2) != 0)
		warn("switchxkblayout: %s", reply);
	free(reply);
}

/*
 * socket2 sends one "event>>data" line per event. "activelayout" covers
 * every switch (once per keyboard device); "configreloaded" may change the
 * layout list. Losing the socket means Hyprland is gone: exit.
 */
static int
hypr_watch(void)
{
	char    buf[4096];
	size_t  n = 0;
	int     fd;

	if ((fd = hypr_connect(".socket2.sock")) < 0) {
		show_unknown();
		return 1;
	}

	hypr_show();

	for (;;) {
		ssize_t got = read(fd, buf + n, sizeof(buf) - 1 - n);
		char   *line, *nl;
		int     changed = 0;

		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;

		n += (size_t)got;
		buf[n] = '\0';

		for (line = buf; (nl = strchr(line, '\n')); line = nl + 1) {
			*nl = '\0';
			if (!strncmp(line, "activelayout>>", 14) ||
			    !strncmp(line, "configreloaded>>", 16))
				changed = 1;
		}

		/* Keep a partial line; drop one that fills the whole buffer. */
		n = strlen(line);
		if (n == sizeof(buf) - 1)
			n = 0;
		memmove(buf, line, n);

		if (changed)
			hypr_show();
	}

	close(fd);
	return 1;
}

/* ============================================================
 * X backend
 * ============================================================ */
#ifdef KEYBOARD_X11

static void
XkbRF_FreeVarDefs_Local(XkbRF_VarDefsRec *var_defs)
{
	if (!var_defs)
		return;

	free(var_defs->model);
	free(var_defs->layout);
	free(var_defs->variant);
	free(var_defs->options);
	free(var_defs->extra_names);
	free(var_defs->extra_values);

	/* optional: make double-free impossible if called again */
	memset(var_defs, 0, sizeof(*var_defs));
}

/* Locks the next (or previous) group, wrapping, as a grp:*_toggle option would. */
static void
x_switch(const int dir)
{
	XkbRF_VarDefsRec vd = {0};
	XkbStateRec      state;
	Display         *dpy;
	unsigned int     n = 1;

	if (!(dpy = XOpenDisplay(NULL))) {
		warn("XOpenDisplay() failed");
		return;
	}

	if (XkbGetState(dpy, XkbUseCoreKbd, &state) == Success
	    && XkbRF_GetNamesProp(dpy, NULL, &vd) && vd.layout) {
		for (const char *p = vd.layout; *p; p++)
			n += *p == ',';
		XkbLockGroup(dpy, XkbUseCoreKbd,
		             ((unsigned int)state.locked_group + n + (unsigned int)dir) % n);
	} else {
		warn("failed to read the keyboard state");
	}

	XkbRF_FreeVarDefs_Local(&vd);
	XCloseDisplay(dpy);
}

static void
x_show(Display *dpy)
{
	XkbStateRec      state;
	XkbRF_VarDefsRec vd = {0};
	char            *layout = NULL;

	if (XkbGetState(dpy, XkbUseCoreKbd, &state) != Success) {
		warn("XkbGetState() failed");
		goto cleanup;
	}

	if (!XkbRF_GetNamesProp(dpy, NULL, &vd) || !vd.layout || !*vd.layout) {
		warn("XkbRF_GetNamesProp() failed");
		goto cleanup;
	}

	layout = nth_csv_token_dup(vd.layout, (unsigned int)state.group);
	if (!layout || !*layout) {
		warn("Invalid layout for given group");
		goto cleanup;
	}

	{
		char tip[256];

		snprintf(tip, sizeof(tip), "Layouts: %s", vd.layout);
		show_layout(layout, tip);
	}

cleanup:
	free(layout);
	XkbRF_FreeVarDefs_Local(&vd);
}

/*
 * Group switches arrive as XkbStateNotify; setxkbmap rewrites the layout
 * list in _XKB_RULES_NAMES and sends a new keymap. A lost X connection
 * exits through Xlib's IO error handler, and the bar restarts the block.
 */
static int
x_watch(Display *dpy)
{
	Atom   names;
	XEvent ev;
	int    xkbevent;

	if (!XkbQueryExtension(dpy, NULL, &xkbevent, NULL, NULL, NULL)) {
		warn("XkbQueryExtension() failed");
		return 1;
	}

	names = XInternAtom(dpy, "_XKB_RULES_NAMES", False);
	XSelectInput(dpy, DefaultRootWindow(dpy), PropertyChangeMask);
	XkbSelectEventDetails(dpy, XkbUseCoreKbd, XkbStateNotify,
	                      XkbGroupStateMask, XkbGroupStateMask);
	XkbSelectEvents(dpy, XkbUseCoreKbd, XkbNewKeyboardNotifyMask,
	                XkbNewKeyboardNotifyMask);

	for (;;) {
		x_show(dpy);
		do {
			XNextEvent(dpy, &ev);
		} while (ev.type != xkbevent
		         && !(ev.type == PropertyNotify && ev.xproperty.atom == names));
	}
}

#endif /* KEYBOARD_X11 */

/* ============================================================
 * Backend selection
 * ============================================================ */

static int
hyprland(void)
{
	const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");

	return sig && *sig;
}

static void
switch_layout(const int dir)
{
	if (hyprland()) {
		hypr_switch(dir);
		return;
	}
#ifdef KEYBOARD_X11
	x_switch(dir);
#else
	warn("not running under Hyprland, and built without X support");
#endif
}

static void
show(void)
{
	if (hyprland()) {
		hypr_show();
		return;
	}
#ifdef KEYBOARD_X11
	{
		Display *dpy = XOpenDisplay(NULL);

		if (!dpy) {
			warn("XOpenDisplay() failed");
			show_unknown();
			return;
		}
		x_show(dpy);
		XCloseDisplay(dpy);
	}
#else
	show_unknown();
#endif
}

static int
watch(void)
{
	if (hyprland())
		return hypr_watch();
#ifdef KEYBOARD_X11
	{
		Display *dpy = XOpenDisplay(NULL);
		int      ret;

		if (!dpy) {
			warn("XOpenDisplay() failed");
			show_unknown();
			return 1;
		}
		ret = x_watch(dpy);
		XCloseDisplay(dpy);
		return ret;
	}
#else
	warn("not running under Hyprland, and built without X support");
	show_unknown();
	return 1;
#endif
}

static void
next(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	switch_layout(NEXT);
}

static void
prev(void *ctx, const char *arg)
{
	(void)ctx;
	(void)arg;
	switch_layout(PREV);
}

int
main(int argc, char *argv[])
{
	static const struct Action actions[] = {
		{ "next", 1, next, "switch to the next layout" },
		{ "prev", 0, prev, "switch to the previous layout" },
	};

	const struct Action *act;

	set_name("statusblocks-keyboard");

	if ((act = getaction(actions, LEN(actions), argc, argv))) {
		runaction(act, NULL, argc, argv);
		return 0;
	}

	if (persistent())
		return watch();

	runaction(getbutton(actions, LEN(actions)), NULL, argc, argv);
	show();

	return 0;
}
