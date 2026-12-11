/*
 * client.c -- managing, moving, resizing and focusing application windows.
 *
 * A client is reparented into a frame window that we own.  The frame's world
 * position is stored in the Client; the screen position is always derived
 * from it and the viewport, so scrolling the plane never moves data around.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pithwm.h"
#include "client.h"

/* Pending terminal: the next suitable window gets the selected geometry. */
static int term_pending;
static long term_pid;
static Coord term_wx, term_wy;
static int term_w, term_h;
static time_t term_deadline;

#define TERM_TIMEOUT 4		/* seconds */

void
term_expect(long pid, Coord wx, Coord wy, int w, int h)
{
	term_pending = 1;
	term_pid = pid;
	term_wx = wx;
	term_wy = wy;
	term_w = w;
	term_h = h;
	term_deadline = time(NULL) + TERM_TIMEOUT;
}

static long
client_pid(Window w)
{
	Atom type;
	int format;
	unsigned long nitems, after;
	unsigned char *data = NULL;
	long pid = 0;

	if (XGetWindowProperty(dpy, w, atoms.NET_WM_PID, 0, 1, False,
		XA_CARDINAL, &type, &format, &nitems, &after, &data) == Success &&
	    data != NULL && nitems > 0 && format == 32)
		pid = (long)*(unsigned long *)data;
	if (data != NULL)
		XFree(data);
	return pid;
}

/* Apply the geometry of a pending terminal spawn.  Returns 1 when applied. */
int
term_apply(Client *c)
{
	long pid;

	if (!term_pending)
		return 0;
	if (time(NULL) > term_deadline) {
		term_pending = 0;
		return 0;
	}
	pid = client_pid(c->win);
	if (pid != 0 && term_pid > 0 && pid != term_pid)
		return 0;	/* a different program appeared first */

	c->wx = term_wx;
	c->wy = term_wy;
	c->w = term_w > 0 ? term_w : c->w;
	c->h = term_h > 0 ? term_h : c->h;
	term_pending = 0;
	return 1;
}

/* ------------------------------------------------------------------- geometry */

static int
clamp_size(int v, int min, int max)
{
	if (min > 0 && v < min)
		v = min;
	if (max > 0 && v > max)
		v = max;
	if (v < 1)
		v = 1;
	if (v > 20000)
		v = 20000;
	return v;
}

/*
 * Where is this client on screen right now?  XTranslateCoordinates is exact
 * (it walks the frame we placed it in); the arithmetic is the fallback for
 * windows that are not viewable at the moment.
 */
static void
client_screen_position(Client *c, int *x, int *y)
{
	Window child;

	*x = plane_screen(c->wx, view_x) + c->obw + c->cx;
	*y = plane_screen(c->wy, view_y) + c->obw + c->cy;
	if (XTranslateCoordinates(dpy, c->win, root, 0, 0, x, y, &child)) {
		/* x and y were updated in place */
	}
}

void
client_resize(Client *c, int w, int h)
{
	c->w = clamp_size(w, c->min_w, c->max_w);
	c->h = clamp_size(h, c->min_h, c->max_h);
	client_apply_geometry(c);
}

void
client_move(Client *c, Coord dx, Coord dy)
{
	c->wx += dx;
	c->wy += dy;
	if (c->wx > WORLD_LIMIT)
		c->wx = WORLD_LIMIT;
	if (c->wx < -WORLD_LIMIT)
		c->wx = -WORLD_LIMIT;
	if (c->wy > WORLD_LIMIT)
		c->wy = WORLD_LIMIT;
	if (c->wy < -WORLD_LIMIT)
		c->wy = -WORLD_LIMIT;
	client_apply_geometry(c);
}

void
client_configure(Client *c, int x, int y, int w, int h)
{
	c->wx = view_x + x;
	c->wy = view_y + y;
	c->w = clamp_size(w, c->min_w, c->max_w);
	c->h = clamp_size(h, c->min_h, c->max_h);
	client_apply_geometry(c);
}

/*
 * Push the world position to X11.  Windows that are completely off screen are
 * unmapped, which is what makes the plane infinite: nothing is ever drawn at
 * a coordinate the X server cannot represent.
 */
void
client_apply_geometry(Client *c)
{
	int sx, sy, total_w, total_h, visible;

	if (c->frame == None)
		return;

	if (c->fullscreen) {
		c->w = screen_w;
		c->h = screen_h;
		c->wx = view_x;
		c->wy = view_y;
	}

	decor_layout(c);
	sx = plane_screen(c->wx, view_x);
	sy = plane_screen(c->wy, view_y);
	total_w = c->fw + 2 * c->obw;
	total_h = c->fh + 2 * c->obw;

	visible = c->fullscreen ||
	    (sx + total_w > 0 && sx < screen_w &&
	     sy + total_h > 0 && sy < screen_h);

	if (!visible) {
		if (!c->hidden) {
			XUnmapWindow(dpy, c->frame);
			c->hidden = 1;
		}
		return;
	}
	if (c->hidden) {
		XMapWindow(dpy, c->frame);
		c->hidden = 0;
	}

	XSetWindowBorderWidth(dpy, c->frame, (unsigned)c->obw);
	XMoveResizeWindow(dpy, c->frame, sx + c->obw, sy + c->obw,
	    (unsigned)c->fw, (unsigned)c->fh);
	XMoveResizeWindow(dpy, c->win, c->cx, c->cy, (unsigned)c->w,
	    (unsigned)c->h);
}

/* ------------------------------------------------------------------ placement */

void
wm_pointer_position(int *x, int *y)
{
	Window r, child;
	int rx, ry, wx, wy;
	unsigned int mask;

	*x = 0;
	*y = 0;
	if (!XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask))
		return;
	*x = rx;
	*y = ry;
}

/*
 * Pick a screen position for a new window: under the pointer by default,
 * kept fully on screen so that nothing is born out of sight.
 */
void
client_place(Client *c)
{
	int px, py, sx, sy;
	int total_w = c->fw + 2 * c->obw;
	int total_h = c->fh + 2 * c->obw;

	wm_pointer_position(&px, &py);
	if (cfg.spawn_under_cursor) {
		sx = px;
		sy = py;
	} else {
		sx = (screen_w - total_w) / 2;
		sy = (screen_h - total_h) / 2;
	}
	if (sx + total_w > screen_w)
		sx = screen_w - total_w;
	if (sy + total_h > screen_h)
		sy = screen_h - total_h;
	if (sx < 0)
		sx = 0;
	if (sy < 0)
		sy = 0;
	c->wx = view_x + sx;
	c->wy = view_y + sy;
}

/* --------------------------------------------------------------------- stack */

/* Raise a window and, with it, every dialog that belongs to it. */
void
client_raise(Client *c)
{
	Client *t;

	if (c == NULL || c->frame == None)
		return;
	XRaiseWindow(dpy, c->frame);
	for (t = clients; t != NULL; t = t->next)
		if (t->transient_for == c->win && t->frame != None &&
		    !t->hidden)
			XRaiseWindow(dpy, t->frame);
}

void
client_lower(Client *c)
{
	if (c != NULL && c->frame != None)
		XLowerWindow(dpy, c->frame);
}

/* --------------------------------------------------------------------- focus */

void
client_ensure_visible(Client *c)
{
	int sx, sy, w, h;

	if (c->fullscreen)
		return;
	sx = plane_screen(c->wx, view_x);
	sy = plane_screen(c->wy, view_y);
	w = c->fw + 2 * c->obw;
	h = c->fh + 2 * c->obw;
	if (sx < 0 || sy < 0 || sx + w > screen_w || sy + h > screen_h) {
		plane_center(c->wx, c->wy, w, h);
		wm_apply_view();
	}
}

void
client_center_view(Client *c)
{
	if (c == NULL)
		return;
	if (c->fullscreen) {
		plane_set_view(c->wx, c->wy);
	} else {
		plane_center(c->wx, c->wy, c->fw + 2 * c->obw,
		    c->fh + 2 * c->obw);
	}
	wm_apply_view();
}

void
client_focus(Client *c)
{
	Client *old = focused;

	if (c != NULL) {
		if (!c->mapped)
			return;
		if (c->hidden)
			client_ensure_visible(c);
	}
	focused = c;

	if (c == NULL) {
		XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
	} else {
		client_raise(c);
		/*
		 * ICCCM input model: a window that does not want input
		 * (InputHint False) is only told about the focus through
		 * WM_TAKE_FOCUS.
		 */
		if (c->wants_input || !c->has_take_focus)
			XSetInputFocus(dpy, c->win, RevertToPointerRoot,
			    CurrentTime);
		if (c->has_take_focus)
			icccm_take_focus(c);
	}
	icccm_set_active_window(c);
	if (old != NULL && old != c)
		decor_paint(old);
	if (c != NULL)
		decor_paint(c);
	if (c != NULL && cfg.center_on_focus && old != c)
		client_center_view(c);
}

/* Focus a window and make sure it is on screen. */
void
client_activate(Client *c)
{
	if (c == NULL)
		return;
	if (c->hidden)
		client_ensure_visible(c);
	client_focus(c);
}

/* ---------------------------------------------------------------- fullscreen */

void
client_toggle_fullscreen(Client *c)
{
	Coord wx, wy;
	int w, h;

	if (c == NULL)
		return;
	if (!c->fullscreen) {
		fs_begin(&c->fs, c->wx, c->wy, c->w, c->h);
		c->fullscreen = 1;
	} else {
		if (fs_end(&c->fs, &wx, &wy, &w, &h)) {
			c->wx = wx;
			c->wy = wy;
			c->w = w;
			c->h = h;
		}
		c->fullscreen = 0;
	}
	icccm_update_state(c);
	client_apply_geometry(c);
	decor_paint(c);
}

/* --------------------------------------------------------------- hit testing */

Client *
client_under_pointer(void)
{
	Window r, parent, *children = NULL;
	unsigned int n = 0, i;
	int rx, ry, wx, wy;
	unsigned int mask;
	Client *found = NULL;

	if (!XQueryPointer(dpy, root, &r, &r, &rx, &ry, &wx, &wy, &mask))
		return NULL;
	if (!XQueryTree(dpy, root, &r, &parent, &children, &n))
		return NULL;
	/* children are listed bottom to top */
	for (i = n; i > 0; i--) {
		Client *c = client_by_frame(children[i - 1]);
		int sx, sy, w, h;

		if (c == NULL || c->hidden)
			continue;
		sx = plane_screen(c->wx, view_x);
		sy = plane_screen(c->wy, view_y);
		w = c->fw + 2 * c->obw;
		h = c->fh + 2 * c->obw;
		if (rx >= sx && rx < sx + w && ry >= sy && ry < sy + h) {
			found = c;
			break;
		}
	}
	if (children != NULL)
		XFree(children);
	return found;
}

Client *
client_focused_or_pointer(void)
{
	Client *c = client_under_pointer();

	return c != NULL ? c : focused;
}

/* -------------------------------------------------------------------- manage */

Client *
client_manage(Window w, int already_mapped)
{
	Client *c;
	XWindowAttributes wa;
	int viewable;

	if (client_by_window(w) != NULL)
		return NULL;
	if (!XGetWindowAttributes(dpy, w, &wa))
		return NULL;
	if (wa.override_redirect)
		return NULL;
	if (wa.class == InputOnly)
		return NULL;

	c = xcalloc(1, sizeof *c);
	c->win = w;
	c->w = wa.width > 0 ? wa.width : 1;
	c->h = wa.height > 0 ? wa.height : 1;
	c->mapped = 0;
	c->fs.active = 0;
	c->title[0] = '\0';
	viewable = (wa.map_state == IsViewable) || already_mapped;

	icccm_read_client(c);
	client_set_title(c);
	decor_layout(c);

	/* a terminal spawned by the term action takes the selected geometry */
	if (!term_apply(c))
		client_place(c);

	decor_setup_frame(c);
	if (c->frame == None) {
		free(c);
		return NULL;
	}

	XAddToSaveSet(dpy, w);
	XSetWindowBorderWidth(dpy, w, 0);
	XSelectInput(dpy, w, PropertyChangeMask | StructureNotifyMask |
	    FocusChangeMask | EnterWindowMask);

	if (viewable)
		c->ignore_unmap++;	/* reparenting a viewable window unmaps it */

	XReparentWindow(dpy, w, c->frame, c->cx, c->cy);
	client_list_add(c);
	input_grab_window(c);
	icccm_update_state(c);

	c->mapped = 1;
	decor_paint(c);
	client_apply_geometry(c);
	XMapWindow(dpy, w);
	if (!c->hidden)
		XMapRaised(dpy, c->frame);

	client_focus(c);
	icccm_update_client_list();
	pith_debug("manage 0x%lx \"%s\" %dx%d at %lld,%lld",
	    (unsigned long)w, c->title, c->w, c->h, c->wx, c->wy);
	return c;
}

void
client_unmanage(Client *c, int destroyed)
{
	if (c == NULL)
		return;

	pith_debug("unmanage 0x%lx \"%s\" destroyed=%d",
	    (unsigned long)c->win, c->title, destroyed);
	input_ungrab_window(c);

	if (!destroyed) {
		XGrabServer(dpy);
		XSelectInput(dpy, c->win, NoEventMask);
		XRemoveFromSaveSet(dpy, c->win);
		{
			int x, y;

			client_screen_position(c, &x, &y);
			XReparentWindow(dpy, c->win, root, x, y);
		}
		XMapWindow(dpy, c->win);
		XSync(dpy, False);
		XUngrabServer(dpy);
	}

	if (focused == c)
		focused = NULL;
	client_list_remove(c);
	if (c->frame != None)
		XDestroyWindow(dpy, c->frame);
	free(c);

	icccm_update_client_list();
	if (focused == NULL) {
		Client *n = client_cycle(NULL, 1);

		if (n != NULL)
			client_focus(n);
	}
	icccm_set_active_window(focused);
}

/*
 * Called when PITH WM exits: give every client back to the root window at a
 * sensible position so that the applications stay usable.
 */
void
client_release_all(void)
{
	Client *c, *next;

	for (c = clients; c != NULL; c = next) {
		next = c->next;
		XSelectInput(dpy, c->win, NoEventMask);
		XUngrabButton(dpy, AnyButton, AnyModifier, c->win);
		XRemoveFromSaveSet(dpy, c->win);
		XSetWindowBorderWidth(dpy, c->win, 0);
		{
			int x, y;

			client_screen_position(c, &x, &y);
			XReparentWindow(dpy, c->win, root, x, y);
			XMoveResizeWindow(dpy, c->win, x, y,
			    (unsigned)c->w, (unsigned)c->h);
		}
		XMapWindow(dpy, c->win);
		if (c->frame != None)
			XDestroyWindow(dpy, c->frame);
		free(c);
	}
	clients = NULL;
	focused = NULL;
}
