# PITH WM

PITH WM is a small floating window manager for the X Window System.  It is
written in C99 against plain Xlib, configured from a text file and driven by
the keyboard and the mouse.  There are no panels, menus, taskbars, docks or
title-bar buttons.

The desktop is an infinite plane rather than a set of workspaces.  Windows
keep a position on that plane; the view scrolls over it.  Window management is
done with mouse chords (two buttons pressed in sequence), with keyboard
bindings, and with ordinary mouse bindings.  All three use the same actions.

    version   0.1.0
    language  C99
    library   Xlib (libpng is optional, for decoration themes)
    licence   ISC

## Design philosophy

PITH WM follows the traditional UNIX style of small programs that do one job
and stay out of the way:

* simple rectangular geometry, no rounded corners;
* no blur, transparency, shadows or animation;
* no configuration daemon, no scripting runtime, no background processes;
* one readable configuration file, reloaded on demand;
* the applications stay the focus; decorations are thin and quiet;
* monochrome-oriented defaults, every meaningful colour configurable.

## Platforms

* **Primary:** NetBSD 11.1 amd64 with Xorg.
* **Secondary:** Linux with Xorg.

The code avoids Linux-specific interfaces.  Version 0.1.0 was built and tested
on Linux (Xorg through a nested Xephyr server).  The NetBSD build uses the
same sources, but NetBSD 11.1 itself was not available while this release was
prepared, so the NetBSD build is **untested**; see *Building* for the X11
paths and *docs/DESIGN.md* for the portability notes.

## Dependencies

Required:

* a C99 compiler and `make`;
* Xlib and its headers (`libX11`);
* POSIX system interfaces (`fork`, `execvp`, `select`, `sigaction`).

Optional:

* libpng, for PNG decoration themes.  Detected at build time.  PITH WM builds
  and runs without it.

Not used: Wayland, NeusWC, SWC, libinput, Cairo, Pango, XCB, CMake, Meson,
Lua, Python.

## Building

    make

To choose an install prefix:

    make PREFIX=/usr/local

On NetBSD, X11 lives outside `/usr`:

    make X11_CFLAGS=-I/usr/X11R7/include X11_LIBS="-L/usr/X11R7/lib -lX11"

libpng is used when `pkg-config` finds it.  Force it on or off with:

    make PNG=0
    make PNG=1

The build uses `-std=c99 -Wall -Wextra -Wpedantic` and `-O2`.

## Installing

    make install
    make install PREFIX=/usr/local
    make install DESTDIR=/tmp/pkg PREFIX=/usr

This installs `pithwm` and `pithwm.1`.

## Starting PITH WM

Put this in `~/.xinitrc` and run `startx`:

    #!/bin/sh
    xrdb -merge ~/.Xresources 2>/dev/null
    xsetroot -solid black          # or 'autostart xsetroot -solid black'
    exec pithwm

The same file is provided in `examples/xinitrc`.

If `pithwm` exits with *"another window manager is already running"*, another
window manager owns the display.  Stop it first.

## Configuration

The configuration file is `~/.pithwmrc`.  An alternative file can be given on
the command line:

    pithwm -c /path/to/file

The format is one option per line: a key, whitespace, then the value.  A line
whose first non-blank character is `#` is a comment.  Blank lines are
ignored.  Words can be quoted with `"` or `'`, and `\` escapes the next
character outside quotes.  Colours are `#rrggbb` (also `#rgb`, `#rrggbbaa`,
`#rrrrggbbaaaa` for servers that support alpha).  Booleans are `enabled` or
`disabled`.

`bind` and `chord` lines replace a built-in with the same key or button pair,
so a configuration file only needs to state what changes.  Use the action
`none` to remove a binding or chord.

A complete example is in `config.example`.

### Options

| Key | Values | Default |
| --- | --- | --- |
| `terminal` | command and arguments | `xterm` |
| `decorations` | enabled, disabled | enabled |
| `title` | enabled, disabled | enabled |
| `title_position` | top, bottom, left, right | top |
| `title_align` | start, center, end | start |
| `title_height` | 0..200 pixels | 12 |
| `title_padding` | 0..200 pixels | 4 |
| `font` | Xlib font name | `fixed` |
| `outer_border_width` | 0..32 pixels | 1 |
| `inner_border_width` | 0..64 pixels | 1 |
| `active_outer` | colour | `#eeeeee` |
| `active_inner` | colour | `#777777` |
| `inactive_outer` | colour | `#555555` |
| `inactive_inner` | colour | `#333333` |
| `title_active` | colour | `#eeeeee` |
| `title_inactive` | colour | `#999999` |
| `selection_colour` | colour | `#ffffff` |
| `selection_width` | 1..32 pixels | 2 |
| `scroll_mode` | drag, wheel | drag |
| `scroll_step` | 1..8192 pixels | 64 |
| `edge_scroll_threshold` | 0..2000 pixels | 64 |
| `edge_scroll_speed` | 1..1024 pixels | 16 |
| `spawn_under_cursor` | enabled, disabled | enabled |
| `focus_follow_mouse` | enabled, disabled | disabled |
| `center_on_focus` | enabled, disabled | disabled |
| `center_next_prev` | enabled, disabled | enabled |
| `animations` | enabled, disabled | disabled (see below) |
| `force_kill` | enabled, disabled | disabled |
| `term_selection` | enabled, disabled | enabled |
| `chord_timeout_ms` | 0..5000 | 80 |
| `theme` | directory, or `none` | none |

`animations` is accepted so that configuration files written for the reference
design load unchanged, but PITH WM 0.1.0 has no animation engine: scrolling,
moving and nudging happen at once.  The value is recorded and reported, not
acted on.

`force_kill` makes `killwsel` and `fastkill` fall back to `XKillClient` when
a window does not support `WM_DELETE_WINDOW`.  It is off by default because
killing loses the program's work.

### Bindings

    bind MODIFIERS KEY ACTION [ARGUMENTS]

`MODIFIERS` is a `+` separated combination of `super`, `shift`, `alt` and
`ctrl`, or `any` for every modifier state.  `KEY` is an X keysym name as used
by `XStringToKeysym` (`Return`, `Tab`, `f`, `h`, `1`, `F5`, ...), matched
exactly, or `m1`..`m5` for mouse buttons 1 to 5.  A mouse binding needs a
modifier, otherwise it would take every click.

`ACTION` is one of the actions below.  A word that is not an action name is
run as a command, so `bind super p gimp` works.  `bind super p spawn gimp` is
clearer.

Defaults:

| Binding | Action |
| --- | --- |
| Super + Return | `spawn` (the configured terminal) |
| Super + Tab | `next` |
| Super + Shift + Tab | `prev` |
| Super + Shift + r | `reload` |
| Super + Shift + q | `quit` |
| Super + f | `fullscreen` |
| Super + j | `jump` |
| Super + c | `center` |
| Super + h | `kbscroll left 256` |
| Super + l | `kbscroll right 256` |
| Super + k | `kbscroll up 256` |
| Super + m | `kbscroll down 256` |
| Super + m1 | `move` |
| Super + m3 | `resize` |
| Alt + Tab | `next` |

### Chords

    chord FIRST SECOND ACTION [ARGUMENTS]

A chord is two mouse buttons pressed in sequence: hold `FIRST`, then press
`SECOND`.  Order matters: `1 3` and `3 1` are different.  A chord starts when
the second button is pressed and ends when its buttons are released, so
held actions such as `move`, `resize` and `scroll` run between those two
moments.

Defaults:

| Chord | Action |
| --- | --- |
| 1 -> 3 | `term` |
| 3 -> 1 | `killwsel` |
| 3 -> 2 | `scroll` |
| 2 -> 1 | `move` |
| 2 -> 3 | `resize` |
| 1 -> 2 | `jump` |

### Actions

| Action | Meaning |
| --- | --- |
| `move` | Move the window under the pointer until the button is released. |
| `resize` | Resize it from the closest edge or corner. |
| `scroll` | Drag the plane (drag mode) or scroll it with the wheel (wheel mode). |
| `kbscroll DIR [N]` | Scroll the viewport `N` pixels (default `scroll_step`). |
| `nudge DIR [N]` | Move the focused window `N` pixels (default 32). |
| `grow DIR [N]` | Resize the focused window, keeping its top-left corner fixed. |
| `next`, `prev` | Focus the next or previous window in creation order. |
| `jump` | Focus the nearest other window and centre the view on it. |
| `center` | Centre the view on the focused window. |
| `fullscreen` | Toggle fullscreen for the focused window; restores the old geometry. |
| `killwsel` | Ask the window under the pointer to close (`WM_DELETE_WINDOW`). |
| `fastkill` | The same for the focused window. |
| `term` | Select a rectangle and start the terminal in it. |
| `spawn [CMD ...]` | Run a command without a shell.  Without arguments it runs `terminal`. |
| `reload` | Read the configuration file again. |
| `quit` | Exit PITH WM, returning clients to the root window. |
| `none` | Do nothing; removes a binding or chord. |

`DIR` is `left`, `right`, `up` or `down`.

### Autostart

    autostart COMMAND [ARGUMENTS]

Every `autostart` line runs once, at start-up, with `fork` and `execvp`.  No
shell is used.  Autostart lines are **not** run again when the configuration
is reloaded.

## The desktop plane

Windows live at 64-bit world coordinates.  The manager keeps a viewport
position; the screen position of a window is always

    screen_x = world_x - view_x
    screen_y = world_y - view_y

Scrolling the viewport reveals windows that are off screen to any side, and
windows keep their place when you scroll away and come back.  There is no
giant virtual root window: the plane exists only as coordinates inside PITH
WM, which is why it can be scrolled indefinitely.

A window that is completely outside the screen is simply unmapped, and mapped
again when the view returns.  This keeps every X11 coordinate inside the 16-bit
range the protocol allows.

* `kbscroll left` moves the viewport left (you see what is to the left; the
  windows move right).  `kbscroll right`, `up` and `down` are symmetric.
* In **drag mode** (`scroll_mode drag`), a `scroll` chord drags the plane in
  any direction, and the wheel still scrolls vertically.
* In **wheel mode** (`scroll_mode wheel`), the wheel scrolls the view
  vertically and dragging does nothing.
* Scroll mode `drag` is the default, matching the reference interaction model.

Dragging a window with `move` past the edge of the screen scrolls the plane
automatically: the window keeps the same place on screen while the plane
moves under it, so it can be carried as far as you like.  The threshold and
speed are set with `edge_scroll_threshold` and `edge_scroll_speed`.

`center` puts the focused window in the middle of the screen.  `next` and
`prev` centre the window they focus when `center_next_prev` is enabled.
`jump` focuses the window nearest to the pointer (skipping the focused one)
and centres the view on it; calling it again walks outwards through the
nearby windows.

## Mouse chords and application input

Ordinary clicks always reach the application.  PITH WM installs passive
grabs only for the second button of a chord and for bindings that carry a
modifier; a plain click never enters a grab on a client window, so there is
nothing to replay and nothing to lose.

X11 imposes one limit that cannot be worked around: while an application holds
the pointer because it received a button press (an *implicit grab*), the server
does not activate passive grabs for other buttons.  A chord whose first press
reaches the application therefore cannot be completed for the window manager.
As a consequence chords are taken on the window frames, title bars and the
empty desktop plane; inside the client area the first press belongs to the
application.  Use `bind super m1 move` / `bind super m3 resize` for moving and
resizing from anywhere, or start the chord on the title bar.

`chord_timeout_ms` is how long the first button of a chord may stay down and
still count as the start of a chord.  A press that is too old, or that is not
the second button of any chord, is handed back with `XAllowEvents(...,
ReplayPointer, ...)`.

## Reloading

The configuration is reloaded by the `reload` action (Super + Shift + r by
default) or by sending `SIGHUP`:

    pkill -HUP pithwm

Reloading parses the file into a scratch copy.  If anything is invalid, the
errors are reported with line numbers and the **previous configuration stays
active**.  On success the new bindings and chords are installed, colours and
decorations are re-read, and every window is redrawn.  Autostart commands do
not run again.

## Decoration themes

With libpng available, `theme DIR` loads a theme:

    DIR/active/top_left.png    DIR/inactive/...
    DIR/active/top.png         DIR/inactive/top_left.png
    DIR/active/top_right.png   ...
    DIR/active/left.png
    DIR/active/right.png
    DIR/active/bottom_left.png
    DIR/active/bottom.png
    DIR/active/bottom_right.png
    DIR/info

Missing files leave that part of the frame empty, and if no image loads the
manager prints a warning and uses simple decorations.  `info` holds one
`key = value` pair per line:

    top = 4
    left = 4
    right = 4
    bottom = 4

Corners are drawn as they are; the sides are repeated along the edge.  When a
theme is active the title is not drawn, because the images carry the frame.

## Testing

    make test

runs two unit test programs with no X server needed:

* `test_config` -- the configuration parser, action parser, quoting, error
  reporting, override and unbind rules, and the "keep the old configuration"
  behaviour of a failed reload;
* `test_geometry` -- plane arithmetic, clamping, scrolling, centring, frame
  layout, fullscreen save and restore, and the client list including removed
  and hidden windows.

`tests/xprobe.c` is a small helper for manual testing.  It creates an ordinary
application window that prints its input events, lists the managed clients,
and can inject pointer and keyboard input through XTEST:

    make xprobe

    Xephyr :7 -screen 800x600x24 &
    DISPLAY=:7 ./pithwm -c /tmp/rc &
    DISPLAY=:7 ./obj/xprobe app one 240 160 &
    DISPLAY=:7 ./obj/xprobe list
    printf 'move 300 320\nclick 1\n' | DISPLAY=:7 ./obj/xprobe seq

The manual procedure used for this release is in `docs/DESIGN.md`
(*Verification*).  It covers a plain click reaching the application, a chord
running its action, keyboard bindings, moving with edge scrolling, the scroll
chord, the terminal selection, fullscreen, reload and a clean exit.

## Troubleshooting

**"another window manager is already running"** -- stop the other window
manager, or start PITH WM from a clean X server such as Xephyr.

**A binding does nothing** -- the key may be grabbed by another program, or
the key name may not exist.  PITH WM prints a warning for unknown key names.
`PITHWM_DEBUG=1 pithwm` prints every managed window, every chord that fires
and every configuration reload to standard error.

**Chords do nothing inside a window** -- see *Mouse chords and application
input*.  Start the chord on the title bar or the empty plane.

**No title text** -- the font could not be loaded; PITH WM warns and keeps
running.  Set `font` to a font your server has.

**Windows disappeared after scrolling** -- they are off screen.  Scroll back,
or use `next`/`jump` to bring them into view.

## Files

    ~/.pithwmrc            configuration
    config.example         example configuration
    examples/xinitrc       startx example
    man/pithwm.1           manual page

## See also

`pithwm(1)`, `docs/DESIGN.md`, `docs/ROADMAP.md`.
