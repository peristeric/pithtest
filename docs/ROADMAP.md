# PITH WM -- roadmap

This is what version 0.1.0 does not do, why, and in which order it could be
added.  Nothing here is implemented yet.

## 1. Chords inside client windows (XInput2)

Version 0.1.0 cannot see a chord whose first press reached an application,
because X11 activates passive grabs only on the first button press (see
DESIGN.md, *The X11 limitation*).

The way out is XInput2 raw events.  `XI_RawButtonPress` and
`XI_RawButtonRelease` are delivered to clients that select them on the root
window regardless of grabs, and they are delivered *in addition* to the normal
events, so application input is untouched.  With raw events the manager knows
that a second button went down while the first was held, even when the press
belongs to an application.

That would make `jump`, `killwsel`, `term`, `center` and `next`/`prev` usable
over any part of the screen.  Held actions (`move`, `resize`, `scroll`) would
still need the pointer, so they would keep working from the frame; a fair
compromise is to grab the pointer when the raw chord is recognised and accept
that the application also saw the press.

Cost: the XInput2 protocol.  It can be driven through Xlib's generic event
cookie API without linking libXi, but it is a substantial amount of protocol
code.  It must be optional, with 0.1.0 behaviour as the fallback.

## 2. Zoom

Not implemented, and deliberately not faked.  Scaling application contents
requires either a compositing manager (to scale an off-screen pixmap of each
window) or a rendering model where the client draws at the zoomed size.
Resizing windows is not zoom.

A future version could ship an optional compositing helper: the window manager
would redirect each client into an off-screen pixmap, scale it into the frame
and translate pointer coordinates back.  That is a different program, and it
belongs in a separate binary so that the base manager keeps only Xlib.

## 3. Multi-head

The plane is currently single-screen: `screen_w` and `screen_h` come from the
default screen.  Xinerama or RandR would give a bounding box for placement and
per-monitor fullscreen.  The coordinate model already allows it; only the
window placement and fullscreen rectangle need to learn about heads.

## 4. Decorations

* Gtk/Qt client-side decoration hints (`_GTK_FRAME_EXTENTS`,
  `_MOTIF_WM_HINTS`): a client asking for no decorations should get none.
* Title on left/right is drawn as a column of characters because Xlib cannot
  rotate text.  A theme with rotated images would look better; a small
  XRender-free glyph rotation bitmap cache could be generated at start-up.
* Per-window decoration rules (by class).

## 5. Animations

`animations` is parsed and ignored.  A small frame timer could ease scrolling,
`nudge` and window moves, as the reference design does, at the cost of a
periodic wake-up.  It should stay off by default, and must never be a
prerequisite for correctness.

## 6. Session and state

* Remember window positions across restarts.
* `_NET_STARTUP_ID` / startup notification so that spawn-under-cursor can
  identify a new window instead of guessing with `_NET_WM_PID` and a timeout.
* A `_NET_WM_STATE_STICKY`-like concept is unnecessary on an infinite plane,
  but a "home" action that returns the view to the origin would be useful.

## 7. Small gaps

* Iconification is refused (`WM_CHANGE_STATE` is ignored).  The plane replaces
  icons; a "minimise to plane" action could move a window far away instead.
* `WM_HINTS` input model is not read; focus is always taken.
* Resize honours minimum and maximum size, but not size increments
  (`PAspect`, `PResizeInc`), which terminals use to stay on a character grid.
* No ICCCM session management.
* Tests could be extended to run the whole manual procedure automatically
  under Xvfb as part of `make test`, when a display is available.

## Order

1. Size increments and `_MOTIF_WM_HINTS` (small, low risk).
2. XInput2 raw chords (highest value).
3. Multi-head.
4. Animations.
5. Compositing zoom, as a separate optional program.
