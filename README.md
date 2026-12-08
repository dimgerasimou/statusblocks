# statusblocks

A set of small programs, each printing one part of a status line, for
[dwmasyncblocks](https://github.com/dimgerasimou/dwmasyncblocks) and
[Waybar](https://github.com/Alexays/Waybar). Each block prints a line of
Waybar's custom-module JSON: the bare value, a state key and a percentage
for Waybar to format with its own `format` and `format-icons`, a colour
class and a tooltip, plus the block's finished icon and ASCII text for
dwmasyncblocks. The blocks know nothing about the bar.

Everything a block can do on a click is also a subcommand, e.g.
`volume mute` or `internet toggle-wifi`, for Waybar's `on-click`, a
notification centre's buttons or a keybind. They are configured in a single
`config.h`.

## Blocks

| Block | Shows | Tooltip | Actions (button) | Needs |
|---|---|---|---|---|
| `clock` | time and date, strftime formats from `config.h` | full date and this month's calendar | `calendar` (L) | — |
| `battery` | charge level and state | capacity, status, time left, power profile, GPU | `info` (L) | — |
| `memory` | memory in use | memory and swap | `task-manager` (R) | htop |
| `updates` | pending updates, hidden when there are none | per-source counts | `info` (L) · `upgrade` (R) · `refresh` | package manager |
| `kernel` | kernel release | full release | — | — |
| `volume` | volume, muted state | default sink and source | `info` (L) · `mute-mic` (M) · `mute` (R) · `up`/`down` (scroll) | libpulse |
| `keyboard` | current layout | keymap name | `next` (L) · `prev` | Hyprland, or X |
| `bluetooth` | adapter state | adapter state | `tui` (L) · `toggle` (M) | bluez, bluetuith |
| `internet` | connection type, wifi strength | connection or SSID, signal and band, IPv4 | `info` (L) · `menu` (R) · `toggle-wifi` · `connect` · `tui` | NetworkManager, xmenu for `menu` |
| `power` | a button | — | `menu` (L) · `shutdown` · `reboot` · `logout` · `lock` · `restart-bar` · `gpu-profile <mode>` · `power-profile <mode>` · `clip-pause [s]` · `clip-clear` | xmenu for `menu`, slock |

`<block> help` lists a block's actions. Actions run as subcommands act at
once and print nothing; the menus ask for confirmation, the subcommands
leave that to whatever calls them. `logout`, `restart-bar` and `lock` are
still written for dwm (see `config.h`).

The wifi connect entry needs a script of your own and defaults to a helper from
[dimgerasimou/binaries](https://github.com/dimgerasimou/binaries); any executable
taking the same arguments works. A missing program does not break the block, only
the click. Volume and layout changes are done by the blocks themselves.

The `battery` block finds the battery itself, no path to configure. The `updates`
block caches its update counts, so `checkupdates` and `paru` do not run on every
refresh, and notices a package transaction immediately (see below). The clock and
its calendar take month and day names from the locale.

## Requirements

`pkg-config`, `libnotify`, and a nerd font in your bar. Per block:
`libpulse` (volume), `libxkbfile` and `libX11` (keyboard, X only), `dbus`
(bluetooth), `libnm` and `glib` (internet). Each block links only what it uses, so a missing library stops
that block and nothing else.

Linux only: the blocks read `/proc` and `/sys`.

## Install

```sh
cp config.def.h config.h   # optional, make does it for you
$EDITOR config.h
make
make install
```

Installs to `~/.local/bin/statusblocks`. Override `PREFIX`, `BLOCKDIR` or
`DESTDIR` as usual. `make clock` builds one block; `BLOCKS="clock battery"`
limits the set. `make KEYBOARD_X11=0` builds the keyboard block for Hyprland
only, without libX11.

`examples/blocks.h` has a working dwmasyncblocks configuration with sensible
intervals and signals for every block, and `examples/waybar.jsonc` the
matching Waybar modules.

## Output, colours and icons

Each block prints one line of JSON, the format of Waybar's custom modules
with `"return-type": "json"`, plus two keys Waybar ignores:

```json
{"text":"87%","alt":"discharging","class":"bat_nrm","tooltip":"Capacity: 87%\n...","percentage":87,"rich":"<glyph>","plain":"B:87%"}
```

| Key | Holds | In Waybar |
|---|---|---|
| `text` | the value alone, no icon | `{}`, `{text}` |
| `alt` | a stable state key | `{alt}`, picks the `format-icons` entry |
| `percentage` | volume, charge, wifi signal, memory in use | `{percentage}`, indexes a `format-icons` array |
| `class` | the colour class | a CSS class on the module |
| `tooltip` | Pango markup | the tooltip, `{tooltip}` in `tooltip-format` |
| `rich`, `plain` | the finished icon and ASCII forms | ignored; dwmasyncblocks shows one |

What each block puts in them:

| Block | `text` | `alt` | `percentage` |
|---|---|---|---|
| `volume` | `45%` | `unmuted` `muted` `none` | volume |
| `battery` | `87%` | `discharging` `charging` `full` `not-charging` `unknown` `none` | charge |
| `internet` | SSID or connection name | `wifi` `ethernet` `disconnected` `error` | wifi signal |
| `bluetooth` | — | `on` `off` `none` | — |
| `updates` | count, empty when none | `pending` `none` `error` | — |
| `keyboard` | layout code | the layout code as a key, `unknown` | — |
| `clock` | `clock_format` | `clock` | — |
| `memory` | `3.4GiB` | `memory` `error` | share in use |
| `kernel` | release | `kernel` | — |
| `power` | — | `power` | — |

In dwmasyncblocks, colours, the class table and the per-block choice between
icon and ASCII form live in its `config.h`, and X resources override them at
runtime, e.g.

```
statusblocks.clr_bat_crt:   #F38BA8
statusblocks.icon_battery:  0
```

Changes made with `xrdb` show up immediately; `icons_*` and `ascii_*` in
`config.h` only shape `rich` and `plain`, so they matter to dwmasyncblocks
alone.

In Waybar the icons are set in the bar's config, as for a native module:

```jsonc
"custom/volume": {
	"exec": "BLOCK_PERSIST=1 ~/.local/bin/statusblocks/volume",
	"return-type": "json",
	"format": "<span size='16pt'>{icon}</span> {}",
	"format-icons": { "muted": "", "default": ["", "", ""] }
}
```

`format-icons` is keyed by `alt`, `default` covers the rest, and an array
is indexed by `percentage`. Each class becomes a CSS class on the module,
e.g. `#custom-volume.vol_mut`. Leave `escape` off: the blocks escape what
needs it. `examples/waybar.jsonc` has every block with the default icons.

The `clock` block reads its calendar accent from `BLOCK_CLR_CAL`, which
dwmasyncblocks exports, and falls back to `cal_clr_fallback` in `config.h`.

Classes: `bat_crt` `bat_low` `bat_nrm` `bat_chg` `bt` `net_nrm`
`net_err` `sys_pkg` `sys_nrm` `kbd` `mem` `pwr` `tim` `vol_nrm` `vol_mut`, and
`cal` for the calendar.

## Configuration

Everything is in `config.h`. It is split by block: each section is guarded by a
macro only that block defines, which is why names such as `path_wifi_connect`
appear more than once without clashing. A setting placed in the wrong section
is ignored silently, so keep each one under the block that reads it.

Icons, menu entries, commands and paths are all there. Paths accept `~` and
`$VAR`. Settings that need an external program are marked `Requires:`.

Three feature toggles, on by default. Comment them out if you do not have the
programs:

- `POWERPROFILE` adds [powerprofile](https://github.com/dimgerasimou/powerprofile) to the power menu and the battery notification. Profiles are applied through `powerprofile.socket`, which must be enabled, with you in its group (`wheel` by default)
- `GPU_PROFILE` adds GPU switching to the power menu and the battery notification; `GPU_PROFILE_BACKEND` picks [gpuprofile](https://github.com/dimgerasimou/gpuprofile) or optimus-manager
- `CLIPBOARD` adds clipmenu entries to the power menu

## Package updates

The `updates` block counts updates from two configurable sources, so it is not
tied to pacman. Set `cmd_updates_primary`, `cmd_updates_secondary` and
`update_watch_path`; apt, dnf and xbps equivalents are in the comments.

Counts are cached for `update_cache_ttl` seconds, and invalidated as soon as
`update_watch_path` changes. Run persistently, the block watches that path
itself and recounts once a transaction settles, so the count drops right after
an upgrade with no hook; it also recounts every `update_cache_ttl` seconds,
including time spent suspended. Run on an interval, pair it with this hook so
the count drops right after an upgrade instead of at the next tick:

```ini
[Trigger]
Operation = Install
Operation = Upgrade
Operation = Remove
Type = Package
Target = *

[Action]
Description = Refresh the statusblocks updates block
When = PostTransaction
Exec = /usr/bin/dwmblocks --update updates
```

A left click always refreshes, cache or not.

## Hacking

Blocks print through `output()` in `utils.h`, which takes a `struct Output`
(class, text, alt, tooltip, percentage, rich, plain) and takes care of the
JSON. Fill it with designated initialisers and set `.percentage` to
`NO_PERCENT` when there is none. `statekey()` turns a status string into an
`alt` key. Pass anything user-supplied that goes into `text` or a tooltip,
such as an SSID, through `markup_escape()`. Blocks never
abort while drawing: a failure warns on stderr and prints a placeholder,
because a block that exits silently leaves stale text in the bar. Run a
block by hand in a terminal to see those warnings, the bar discards them.

`volume`, `keyboard`, `clock`, `battery`, `bluetooth`, `updates` and
`internet` can also run persistently: with `BLOCK_PERSIST=1` they stay
running and print a line on every change. Volume subscribes to the sound
server; keyboard follows Hyprland's `activelayout` events, or XKB layout
events under X; clock sleeps until the next minute (or second, if its
format shows seconds);
battery listens for kernel `power_supply` uevents (and rechecks every
minute, since not every battery reports capacity steps); bluetooth follows
BlueZ's adapter signals; updates watches the package database and its own
cache; and internet keeps one NetworkManager client and follows the primary
connection, its addresses, the Wi-Fi access point and its signal strength.
Use `persistent()` from `utils.h` to add the same mode to a block;
`output()` already skips unchanged lines. Exit on an unrecoverable error,
such as a lost connection, and the bar restarts the block.

Actions are one table per block, read both as subcommands and as
`BLOCK_BUTTON` clicks:

```c
static const struct Action actions[] = {
	/* name       button  function   help */
	{ "info",     1,      info,      "notify the details" },
	{ "toggle",   0,      toggle,    "subcommand only" },
};

if ((act = getaction(actions, LEN(actions), argc, argv))) {
	runaction(act, ctx, argc, argv);   /* a subcommand prints nothing */
	return 0;
}
if (persistent())
	return watch();
runaction(getbutton(actions, LEN(actions)), ctx, argc, argv);
show();
```

A handler is `void fn(void *ctx, const char *arg)`, where `arg` is the word
after the subcommand, or NULL.

## License

GPLv3. See [LICENSE](./LICENSE).
