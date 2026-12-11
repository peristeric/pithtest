/*
 * xprobe -- small X11 helper used by the PITH WM manual test procedure.
 *
 * It is not part of the window manager.  It can
 *   - create an ordinary application window that reports its input events,
 *   - print the managed client list with screen geometry,
 *   - synthesise pointer and keyboard input with the XTEST extension.
 *
 * usage:
 *   xprobe app TITLE [WIDTH HEIGHT]
 *   xprobe list
 *   xprobe seq < commands        (press/release/move/click/key/sleep)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>

static Display *dpy;
static Window root;

static void
msleep(int ms)
{
	struct timespec ts;

	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	nanosleep(&ts, NULL);
}

static void
do_sync(void)
{
	XSync(dpy, False);
}

static int
do_list(void)
{
	Atom list = XInternAtom(dpy, "_NET_CLIENT_LIST", False);
	Atom active_atom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
	Atom type;
	int format;
	unsigned long n = 0, after = 0, i;
	unsigned char *data = NULL;
	Window *wins = NULL;
	Window active = None;

	if (XGetWindowProperty(dpy, root, active_atom, 0, 1, False, XA_WINDOW,
		&type, &format, &n, &after, &data) == Success && data != NULL) {
		active = *(Window *)data;
		XFree(data);
		data = NULL;
	}
	if (XGetWindowProperty(dpy, root, list, 0, 256, False, XA_WINDOW,
		&type, &format, &n, &after, &data) != Success || data == NULL) {
		printf("clients: none\n");
		fflush(stdout);
		return 1;
	}
	wins = (Window *)data;
	printf("clients: %lu\n", n);
	for (i = 0; i < n; i++) {
		XWindowAttributes wa;
		Window child;
		int x = 0, y = 0;
		char *name = NULL;

		if (!XGetWindowAttributes(dpy, wins[i], &wa))
			continue;
		XTranslateCoordinates(dpy, wins[i], root, 0, 0, &x, &y,
		    &child);
		XFetchName(dpy, wins[i], &name);
		printf("  0x%08lx %-16s %4dx%-4d at %5d,%-5d map=%d%s\n",
		    (unsigned long)wins[i], name != NULL ? name : "(no name)",
		    wa.width, wa.height, x, y, wa.map_state,
		    wins[i] == active ? "  ACTIVE" : "");
		if (name != NULL)
			XFree(name);
	}
	XFree(data);
	fflush(stdout);
	return 0;
}

static int
do_tree(void)
{
	Window r, parent, *kids = NULL;
	unsigned int n = 0, i;

	if (!XQueryTree(dpy, root, &r, &parent, &kids, &n))
		return 1;
	printf("root children: %u\n", n);
	for (i = 0; i < n; i++) {
		XWindowAttributes wa;
		char *name = NULL;

		if (!XGetWindowAttributes(dpy, kids[i], &wa))
			continue;
		XFetchName(dpy, kids[i], &name);
		printf("  0x%08lx %-14s %4dx%-4d at %5d,%-5d map=%d%s%s\n",
		    (unsigned long)kids[i],
		    wa.class == InputOnly ? "InputOnly" : "InputOutput",
		    wa.width, wa.height, wa.x, wa.y, wa.map_state,
		    wa.override_redirect ? " override" : "",
		    name != NULL ? name : "");
		if (name != NULL)
			XFree(name);
	}
	if (kids != NULL)
		XFree(kids);
	fflush(stdout);
	return 0;
}

static int
do_app(const char *title, int w, int h)
{
	Window win;
	XSizeHints hints;
	Atom protocols[2];
	XEvent ev;

	win = XCreateSimpleWindow(dpy, root, 10, 10, (unsigned)w,
	    (unsigned)h, 1, BlackPixel(dpy, 0), WhitePixel(dpy, 0));
	XStoreName(dpy, win, title);
	memset(&hints, 0, sizeof hints);
	hints.flags = PSize | PMinSize;
	hints.width = w;
	hints.height = h;
	hints.min_width = 20;
	hints.min_height = 20;
	XSetWMNormalHints(dpy, win, &hints);
	protocols[0] = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
	protocols[1] = XInternAtom(dpy, "WM_TAKE_FOCUS", False);
	XSetWMProtocols(dpy, win, protocols, 2);
	XSelectInput(dpy, win, ButtonPressMask | ButtonReleaseMask |
	    PointerMotionMask | KeyPressMask | KeyReleaseMask |
	    StructureNotifyMask | ExposureMask | FocusChangeMask);
	XMapWindow(dpy, win);
	do_sync();
	printf("app 0x%lx %s\n", (unsigned long)win, title);
	fflush(stdout);

	for (;;) {
		XNextEvent(dpy, &ev);
		switch (ev.type) {
		case ButtonPress:
			printf("PRESS button %u at %d,%d state 0x%x\n",
			    ev.xbutton.button, ev.xbutton.x, ev.xbutton.y,
			    ev.xbutton.state);
			break;
		case ButtonRelease:
			printf("RELEASE button %u at %d,%d\n",
			    ev.xbutton.button, ev.xbutton.x, ev.xbutton.y);
			break;
		case MotionNotify:
			printf("MOTION %d,%d\n", ev.xmotion.x, ev.xmotion.y);
			break;
		case KeyPress:
			printf("KEY keycode %u state 0x%x\n", ev.xkey.keycode,
			    ev.xkey.state);
			break;
		case Expose:
			if (ev.xexpose.count == 0) {
				XClearWindow(dpy, win);
				XDrawString(dpy, win, DefaultGC(dpy, 0), 8, 20,
				    title, (int)strlen(title));
			}
			break;
		case ClientMessage:
			if ((Atom)ev.xclient.data.l[0] ==
			    XInternAtom(dpy, "WM_DELETE_WINDOW", False)) {
				printf("DELETE\n");
				fflush(stdout);
				return 0;
			}
			break;
		case ConfigureNotify:
			printf("CONFIGURE %dx%d+%d+%d\n", ev.xconfigure.width,
			    ev.xconfigure.height, ev.xconfigure.x,
			    ev.xconfigure.y);
			break;
		default:
			break;
		}
		fflush(stdout);
	}
}

static unsigned int
mod_keycode(const char *name)
{
	KeySym ks;
	KeyCode kc;

	ks = XStringToKeysym(name);
	if (ks == NoSymbol) {
		fprintf(stderr, "xprobe: unknown keysym %s\n", name);
		return 0;
	}
	kc = XKeysymToKeycode(dpy, ks);
	return kc;
}

static int
do_sequence(void)
{
	char line[256];

	while (fgets(line, sizeof line, stdin) != NULL) {
		char *cmd, *a1, *a2, *save = NULL;

		cmd = strtok_r(line, " \t\n", &save);
		if (cmd == NULL || cmd[0] == '#')
			continue;
		a1 = strtok_r(NULL, " \t\n", &save);
		a2 = strtok_r(NULL, " \t\n", &save);

		if (!strcmp(cmd, "press") && a1 != NULL) {
			XTestFakeButtonEvent(dpy, (unsigned)atoi(a1), True, 0);
		} else if (!strcmp(cmd, "release") && a1 != NULL) {
			XTestFakeButtonEvent(dpy, (unsigned)atoi(a1), False,
			    0);
		} else if (!strcmp(cmd, "click") && a1 != NULL) {
			XTestFakeButtonEvent(dpy, (unsigned)atoi(a1), True, 0);
			do_sync();
			msleep(30);
			XTestFakeButtonEvent(dpy, (unsigned)atoi(a1), False,
			    0);
		} else if (!strcmp(cmd, "move") && a1 != NULL && a2 != NULL) {
			XTestFakeMotionEvent(dpy, -1, atoi(a1), atoi(a2), 0);
		} else if (!strcmp(cmd, "key") && a1 != NULL) {
			unsigned int mod = 0, kc = mod_keycode(a1);

			if (a2 != NULL) {
				mod = mod_keycode(a1);
				kc = mod_keycode(a2);
			}
			if (mod != 0) {
				XTestFakeKeyEvent(dpy, mod, True, 0);
				do_sync();
				msleep(20);
			}
			if (kc != 0) {
				XTestFakeKeyEvent(dpy, kc, True, 0);
				do_sync();
				msleep(20);
				XTestFakeKeyEvent(dpy, kc, False, 0);
			}
			if (mod != 0) {
				do_sync();
				msleep(20);
				XTestFakeKeyEvent(dpy, mod, False, 0);
			}
		} else if (!strcmp(cmd, "sleep") && a1 != NULL) {
			msleep(atoi(a1));
		} else if (!strcmp(cmd, "sync")) {
			/* handled below */
		} else {
			fprintf(stderr, "xprobe: bad command '%s'\n", cmd);
			return 2;
		}
		do_sync();
	}
	return 0;
}

int
main(int argc, char **argv)
{
	dpy = XOpenDisplay(NULL);
	if (dpy == NULL) {
		fprintf(stderr, "xprobe: cannot open display\n");
		return 1;
	}
	root = DefaultRootWindow(dpy);

	if (argc >= 3 && !strcmp(argv[1], "app")) {
		int w = argc > 3 ? atoi(argv[3]) : 240;
		int h = argc > 4 ? atoi(argv[4]) : 160;

		return do_app(argv[2], w, h);
	}
	if (argc >= 2 && !strcmp(argv[1], "list"))
		return do_list();
	if (argc >= 2 && !strcmp(argv[1], "tree"))
		return do_tree();
	if (argc >= 2 && !strcmp(argv[1], "seq"))
		return do_sequence();

	fprintf(stderr, "usage: xprobe app TITLE [W H] | list | seq <cmds\n");
	return 2;
}
