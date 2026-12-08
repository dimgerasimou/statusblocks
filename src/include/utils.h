/* See LICENSE file for copyright and license details. */

#ifndef UTILS_H
#define UTILS_H

#include <limits.h>
#include <stddef.h>
#include <sys/types.h>

/*
 * POSIX allows PATH_MAX to be absent when the limit is indeterminate.
 * Every path buffer here is bounded and checked, so a fixed cap is safe.
 */
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

void set_name(const char *name);
const char *get_name(void);

/*
 * Prints formated message to stderr and exits.
 * If last char is ':', prints strerror with set errno.
 */
_Noreturn void die(const char *fmt, ...);

/*
 * Prints formated message to stderr and returns.
 * If last char is ':', prints strerror with set errno.
 */
void warn(const char *fmt, ...);

void *ecalloc(const size_t nmemb, const size_t size);
void *emalloc(const size_t size);
void *erealloc(void *ptr, const size_t size);

/* Sends a single desktop notification with normal urgency. */
void notify(const char *sum, const char *body, const char *icon);

/*
 * One thing a block can do. Each action is reachable two ways: as a
 * subcommand ("volume mute", for Waybar's on-click, swaync buttons and
 * keybinds) when 'name' is set, and as a click through BLOCK_BUTTON (for
 * dwmasyncblocks) when 'button' is non-zero. 'arg' is the word after the
 * subcommand, or NULL; clicks never pass one.
 */
struct Action {
	const char *name;
	int         button;
	void      (*fn)(void *ctx, const char *arg);
	const char *help;
};

/*
 * Returns the action named by argv[1], or NULL when there is no argument.
 * "help", "-h" and "--help" print the block's actions and exit 0; an
 * unknown name prints them to stderr and exits 2.
 */
const struct Action *getaction(const struct Action *acts, const size_t n,
                               const int argc, char **argv);

/*
 * Returns the action bound to the button in BLOCK_BUTTON, or NULL if the
 * variable is unset, empty, or matches nothing.
 */
const struct Action *getbutton(const struct Action *acts, const size_t n);

/* Runs 'act' (may be NULL) with the subcommand argument, if any. */
void runaction(const struct Action *act, void *ctx, const int argc, char **argv);

/* No percentage in struct Output. */
#define NO_PERCENT (-1)

/*
 * One status update, printed as a line of JSON that is both a Waybar
 * custom module and dwmasyncblocks input:
 *
 *   {"text":"87%","alt":"discharging","class":"bat_nrm","tooltip":"..",
 *    "percentage":87,"rich":"<glyph>","plain":"B:87%"}
 *
 * Waybar reads the first five keys and ignores the rest. 'text' is the
 * bare value with no icon ({} or {text} in "format"), 'alt' a stable
 * state key such as "muted" or "charging" that "format-icons" can be
 * keyed by ({alt}, {icon}), and 'percentage' what an array in
 * "format-icons" picks its entry by. The icons and the layout around
 * the value are then the bar's business.
 *
 * 'rich' and 'plain' are the block's own icon and ASCII forms for bars
 * that take finished text: dwmasyncblocks shows one of them, depending
 * on the block's icon mode. 'rich' falls back to 'text', 'plain' to
 * 'rich'. 'cls' is the colour class (and a CSS class in Waybar).
 *
 * 'text' and 'tooltip' are Pango markup in Waybar: pass user-supplied
 * text such as an SSID through markup_escape() first. NULL fields and
 * NO_PERCENT are left out.
 */
struct Output {
	const char *cls;
	const char *text;
	const char *alt;
	const char *tooltip;
	int         percentage;
	const char *rich;
	const char *plain;
};

/*
 * Prints 'o' as one JSON line and flushes. A line identical to the
 * previous one is not printed again, so persistent blocks may call this
 * on every event. Use designated initialisers, and set .percentage to
 * NO_PERCENT when there is none: a zero-initialised field means 0%.
 */
void output(const struct Output *o);

/*
 * Copies 's' into 'out' as a lowercase state key for 'alt': ASCII
 * letters and digits are kept, anything else becomes '-' ("Not
 * charging" -> "not-charging"). Truncates to fit. Returns 'out'.
 */
char *statekey(char *out, const size_t outsz, const char *s);

/*
 * Copies 's' into 'out' with &, <, > and quotes escaped for Pango markup.
 * Truncates to fit. Returns 'out'.
 */
char *markup_escape(char *out, const size_t outsz, const char *s);

/*
 * Returns 1 when the bar runs the block persistently (BLOCK_PERSIST=1):
 * it should then loop, calling output() on every change, and exit on an
 * unrecoverable error so the bar restarts it. Also arranges for the
 * block to die with its parent.
 */
int persistent(void);

/*
 * Forks and execs 'args' in a new session, searching PATH for args[0].
 * The child never returns.
 */
void execute(char **args);

/*
 * As execute(), but runs the exact binary at 'path'.
 */
void executepath(const char *path, char **args);

/*
 * As execute(), but replaces args[0] with $TERM or $TERMINAL when either
 * names a real executable, falling back to the configured terminal.
 * Use for any command whose first element is term_cmd.
 */
void execute_term(char **args);

/*
 * Expands a path into 'out'. A leading "~" or "~/" becomes $HOME, and
 * "$VAR" or "${VAR}" anywhere in the string is replaced by that variable.
 * A '$' not followed by a name is copied through literally.
 * Returns 0 on success, 1 if a variable was unset or 'out' was too small.
 */
int envexpand(const char *path, char *out, const size_t outsz);

/*
 * Presents 'menu' via xmenu(1) and returns the selected option's value,
 * or -1 if nothing was selected or xmenu could not be run.
 */
int getxmenuopt(const char *menu);

/*
 * Returns the pid of the process whose /proc/<pid>/cmdline starts with
 * 'process', or -1 if no such process exists.
 */
pid_t getpidof(const char *process);

/*
 * Runs 'cmd' through the shell and copies the first line of its output
 * containing 'key' into 'buf'.
 *
 * Returns 0 on success, -1 if the command could not be run or no line
 * contained the key.
 */
int cmdfindline(const char *cmd, const char *key, char *buf, const size_t bufsz);

#endif /* UTILS_H */
