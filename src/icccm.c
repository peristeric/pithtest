/*
 * icccm.c -- ICCCM and EWMH properties.
 *
 * Only what PITH WM actually implements is advertised.  Zoom, iconification
 * and other compositor features are not advertised at all.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

static Window check_window = None;

static Atom
atom(const char *name)
{
	return XInternAtom(dpy, name, False);
}

void
icccm_init(void)
{
	atoms.WM_PROTOCOLS = atom("WM_PROTOCOLS");
	atoms.WM_DELETE_WINDOW = atom("WM_DELETE_WINDOW");
	atoms.WM_TAKE_FOCUS = atom("WM_TAKE_FOCUS");
	atoms.WM_STATE = atom("WM_STATE");
	atoms.WM_NAME = XA_WM_NAME;
	atoms.WM_CLASS = XA_WM_CLASS;
	atoms.NET_SUPPORTED = atom("_NET_SUPPORTED");
	atoms.NET_SUPPORTING_WM_CHECK = atom("_NET_SUPPORTING_WM_CHECK");
	atoms.NET_WM_NAME = atom("_NET_WM_NAME");
	atoms.NET_ACTIVE_WINDOW = atom("_NET_ACTIVE_WINDOW");
	atoms.NET_CLIENT_LIST = atom("_NET_CLIENT_LIST");
	atoms.NET_CLOSE_WINDOW = atom("_NET_CLOSE_WINDOW");
	atoms.NET_WM_STATE = atom("_NET_WM_STATE");
	atoms.NET_WM_STATE_FULLSCREEN = atom("_NET_WM_STATE_FULLSCREEN");
	atoms.NET_WM_WINDOW_TYPE = atom("_NET_WM_WINDOW_TYPE");
	atoms.NET_WM_WINDOW_TYPE_DIALOG = atom("_NET_WM_WINDOW_TYPE_DIALOG");
	atoms.NET_WM_PID = atom("_NET_WM_PID");
	atoms.UTF8_STRING = atom("UTF8_STRING");
}

void
icccm_set_supported(void)
{
	Atom supported[] = {
		atoms.NET_SUPPORTED,
		atoms.NET_SUPPORTING_WM_CHECK,
		atoms.NET_WM_NAME,
		atoms.NET_ACTIVE_WINDOW,
		atoms.NET_CLIENT_LIST,
		atoms.NET_CLOSE_WINDOW,
		atoms.NET_WM_STATE,
		atoms.NET_WM_STATE_FULLSCREEN,
	};

	XChangeProperty(dpy, root, atoms.NET_SUPPORTED, XA_ATOM, 32,
	    PropModeReplace, (unsigned char *)supported,
	    (int)(sizeof supported / sizeof supported[0]));

	check_window = XCreateSimpleWindow(dpy, root, -10, -10, 1, 1, 0, 0, 0);
	XChangeProperty(dpy, check_window, atoms.NET_SUPPORTING_WM_CHECK,
	    XA_WINDOW, 32, PropModeReplace,
	    (unsigned char *)&check_window, 1);
	XChangeProperty(dpy, check_window, atoms.NET_WM_NAME, atoms.UTF8_STRING,
	    8, PropModeReplace,
	    (const unsigned char *)PITHWM_NAME, (int)strlen(PITHWM_NAME));
	XChangeProperty(dpy, root, atoms.NET_SUPPORTING_WM_CHECK, XA_WINDOW,
	    32, PropModeReplace, (unsigned char *)&check_window, 1);
}

static int other_wm;

static int
catch_other_wm(Display *d, XErrorEvent *e)
{
	(void)d;
	if (e->error_code == BadAccess)
		other_wm = 1;
	return 0;
}

void
icccm_check_other_wm(void)
{
	XErrorHandler old;

	other_wm = 0;
	old = XSetErrorHandler(catch_other_wm);
	XSelectInput(dpy, root, SubstructureRedirectMask);
	XSync(dpy, False);
	XSetErrorHandler(old);
	if (other_wm)
		pith_die("another window manager is already running on %s",
		    DisplayString(dpy));
}

void
icccm_update_client_list(void)
{
	Client *c;
	Window *list;
	int n = 0, i;

	for (c = clients; c != NULL; c = c->next)
		n++;
	if (n == 0) {
		XChangeProperty(dpy, root, atoms.NET_CLIENT_LIST, XA_WINDOW,
		    32, PropModeReplace, (unsigned char *)NULL, 0);
		return;
	}
	list = xcalloc((size_t)n, sizeof *list);
	/* EWMH order: oldest first, ours is newest first */
	i = n;
	for (c = clients; c != NULL; c = c->next)
		list[--i] = c->win;
	XChangeProperty(dpy, root, atoms.NET_CLIENT_LIST, XA_WINDOW, 32,
	    PropModeReplace, (unsigned char *)list, n);
	free(list);
}

void
icccm_set_active_window(Client *c)
{
	Window w = c != NULL ? c->win : None;

	XChangeProperty(dpy, root, atoms.NET_ACTIVE_WINDOW, XA_WINDOW, 32,
	    PropModeReplace, (unsigned char *)&w, 1);
}

/* Read the properties PITH WM cares about from a client window. */
void
icccm_read_client(Client *c)
{
	Atom *protocols = NULL;
	int n = 0, i;
	XSizeHints hints;
	long supplied = 0;
	Window transient = None;
	char *name = NULL;

	c->has_delete = 0;
	c->has_take_focus = 0;
	c->wants_input = 1;
	c->min_w = c->min_h = 0;
	c->max_w = c->max_h = 0;
	c->transient_for = None;

	if (XGetWMProtocols(dpy, c->win, &protocols, &n)) {
		for (i = 0; i < n; i++) {
			if (protocols[i] == atoms.WM_DELETE_WINDOW)
				c->has_delete = 1;
			if (protocols[i] == atoms.WM_TAKE_FOCUS)
				c->has_take_focus = 1;
		}
		XFree(protocols);
	}
	if (XGetWMNormalHints(dpy, c->win, &hints, &supplied)) {
		if (hints.flags & PMinSize) {
			c->min_w = hints.min_width;
			c->min_h = hints.min_height;
		}
		if (hints.flags & PMaxSize) {
			c->max_w = hints.max_width;
			c->max_h = hints.max_height;
		}
	}
	{
		XWMHints *hints = XGetWMHints(dpy, c->win);

		if (hints != NULL) {
			if (hints->flags & InputHint)
				c->wants_input = hints->input != False;
			XFree(hints);
		}
	}
	if (XGetTransientForHint(dpy, c->win, &transient))
		c->transient_for = transient;
	if (XFetchName(dpy, c->win, &name)) {
		if (name != NULL) {
			snprintf(c->title, sizeof c->title, "%s", name);
			XFree(name);
		}
	}
}

/* _NET_WM_NAME (UTF-8) is newer and usually nicer than WM_NAME. */
void
client_set_title(Client *c)
{
	Atom type;
	int format;
	unsigned long nitems, after;
	unsigned char *data = NULL;

	if (XGetWindowProperty(dpy, c->win, atoms.NET_WM_NAME, 0, 1024, False,
		atoms.UTF8_STRING, &type, &format, &nitems, &after,
		&data) == Success && data != NULL && nitems > 0) {
		size_t len = nitems < sizeof c->title - 1 ? nitems :
		    sizeof c->title - 1;

		memcpy(c->title, data, len);
		c->title[len] = '\0';
		XFree(data);
		return;
	}
	if (data != NULL)
		XFree(data);

	{
		char *name = NULL;

		if (XFetchName(dpy, c->win, &name) && name != NULL) {
			snprintf(c->title, sizeof c->title, "%s", name);
			XFree(name);
		} else {
			c->title[0] = '\0';
		}
	}
}

void
icccm_update_state(Client *c)
{
	long state = NormalState;
	Atom fs = atoms.NET_WM_STATE_FULLSCREEN;

	XChangeProperty(dpy, c->win, atoms.WM_STATE, atoms.WM_STATE, 32,
	    PropModeReplace, (unsigned char *)&state, 1);

	if (c->fullscreen)
		XChangeProperty(dpy, c->win, atoms.NET_WM_STATE, XA_ATOM, 32,
		    PropModeReplace, (unsigned char *)&fs, 1);
	else
		XChangeProperty(dpy, c->win, atoms.NET_WM_STATE, XA_ATOM, 32,
		    PropModeReplace, (unsigned char *)NULL, 0);
}

/*
 * Ask a client to close.  WM_DELETE_WINDOW is the polite way; a client that
 * does not support it is left alone unless force_kill is enabled, because
 * XKillClient would lose its work.
 */
void
icccm_delete_client(Client *c)
{
	XEvent ev;

	if (c == NULL)
		return;

	if (!c->has_delete) {
		pith_warn("window 0x%lx (%s) does not support WM_DELETE_WINDOW; "
		    "not closing it", (unsigned long)c->win,
		    c->title[0] != '\0' ? c->title : "untitled");
		if (cfg.force_kill) {
			pith_warn("force_kill is enabled: killing the client");
			XKillClient(dpy, c->win);
		}
		return;
	}

	memset(&ev, 0, sizeof ev);
	ev.xclient.type = ClientMessage;
	ev.xclient.window = c->win;
	ev.xclient.message_type = atoms.WM_PROTOCOLS;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)atoms.WM_DELETE_WINDOW;
	ev.xclient.data.l[1] = CurrentTime;
	XSendEvent(dpy, c->win, False, NoEventMask, &ev);
}

/* Give the root window back the way we found it. */
void
icccm_finish(void)
{
	if (dpy == NULL)
		return;
	XDeleteProperty(dpy, root, atoms.NET_SUPPORTING_WM_CHECK);
	XDeleteProperty(dpy, root, atoms.NET_SUPPORTED);
	XDeleteProperty(dpy, root, atoms.NET_CLIENT_LIST);
	XDeleteProperty(dpy, root, atoms.NET_ACTIVE_WINDOW);
	if (check_window != None) {
		XDestroyWindow(dpy, check_window);
		check_window = None;
	}
}

void
icccm_take_focus(Client *c)
{
	XEvent ev;

	memset(&ev, 0, sizeof ev);
	ev.xclient.type = ClientMessage;
	ev.xclient.window = c->win;
	ev.xclient.message_type = atoms.WM_PROTOCOLS;
	ev.xclient.format = 32;
	ev.xclient.data.l[0] = (long)atoms.WM_TAKE_FOCUS;
	ev.xclient.data.l[1] = CurrentTime;
	XSendEvent(dpy, c->win, False, NoEventMask, &ev);
}
