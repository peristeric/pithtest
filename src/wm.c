/*
 * wm.c -- X11 ownership, the event loop and the event handlers.
 */

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#include "pithwm.h"

Display *dpy;
int screen_num;
Window root;

Client *focused;
Atoms atoms;

volatile sig_atomic_t running = 1;
volatile sig_atomic_t reload_requested = 0;

static int xerror_count;

static int
xerror(Display *d, XErrorEvent *e)
{
	char text[128];

	(void)d;
	switch (e->error_code) {
	case BadWindow:
	case BadDrawable:
	case BadMatch:
	case BadValue:
		/* normal while windows come and go */
		return 0;
	case BadAccess:
		if (xerror_count++ == 0)
			pith_warn("X error: BadAccess (a grab or the window "
			    "manager selection is held by another client)");
		return 0;
	default:
		break;
	}
	XGetErrorText(dpy, e->error_code, text, sizeof text);
	pith_warn("X error: %s (request %d.%d)", text, e->request_code,
	    e->minor_code);
	return 0;
}

/* ------------------------------------------------------------------- startup */

static void
adopt_existing(void)
{
	Window r, parent, *children = NULL;
	unsigned int n = 0, i;

	if (!XQueryTree(dpy, root, &r, &parent, &children, &n))
		return;
	for (i = 0; i < n; i++) {
		XWindowAttributes wa;

		if (!XGetWindowAttributes(dpy, children[i], &wa))
			continue;
		if (wa.override_redirect || wa.class == InputOnly)
			continue;
		if (wa.map_state != IsViewable)
			continue;
		client_manage(children[i], 1);
	}
	if (children != NULL)
		XFree(children);
}

int
wm_init(int argc, char **argv)
{
	Client *c;
	int i;

	(void)argc;
	(void)argv;

	dpy = XOpenDisplay(NULL);
	if (dpy == NULL)
		pith_die("cannot open display '%s'", XDisplayName(NULL));

	screen_num = DefaultScreen(dpy);
	root = RootWindow(dpy, screen_num);
	screen_w = DisplayWidth(dpy, screen_num);
	screen_h = DisplayHeight(dpy, screen_num);

	XSetErrorHandler(xerror);

	/* children must not inherit our X connection */
	fcntl(ConnectionNumber(dpy), F_SETFD, FD_CLOEXEC);

	icccm_init();
	icccm_check_other_wm();

	XSelectInput(dpy, root, SubstructureRedirectMask |
	    SubstructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
	    PointerMotionMask | ExposureMask | EnterWindowMask |
	    FocusChangeMask);

	icccm_set_supported();
	if (decor_init() != 0)
		return -1;
	XDefineCursor(dpy, root, XCreateFontCursor(dpy, XC_left_ptr));
	input_init();

	adopt_existing();

	/* autostart runs once, never on reload */
	for (i = 0; i < cfg.ncommands; i++)
		action_spawn(cfg.commands[i].argv);

	XSync(dpy, False);
	(void)c;
	return 0;
}

/* --------------------------------------------------------------------- view */

void
wm_apply_view(void)
{
	Client *c;

	for (c = clients; c != NULL; c = c->next)
		client_apply_geometry(c);
}

int
wm_wait(long ms)
{
	fd_set fds;
	struct timeval tv;
	int fd = ConnectionNumber(dpy);

	if (fd < 0 || fd >= FD_SETSIZE) {
		/* fall back to a plain sleep */
		struct timespec ts;

		ts.tv_sec = ms / 1000;
		ts.tv_nsec = (ms % 1000) * 1000000L;
		if (ms > 0)
			nanosleep(&ts, NULL);
		return XPending(dpy) ? 1 : 0;
	}
	FD_ZERO(&fds);
	FD_SET(fd, &fds);
	tv.tv_sec = ms / 1000;
	tv.tv_usec = (ms % 1000) * 1000;
	return select(fd + 1, &fds, NULL, NULL, &tv);
}

/* ------------------------------------------------------------------ reload */

void
wm_reload(void)
{
	Client *c;

	if (config_load(&cfg) != 0)
		return;

	input_regrab_all();
	decor_reload();
	for (c = clients; c != NULL; c = c->next) {
		client_apply_geometry(c);
		decor_paint(c);
	}
	pith_warn("configuration reloaded");
}

/* ---------------------------------------------------------------- handlers */

static void
on_configure_request(XConfigureRequestEvent *e)
{
	Client *c = client_by_window(e->window);
	XWindowChanges wc;

	if (c == NULL || c->fullscreen) {
		wc.x = e->x;
		wc.y = e->y;
		wc.width = e->width;
		wc.height = e->height;
		wc.border_width = e->border_width;
		wc.sibling = e->above;
		wc.stack_mode = e->detail;
		XConfigureWindow(dpy, e->window, (unsigned)e->value_mask, &wc);
		return;
	}

	if (e->value_mask & CWWidth)
		c->w = e->width;
	if (e->value_mask & CWHeight)
		c->h = e->height;
	if (c->w < 1)
		c->w = 1;
	if (c->h < 1)
		c->h = 1;
	if (c->min_w > 0 && c->w < c->min_w)
		c->w = c->min_w;
	if (c->min_h > 0 && c->h < c->min_h)
		c->h = c->min_h;
	if (c->max_w > 0 && c->w > c->max_w)
		c->w = c->max_w;
	if (c->max_h > 0 && c->h > c->max_h)
		c->h = c->max_h;

	/* dialogs may choose where they appear; ordinary windows may not */
	if (c->transient_for != None &&
	    (e->value_mask & (CWX | CWY))) {
		int x = (e->value_mask & CWX) ? e->x : plane_screen(c->wx, view_x);
		int y = (e->value_mask & CWY) ? e->y : plane_screen(c->wy, view_y);

		c->wx = view_x + x;
		c->wy = view_y + y;
	}
	if (e->value_mask & CWStackMode)
		client_raise(c);

	client_apply_geometry(c);
}

static void
on_unmap(XUnmapEvent *e)
{
	Client *c = client_by_window(e->window);

	if (c == NULL)
		return;
	if (c->ignore_unmap > 0) {
		c->ignore_unmap--;
		return;
	}
	if (e->event == root)
		return;
	client_unmanage(c, 0);
}

static void
on_destroy(XDestroyWindowEvent *e)
{
	Client *c = client_by_window(e->window);

	if (c != NULL) {
		client_unmanage(c, 1);
		return;
	}
	/* a frame we destroyed ourselves: nothing to do */
}

static void
on_property(XPropertyEvent *e)
{
	Client *c = client_by_window(e->window);

	if (c == NULL)
		return;
	if (e->atom == atoms.NET_WM_NAME || e->atom == XA_WM_NAME) {
		client_set_title(c);
		decor_paint(c);
	} else if (e->atom == XA_WM_NORMAL_HINTS ||
	    e->atom == atoms.WM_PROTOCOLS) {
		icccm_read_client(c);
		client_set_title(c);
	}
}

static void
on_client_message(XClientMessageEvent *e)
{
	Client *c;

	if (e->message_type == atoms.NET_CLOSE_WINDOW) {
		icccm_delete_client(client_by_window(e->window));
		return;
	}
	if (e->message_type == atoms.NET_ACTIVE_WINDOW) {
		c = client_by_window(e->window);
		if (c != NULL) {
			client_focus(c);
			client_raise(c);
		}
		return;
	}
	if (e->message_type == atoms.NET_WM_STATE) {
		c = client_by_window(e->window);
		if (c == NULL)
			return;
		if ((Atom)e->data.l[1] == atoms.NET_WM_STATE_FULLSCREEN ||
		    (Atom)e->data.l[2] == atoms.NET_WM_STATE_FULLSCREEN)
			client_toggle_fullscreen(c);
		return;
	}
	/* WM_CHANGE_STATE (iconify) is not supported: there is no icon area */
}

static void
on_enter(XCrossingEvent *e)
{
	Client *c;

	if (!cfg.focus_follow_mouse)
		return;
	if (e->mode != NotifyNormal)
		return;
	c = client_by_window(e->window);
	if (c == NULL)
		c = client_by_frame(e->window);
	if (c != NULL && c != focused && c->mapped && !c->hidden)
		client_focus(c);
}

static void
on_expose(XExposeEvent *e)
{
	Client *c = client_by_frame(e->window);

	if (c != NULL && e->count == 0)
		decor_paint(c);
}

static void
handle(XEvent *ev)
{
	switch (ev->type) {
	case MapRequest:
		client_manage(ev->xmaprequest.window, 0);
		break;
	case ConfigureRequest:
		on_configure_request(&ev->xconfigurerequest);
		break;
	case UnmapNotify:
		on_unmap(&ev->xunmap);
		break;
	case DestroyNotify:
		on_destroy(&ev->xdestroywindow);
		break;
	case PropertyNotify:
		on_property(&ev->xproperty);
		break;
	case ClientMessage:
		on_client_message(&ev->xclient);
		break;
	case EnterNotify:
		on_enter(&ev->xcrossing);
		break;
	case ButtonPress:
		input_handle_button_press(&ev->xbutton);
		break;
	case ButtonRelease:
		input_handle_button_release(&ev->xbutton);
		break;
	case MotionNotify:
		input_handle_motion(&ev->xmotion);
		break;
	case KeyPress:
		input_handle_key(&ev->xkey);
		break;
	case Expose:
		on_expose(&ev->xexpose);
		break;
	case MappingNotify:
		XRefreshKeyboardMapping(&ev->xmapping);
		if (ev->xmapping.request == MappingKeyboard ||
		    ev->xmapping.request == MappingModifier)
			input_regrab_all();
		break;
	case FocusIn:
	case FocusOut:
	case ReparentNotify:
	case ConfigureNotify:
	case MapNotify:
	default:
		break;
	}
}

void
wm_run(void)
{
	while (running) {
		XEvent ev;

		if (reload_requested) {
			reload_requested = 0;
			wm_reload();
		}
		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			handle(&ev);
			if (!running)
				return;
		}
		if (reload_requested)
			continue;
		if (wm_wait(200) < 0 && errno != EINTR)
			break;
	}
}

void
wm_cleanup(void)
{
	if (dpy == NULL)
		return;
	input_finish();
	client_release_all();
	icccm_finish();
	XSync(dpy, False);
	decor_finish();
	XCloseDisplay(dpy);
	dpy = NULL;
}
