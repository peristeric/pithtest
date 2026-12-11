/*
 * actions.c -- one dispatcher for keyboard bindings, mouse bindings and
 * chords, plus the interactive move/resize/scroll/selection loops.
 *
 * action_run() returns 1 when the action consumed the pointer press that
 * started it (it grabbed the pointer and ran a loop, so the matching release
 * is already gone).  It returns 0 for short actions, where input.c keeps the
 * grab until the release so that the click is not leaked to the client.
 */

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "pithwm.h"
#include "actions.h"

#define EDGE_TICK 15		/* milliseconds between edge scroll steps */

/* Run a command without a shell.  Returns the child pid, or -1. */
static long
spawn_argv(char *const *argv)
{
	pid_t pid;

	if (argv == NULL || argv[0] == NULL) {
		pith_warn("nothing to run");
		return -1;
	}
	pid = fork();
	if (pid < 0) {
		pith_warn("fork: %s", strerror(errno));
		return -1;
	}
	if (pid == 0) {
		sigset_t set;

		setsid();
		sigemptyset(&set);
		sigprocmask(SIG_SETMASK, &set, NULL);
		signal(SIGCHLD, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		execvp(argv[0], (char *const *)argv);
		fprintf(stderr, PITHWM_EXE ": cannot run %s: %s\n",
		    argv[0], strerror(errno));
		_exit(127);
	}
	return (long)pid;
}

void
action_spawn(char *const *argv)
{
	(void)spawn_argv(argv);
}

/* ------------------------------------------------------------ event helper */

static int
wait_event(XEvent *ev, long ms)
{
	while (!XPending(dpy)) {
		int r = wm_wait(ms);

		if (r <= 0)
			return 0;
	}
	XNextEvent(dpy, ev);
	return 1;
}

static int
grab_pointer(unsigned int shape, unsigned int mask)
{
	Cursor cur = XCreateFontCursor(dpy, shape);
	int r;

	r = XGrabPointer(dpy, root, False, mask, GrabModeAsync,
	    GrabModeAsync, None, cur, CurrentTime);
	if (r != GrabSuccess) {
		pith_warn("cannot grab the pointer (another client holds it)");
		return -1;
	}
	return 0;
}

/* ------------------------------------------------------------- edge scroll */

static int
near_edge(int x, int y)
{
	int t = cfg.edge_scroll_threshold;

	if (t <= 0)
		return 0;
	return x < t || y < t || x > screen_w - 1 - t || y > screen_h - 1 - t;
}

static void
edge_scroll(int x, int y)
{
	int t = cfg.edge_scroll_threshold;
	int s = cfg.edge_scroll_speed;
	Coord dx = 0, dy = 0;

	if (t <= 0 || s <= 0)
		return;
	if (x < t)
		dx = -s;
	else if (x > screen_w - 1 - t)
		dx = s;
	if (y < t)
		dy = -s;
	else if (y > screen_h - 1 - t)
		dy = s;
	if (dx != 0 || dy != 0)
		plane_set_view(view_x + dx, view_y + dy);
}

/* ------------------------------------------------------------------- move */

static int
do_move(Client *c)
{
	XEvent ev;
	Window r, child;
	int rx, ry, wx, wy;
	unsigned int mask;
	int start_rx, start_ry, start_sx, start_sy;

	start_sx = plane_screen(c->wx, view_x);
	start_sy = plane_screen(c->wy, view_y);
	if (grab_pointer(XC_fleur, ButtonPressMask | ButtonReleaseMask |
		PointerMotionMask) != 0)
		return 1;
	if (!XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask)) {
		XUngrabPointer(dpy, CurrentTime);
		return 1;
	}
	start_rx = rx;
	start_ry = ry;

	for (;;) {
		long wait;

		wait = near_edge(rx, ry) ? EDGE_TICK : 400;
		if (wait_event(&ev, wait)) {
			switch (ev.type) {
			case MotionNotify:
				rx = ev.xmotion.x_root;
				ry = ev.xmotion.y_root;
				break;
			case ButtonRelease:
				goto done;
			case Expose: {
				Client *x = client_by_frame(ev.xexpose.window);

				if (x != NULL)
					decor_paint(x);
				break;
			}
			default:
				break;
			}
		}
		/*
		 * Scroll first: the window's world position is derived from the
		 * pointer afterwards, so it keeps the same place on screen while
		 * the plane moves under it.  A window dragged to the edge
		 * therefore travels across the plane and never gets stuck.
		 */
		edge_scroll(rx, ry);
		c->wx = view_x + (start_sx + (rx - start_rx));
		c->wy = view_y + (start_sy + (ry - start_ry));
		client_apply_geometry(c);
	}

done:
	XUngrabPointer(dpy, CurrentTime);
	return 1;
}

/* ----------------------------------------------------------------- resize */

static int
do_resize(Client *c)
{
	XEvent ev;
	Window r, child;
	int rx, ry, wx, wy;
	unsigned int mask;
	int start_rx, start_ry;
	int start_w, start_h;
	int total_w, total_h, relx, rely;
	int left = 0, right = 0, top = 0, bottom = 0;
	Coord anchor_right, anchor_bottom;

	total_w = c->fw + 2 * c->obw;
	total_h = c->fh + 2 * c->obw;
	if (grab_pointer(XC_sizing, ButtonPressMask | ButtonReleaseMask |
		PointerMotionMask) != 0)
		return 1;
	if (!XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask)) {
		XUngrabPointer(dpy, CurrentTime);
		return 1;
	}
	start_rx = rx;
	start_ry = ry;
	start_w = c->w;
	start_h = c->h;
	relx = rx - plane_screen(c->wx, view_x);
	rely = ry - plane_screen(c->wy, view_y);

	if (relx < total_w / 3)
		left = 1;
	else if (relx > total_w * 2 / 3)
		right = 1;
	if (rely < total_h / 3)
		top = 1;
	else if (rely > total_h * 2 / 3)
		bottom = 1;
	if (!left && !right && !top && !bottom) {
		right = 1;
		bottom = 1;
	}
	anchor_right = c->wx + total_w;
	anchor_bottom = c->wy + total_h;

	for (;;) {
		if (wait_event(&ev, 400)) {
			switch (ev.type) {
			case MotionNotify:
				rx = ev.xmotion.x_root;
				ry = ev.xmotion.y_root;
				break;
			case ButtonRelease:
				goto done;
			case Expose: {
				Client *x = client_by_frame(ev.xexpose.window);

				if (x != NULL)
					decor_paint(x);
				break;
			}
			default:
				break;
			}
		}
		{
			int dx = rx - start_rx;
			int dy = ry - start_ry;
			int nw = start_w;
			int nh = start_h;

			if (left)
				nw = start_w - dx;
			else if (right)
				nw = start_w + dx;
			if (top)
				nh = start_h - dy;
			else if (bottom)
				nh = start_h + dy;

			if (nw < 20)
				nw = 20;
			if (nh < 20)
				nh = 20;
			c->w = nw;
			c->h = nh;
			c->w = c->w < c->min_w ? c->min_w : c->w;
			c->h = c->h < c->min_h ? c->min_h : c->h;
			if (c->max_w > 0 && c->w > c->max_w)
				c->w = c->max_w;
			if (c->max_h > 0 && c->h > c->max_h)
				c->h = c->max_h;
			if (c->w > 20000)
				c->w = 20000;
			if (c->h > 20000)
				c->h = 20000;

			decor_layout(c);
			if (left)
				c->wx = anchor_right -
				    (c->fw + 2 * c->obw);
			if (top)
				c->wy = anchor_bottom -
				    (c->fh + 2 * c->obw);
			client_apply_geometry(c);
		}
	}

done:
	XUngrabPointer(dpy, CurrentTime);
	return 1;
}

/* ----------------------------------------------------------------- scroll */

static int
do_scroll(void)
{
	XEvent ev;
	Window r, child;
	int rx, ry, wx, wy;
	unsigned int mask;
	int start_rx, start_ry;
	Coord start_view_x, start_view_y;

	if (grab_pointer(XC_fleur, ButtonPressMask | ButtonReleaseMask |
		PointerMotionMask) != 0)
		return 1;
	if (!XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask)) {
		XUngrabPointer(dpy, CurrentTime);
		return 1;
	}
	start_rx = rx;
	start_ry = ry;
	start_view_x = view_x;
	start_view_y = view_y;

	for (;;) {
		if (!wait_event(&ev, 400))
			continue;
		switch (ev.type) {
		case MotionNotify:
			rx = ev.xmotion.x_root;
			ry = ev.xmotion.y_root;
			break;
		case ButtonPress:
			if (ev.xbutton.button == Button4) {
				plane_scroll(DIR_UP, cfg.scroll_step);
				wm_apply_view();
			} else if (ev.xbutton.button == Button5) {
				plane_scroll(DIR_DOWN, cfg.scroll_step);
				wm_apply_view();
			} else if (ev.xbutton.button == 6) {
				plane_scroll(DIR_LEFT, cfg.scroll_step);
				wm_apply_view();
			} else if (ev.xbutton.button == 7) {
				plane_scroll(DIR_RIGHT, cfg.scroll_step);
				wm_apply_view();
			}
			continue;
		case ButtonRelease:
			if (ev.xbutton.button >= Button4 && ev.xbutton.button <= 7)
				continue;
			goto done;
		default:
			continue;
		}
		if (cfg.scroll_drag) {
			plane_set_view(start_view_x - (rx - start_rx),
			    start_view_y - (ry - start_ry));
			wm_apply_view();
		}
	}

done:
	XUngrabPointer(dpy, CurrentTime);
	return 1;
}

/* -------------------------------------------------------------- selection */

static Window sel_win[4];
static int sel_open;

static void
sel_create(void)
{
	XSetWindowAttributes attr;
	unsigned long colour;
	int i;

	colour = decor_selection_pixel();
	attr.override_redirect = True;
	attr.background_pixel = colour;
	attr.event_mask = 0;
	for (i = 0; i < 4; i++) {
		sel_win[i] = XCreateWindow(dpy, root, 0, 0, 1, 1, 0,
		    CopyFromParent, InputOutput, CopyFromParent,
		    CWOverrideRedirect | CWBackPixel | CWEventMask, &attr);
	}
	sel_open = 1;
}

static void
sel_show(int x1, int y1, int x2, int y2)
{
	int t = cfg.selection_width;
	int w, h, i;

	if (x1 > x2) {
		int tmp = x1;

		x1 = x2;
		x2 = tmp;
	}
	if (y1 > y2) {
		int tmp = y1;

		y1 = y2;
		y2 = tmp;
	}
	w = x2 - x1 + t;
	h = y2 - y1 + t;
	XMoveResizeWindow(dpy, sel_win[0], x1, y1, (unsigned)w, (unsigned)t);
	XMoveResizeWindow(dpy, sel_win[1], x1, y2, (unsigned)w, (unsigned)t);
	XMoveResizeWindow(dpy, sel_win[2], x1, y1, (unsigned)t, (unsigned)h);
	XMoveResizeWindow(dpy, sel_win[3], x2, y1, (unsigned)t, (unsigned)h);
	for (i = 0; i < 4; i++)
		XMapRaised(dpy, sel_win[i]);
}

static void
sel_destroy(void)
{
	int i;

	if (!sel_open)
		return;
	for (i = 0; i < 4; i++) {
		if (sel_win[i] != None)
			XDestroyWindow(dpy, sel_win[i]);
		sel_win[i] = None;
	}
	sel_open = 0;
}

/* The term action: select a rectangle, then spawn the terminal in it. */
static int
do_term(void)
{
	XEvent ev;
	int rx, ry;
	int start_rx, start_ry, end_rx, end_ry;
	int wx1, wy1, ww, wh;
	long pid;

	if (cfg.terminal.argc < 1) {
		pith_warn("no terminal is configured (see 'terminal' in "
		    "the configuration file)");
		return 0;
	}

	if (!cfg.term_selection) {
		pid = spawn_argv(cfg.terminal.argv);
		(void)pid;
		return 0;
	}

	if (grab_pointer(XC_crosshair, ButtonPressMask | ButtonReleaseMask |
		PointerMotionMask) != 0)
		return 1;
	wm_pointer_position(&rx, &ry);
	start_rx = end_rx = rx;
	start_ry = end_ry = ry;
	sel_create();
	sel_show(start_rx, start_ry, end_rx, end_ry);

	for (;;) {
		if (!wait_event(&ev, 400))
			continue;
		if (ev.type == MotionNotify) {
			rx = ev.xmotion.x_root;
			ry = ev.xmotion.y_root;
			sel_show(start_rx, start_ry, rx, ry);
		} else if (ev.type == ButtonRelease) {
			end_rx = ev.xbutton.x_root;
			end_ry = ev.xbutton.y_root;
			break;
		} else if (ev.type == ButtonPress &&
		    ev.xbutton.button != Button1) {
			/* any other button cancels the selection */
			sel_destroy();
			XUngrabPointer(dpy, CurrentTime);
			return 1;
		}
	}
	sel_destroy();
	XUngrabPointer(dpy, CurrentTime);
	XSync(dpy, False);

	if (end_rx < start_rx) {
		int tmp = start_rx;

		start_rx = end_rx;
		end_rx = tmp;
	}
	if (end_ry < start_ry) {
		int tmp = start_ry;

		start_ry = end_ry;
		end_ry = tmp;
	}
	ww = end_rx - start_rx;
	wh = end_ry - start_ry;
	if (ww < 20 || wh < 20) {
		/* too small to be a rectangle: use a comfortable default */
		ww = 640;
		wh = 400;
		if (ww > screen_w)
			ww = screen_w;
		if (wh > screen_h)
			wh = screen_h;
		start_rx = (screen_w - ww) / 2;
		start_ry = (screen_h - wh) / 2;
	}
	if (start_rx < 0)
		start_rx = 0;
	if (start_ry < 0)
		start_ry = 0;

	wx1 = (int)(view_x + start_rx);
	wy1 = (int)(view_y + start_ry);
	pid = spawn_argv(cfg.terminal.argv);
	term_expect(pid, wx1, wy1, ww, wh);
	return 1;
}

/* ------------------------------------------------------------------- jump */

#define JUMP_RING 4

static int
do_jump(void)
{
	static Coord anchor_x, anchor_y;
	static time_t anchor_time;
	static Client *visited[JUMP_RING];
	static int visited_i;
	static Client *last;
	Client *c, *best = NULL;
	double best_d = 0;
	int px, py, i, skip;

	wm_pointer_position(&px, &py);
	if (last == NULL || last != focused || time(NULL) - anchor_time > 3) {
		anchor_x = view_x + px;
		anchor_y = view_y + py;
		visited_i = 0;
		for (i = 0; i < JUMP_RING; i++)
			visited[i] = NULL;
	}
	anchor_time = time(NULL);

	for (c = clients; c != NULL; c = c->next) {
		Coord cx, cy;
		double d;

		if (!client_selectable(c) || c == focused)
			continue;
		skip = 0;
		for (i = 0; i < JUMP_RING; i++)
			if (visited[i] == c)
				skip = 1;
		if (skip && client_selectable(c))
			continue;

		cx = c->wx + (c->fw + 2 * c->obw) / 2;
		cy = c->wy + (c->fh + 2 * c->obw) / 2;
		d = (double)(cx - anchor_x) * (double)(cx - anchor_x) +
		    (double)(cy - anchor_y) * (double)(cy - anchor_y);
		if (best == NULL || d < best_d) {
			best = c;
			best_d = d;
		}
	}
	if (best == NULL) {
		/* every window has been visited: try again from scratch */
		for (c = clients; c != NULL; c = c->next) {
			Coord cx, cy;
			double d;

			if (!client_selectable(c) || c == focused)
				continue;
			cx = c->wx + (c->fw + 2 * c->obw) / 2;
			cy = c->wy + (c->fh + 2 * c->obw) / 2;
			d = (double)(cx - anchor_x) *
			    (double)(cx - anchor_x) +
			    (double)(cy - anchor_y) * (double)(cy - anchor_y);
			if (best == NULL || d < best_d) {
				best = c;
				best_d = d;
			}
		}
		visited_i = 0;
		for (i = 0; i < JUMP_RING; i++)
			visited[i] = NULL;
	}
	if (best == NULL) {
		/* only one window: keep it in the middle */
		if (focused != NULL)
			client_center_view(focused);
		return 0;
	}
	visited[visited_i] = best;
	visited_i = (visited_i + 1) % JUMP_RING;
	last = best;
	client_activate(best);
	client_center_view(best);
	return 0;
}

/* --------------------------------------------------------------- dispatch */

/* The focused window; the window under the pointer when nothing has focus. */
static Client *
target_window(void)
{
	return focused != NULL ? focused : client_under_pointer();
}

static void
do_nudge(const Action *a)
{
	Client *c = target_window();
	long d = action_amount(a);

	if (c == NULL)
		return;
	switch (a->dir) {
	case DIR_LEFT:
		client_move(c, -d, 0);
		break;
	case DIR_RIGHT:
		client_move(c, d, 0);
		break;
	case DIR_UP:
		client_move(c, 0, -d);
		break;
	case DIR_DOWN:
		client_move(c, 0, d);
		break;
	default:
		break;
	}
}

static void
do_grow(const Action *a)
{
	Client *c = target_window();
	long d = action_amount(a);

	if (c == NULL)
		return;
	switch (a->dir) {
	case DIR_LEFT:
		client_resize(c, c->w - (int)d, c->h);
		break;
	case DIR_RIGHT:
		client_resize(c, c->w + (int)d, c->h);
		break;
	case DIR_UP:
		client_resize(c, c->w, c->h - (int)d);
		break;
	case DIR_DOWN:
		client_resize(c, c->w, c->h + (int)d);
		break;
	default:
		break;
	}
}

int
action_run(Action *a, int release)
{
	Client *c;

	(void)release;

	switch (a->type) {
	case ACT_MOVE:
		c = client_under_pointer();
		if (c == NULL)
			return 0;
		client_focus(c);
		return do_move(c);
	case ACT_RESIZE:
		c = client_under_pointer();
		if (c == NULL)
			return 0;
		client_focus(c);
		return do_resize(c);
	case ACT_SCROLL:
		return do_scroll();
	case ACT_KBSCROLL:
		plane_scroll(a->dir, action_amount(a));
		wm_apply_view();
		return 0;
	case ACT_NUDGE:
		do_nudge(a);
		return 0;
	case ACT_GROW:
		do_grow(a);
		return 0;
	case ACT_NEXT:
	case ACT_PREV:
		c = client_cycle(focused, a->type == ACT_NEXT ? 1 : -1);
		if (c == NULL)
			return 0;
		client_focus(c);
		if (cfg.center_next_prev)
			client_center_view(c);
		else
			client_ensure_visible(c);
		return 0;
	case ACT_JUMP:
		return do_jump();
	case ACT_CENTER:
		client_center_view(target_window());
		return 0;
	case ACT_FULLSCREEN:
		client_toggle_fullscreen(target_window());
		return 0;
	case ACT_KILLWSEL:
		icccm_delete_client(client_under_pointer());
		return 0;
	case ACT_FASTKILL:
		icccm_delete_client(focused);
		return 0;
	case ACT_TERM:
		return do_term();
	case ACT_SPAWN:
		if (a->argc > 0)
			action_spawn(a->argv);
		else if (cfg.terminal.argc > 0)
			action_spawn(cfg.terminal.argv);
		else
			pith_warn("no terminal is configured");
		return 0;
	case ACT_RELOAD:
		if (release)
			wm_reload();
		else
			wm_reload();
		return 0;
	case ACT_QUIT:
		running = 0;
		return 0;
	case ACT_NONE:
	default:
		return 0;
	}
}
