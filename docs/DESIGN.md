# PITH WM -- design

This document describes how PITH WM 0.1.0 is built, why the parts are the way
they are, and what was verified.  It also records the one X11 limitation that
shapes the input model.

## Goals

1. An infinite, scrollable desktop plane instead of workspaces.
2. Mouse chords as a first-class interface, with keyboard and mouse bindings
   running the same actions.
3. Ordinary application input is never lost.
4. Small, readable C99 with plain Xlib and a plain Makefile.
5. A human-readable configuration with safe reloads.

## Module layout

    include/pithwm.h   all shared types, globals and prototypes
    include/client.h   entry point for the client groups of the interface
    include/config.h   entry point for the configuration groups
    include/actions.h  entry point for the action groups

    src/main.c    command line, signals, start-up order
    src/wm.c      X11 ownership, event loop, event handlers, reload
    src/client.c  managing windows, geometry, focus, fullscreen, hit testing
    src/plane.c   world/view arithmetic, clamping, frame layout   (no Xlib)
    src/state.c   client list, cycling, fullscreen save/restore   (no Xlib)
    src/input.c   grabs, key/button dispatch, the chord machine
    src/actions.c action dispatcher and interactive loops
    src/config.c  defaults, parser, action parser                 (no Xlib)
    src/decor.c   frames, borders, titles, optional PNG themes
    src/icccm.c   ICCCM and EWMH properties
    src/util.c    allocation and logging                          (no Xlib)

`plane.c`, `state.c`, `config.c` and `util.c` make no Xlib calls, which is what
lets the unit tests link them without libX11.

## Coordinates

There are three kinds of numbers:

* **world** coordinates (`Coord`, `long long`): where a window is on the plane;
* **view** coordinates (`view_x`, `view_y`): where the viewport is;
* **screen** coordinates (X11 `int`, protocol `INT16`): what the server sees.

    screen = world - view

computed in 64-bit and clamped to +-30000 before it reaches Xlib, because the
core protocol carries 16-bit window positions.  World and view values are
clamped to +-2^40 so the subtraction can never overflow.

A window is defined by the *outer* corner of its frame:

    Client.wx, Client.wy      world position of the frame's outer top-left
    Client.fw, Client.fh      frame size, excluding the X11 border
    Client.cx, Client.cy      client offset inside the frame
    Client.obw                X11 border width of the frame

so the client's screen position is

    screen(wx) + obw + cx

`frame_layout()` (plane.c) computes `fw`, `fh`, `cx` and `cy` from the client
size, the inner border width, the title thickness and the title position.  It
is pure arithmetic and is tested directly.

### Why windows are unmapped off screen

With a 16-bit protocol there is no way to place a window forty thousand pixels
away.  Instead, `client_apply_geometry()` checks whether the frame intersects
the screen at all; if it does not, the frame is unmapped and marked hidden, and
it is mapped again when the view returns.  Unmapping the parent does not change
the client's own map state, so applications do not lose anything.

This is what makes the plane truly unbounded while every X11 coordinate stays
legal.

## Windows

A client window is reparented into a frame created by PITH WM:

    root
      +-- frame (our border, inner border and title bar are drawn here)
            +-- client window (reparented)

The frame is a normal child of the root window.  It selects
`SubstructureRedirectMask` so that `ConfigureRequest` from the client reaches
us, and `SubstructureNotifyMask` for the client's unmap and destroy.

`client_apply_geometry()` is the single place that pushes world coordinates to
X11.  Everything that changes a window (move, resize, scroll, fullscreen,
reload, visibility) ends up there.

## Focus and stacking

The focused window is raised and given the input focus with
`RevertToPointerRoot`.  If the client supports `WM_TAKE_FOCUS` it also gets
that message, which is the ICCCM "globally active" model.  A focus change
repaints the old and new frames so the active colours follow.

`next` and `prev` walk the client list, which is kept newest first and
therefore follows creation order from newest to oldest.  Hidden windows are
skipped by `client_selectable()`; a focused window that is off screen is
brought into view first.

## Fullscreen

`fs_begin()` saves the world position and size; the window is then forced to
the screen rectangle and re-laid-out with no border, no inner border and no
title.  While a window is fullscreen, `client_apply_geometry()` keeps setting
its world position to the viewport origin, so scrolling the plane does not move
it off the screen.  `fs_end()` restores the saved geometry exactly.
`_NET_WM_STATE_FULLSCREEN` and `WM_STATE` are kept up to date.

## Input

### Key and mouse bindings

Key bindings use `XGrabKey`; mouse bindings use `XGrabButton` with the binding's
modifier.  Both are installed for every combination of `LockMask` and the
NumLock modifier, so Caps Lock and Num Lock do not defeat a binding.  The
NumLock modifier index is found from `XGetModifierMapping`.

### Chords

The chord machine lives in `src/input.c`.

A passive grab is installed for the *second* button of each chord with the
modifier mask of the *first* button, for example button 3 with `Button1Mask`
for the chord `1 -> 3`.  When the second button is pressed while the first is
held, the server reports `Button3` with `Button1Mask` in the event state, the
grab activates, and the action runs.

To know how long a button has been held (for `chord_timeout_ms`) and to give a
plain click-to-focus, a second, separate grab watches buttons 1 to 3 with no
modifier.  That handler records the press time, focuses the window under the
pointer, and immediately calls

    XAllowEvents(dpy, ReplayPointer, ev.time);

which releases the grab and hands the press to its original recipient.  A
press that turns out not to be part of a chord is replayed the same way.

Held actions (`move`, `resize`, `scroll`, `term`) grab the pointer themselves
while they run, and the release that ends them is consumed by their own loop.
Short actions keep the grab until both chord buttons are released, so the
second press never leaks into the application.

### The X11 limitation

The X server activates a passive grab only on the first button press of a
sequence:

> There can only be one grab on a device, so the check for the activation of
> passive grabs only happens when the first button is pressed.  Further
> buttons are not checked.
>
> -- x.org, *Grab processing*

and, from `XGrabButton(3)`, a passive grab is only created when

> the pointer is not grabbed, and the specified button is logically pressed
> when the specified modifier keys are logically down, and no other buttons or
> modifier keys are logically down.

When a plain click is delivered to an application, the server creates an
*implicit grab* for that client which lasts until all buttons are released.
While it is held, no other client's passive grab can activate.  Therefore the
window manager cannot see the second press of a chord whose first press
reached an application window.

This was verified directly: with the pointer over a client window, pressing 3
and then 1 delivered both presses to the application and the chord never
fired; with the pointer over the title bar or the empty plane, the same chord
fired.  Raising `chord_timeout_ms` to 3000 changed nothing, which rules out the
timeout as the cause.

The alternatives were rejected for version 0.1.0:

* **swallow the first press**: chords would work everywhere, but a normal
  click could no longer be replayed.  `ReplayPointer` reproduces only the most
  recent frozen event, so a press that has been held long enough to look for a
  chord cannot be handed back; the click would be lost.
* **synthesise the click**: `XSendEvent` cannot produce real input, and the
  XTEST extension is not a dependency we want to require for basic clicking.

So PITH WM keeps the guarantee that matters most -- application input is never
lost -- and takes chords on the frame, the title bar and the plane, which is
where windows are dragged anyway.  `bind super m1 move` and the other mouse
bindings cover the rest.  See ROADMAP.md for the XInput2 route that would
remove the limitation.

## Configuration

`config.c` splits each line into words (quotes, escapes, `#` comments) and
fills a `Config` structure.  Colours are kept as text and resolved by
`decor.c`, so the parser needs no display.

Reload parses into a scratch `Config` and only replaces the live one if the
whole file is valid:

    config_defaults(&tmp);
    r = config_parse_file(&tmp, path);
    if (r != 0) { config_free(&tmp); keep the old one; return; }
    config_free(&cfg); cfg = tmp;

`bind` and `chord` lines replace the built-in with the same key or button
pair rather than colliding with it, so a configuration file can copy the
defaults and edit them; the action `none` removes an entry.

Commands are stored as an argv vector and run with `fork` and `execvp`.  No
shell is involved, and no configuration line is ever executed as a script.

## Decorations

Simple decorations are rectangles: the frame background is the inner colour,
the client covers the middle, so the visible band *is* the inner border; the
frame's X11 border is the outer border.  Titles are drawn with an Xlib font and
respect `title_align` and `title_padding`.  Xlib cannot rotate text, so a title
on the left or right edge is drawn as a column of characters.

With libpng, `theme` loads nine-slice images: the four corners are drawn as
given and the sides are repeated.  If nothing loads, the manager warns and
falls back to simple decorations.  Without libpng the option reports that PNG
themes are not available and the build is otherwise identical.

## EWMH and ICCCM

Implemented: `WM_PROTOCOLS`, `WM_DELETE_WINDOW`, `WM_TAKE_FOCUS`,
`WM_NORMAL_HINTS` (minimum and maximum size), `WM_TRANSIENT_FOR`, `WM_STATE`,
`WM_NAME`, `_NET_WM_NAME`, `WM_CLASS`, `_NET_WM_PID`, `_NET_SUPPORTED`,
`_NET_SUPPORTING_WM_CHECK`, `_NET_ACTIVE_WINDOW`, `_NET_CLIENT_LIST`,
`_NET_CLOSE_WINDOW`, `_NET_WM_STATE` and `_NET_WM_STATE_FULLSCREEN`.

Only these are advertised in `_NET_SUPPORTED`.  `_NET_WM_PID` is used to
recognise the terminal started by `term`; without it the first new window
before a four second deadline takes the selected geometry.

Closing a window always uses `WM_DELETE_WINDOW`.  A window that does not
support it is reported and left open; `force_kill` opts in to `XKillClient`.

## Verification

Everything below was run on Linux with Xorg in a nested Xephyr server
(800x600) driven by `tests/xprobe`, which reports the managed client list and
injects real input through XTEST.

| Check | Result |
| --- | --- |
| Clean build, `-Wall -Wextra -Wpedantic` | no warnings |
| `make test` | 133 + 75 checks pass |
| Plain click reaches the application | `PRESS`/`RELEASE` logged by the test client |
| Chord `3 -> 1` on the title bar | `WM_DELETE_WINDOW` sent, client exits |
| Chord `1 -> 3` (term) | selection drawn, xterm placed exactly in the rectangle |
| Chord `2 -> 1` (move) | window follows the pointer, edge scrolling carries it |
| Chord `3 -> 2` (scroll) | viewport dragged; windows move under the pointer |
| Chord `1 -> 2` (jump) | nearest window focused and centred |
| `super+h` / `super+l` | viewport moved 256 px each way |
| `super+Tab` | focus moved in creation order, view centred |
| `super+f` twice | 800x600 at 0,0, then the saved geometry restored |
| `super+n`, `super+g` | nudge and grow applied to the focused window |
| Scroll plane until a window leaves the screen | frame unmapped, mapped again on return |
| `SIGHUP` with a valid file | new bindings active, message printed |
| `SIGHUP` with an invalid file | errors with line numbers, old bindings still active |
| `SIGTERM` | clients reparented to the root, same position, still mapped |
| Existing windows at start-up | adopted and framed |
| Unknown key names, bad colours | warnings, manager keeps running |

Not verified: the NetBSD 11.1 build and run (no such system was available),
multi-head setups, and a real (non-nested) X server.

## Testing strategy

* Pure logic -- plane arithmetic, frame layout, fullscreen state, the client
  list, the configuration parser -- is tested without a display, so `make
  test` works on a machine with no X server at all.
* Interactive behaviour is tested against a real server with real input via
  XTEST, because a synthetic `XSendEvent` press does not trigger grabs and
  would prove nothing about chords or click-through.
