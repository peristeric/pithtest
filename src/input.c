/*
 * input.c -- keyboard and pointer bindings, and the mouse chord machine.
 *
 * Chord strategy
 * -------------
 * A chord starts with a held button and ends with a second button pressed
 * while the first is still down.  X11 can report the held button through the
 * modifier state of the second press, so PITH WM installs a passive grab on
 * the second button with the mask of the first one.  A plain click therefore
 * never enters a grab on the client window: there is nothing to replay and
 * application input is untouched.
 *
 * The first button press is still watched through a grab of its own so that
 * chord_timeout_ms can be applied; that grab is released immediately with
 * XAllowEvents(ReplayPointer), which hands the press back to its original
 * recipient.  A press that is too old to be part of a chord, or that is not
 * the second button of any chord, is replayed the same way.
 */

#include <stdio.h>
#include <string.h>

#include "pithwm.h"

#define EXTRA_MASKS 4

static unsigned int numlock_mask;
static unsigned int extra_masks[EXTRA_MASKS];
static int nextra;

static KeyCode binding_keycode[MAX_BINDINGS];

static int chord_active;
static int chord_down;		/* chord buttons still held */
static int chord_first;
static int chord_second;
static Time press_time[MAX_BUTTONS + 1];

static const unsigned int button_mask[MAX_BUTTONS + 1] = {
	0, Button1Mask, Button2Mask, Button3Mask, Button4Mask, Button5Mask
};

/* ---------------------------------------------------------------- grabbing */

static void
find_numlock(void)
{
	XModifierKeymap *map;
	KeyCode numlock;
	int i, j;

	numlock_mask = 0;
	map = XGetModifierMapping(dpy);
	numlock = XKeysymToKeycode(dpy, XK_Num_Lock);
	if (map == NULL)
		return;
	for (i = 0; i < 8; i++) {
		for (j = 0; j < map->max_keypermod; j++) {
			if (map->modifiermap[i * map->max_keypermod + j] ==
			    numlock)
				numlock_mask |= (1u << i);
		}
	}
	XFreeModifiermap(map);

	nextra = 0;
	extra_masks[nextra++] = 0;
	extra_masks[nextra++] = LockMask;
	if (numlock_mask != 0 && numlock_mask != LockMask) {
		extra_masks[nextra++] = numlock_mask;
		extra_masks[nextra++] = numlock_mask | LockMask;
	}
}

static void
grab_key(Window w, unsigned int mods, const char *name)
{
	KeySym ks;
	KeyCode kc;
	int i;

	ks = XStringToKeysym(name);
	if (ks == NoSymbol) {
		pith_warn("unknown key name '%s' (binding ignored)", name);
		return;
	}
	kc = XKeysymToKeycode(dpy, ks);
	if (kc == 0) {
		pith_warn("no keycode for '%s' (binding ignored)", name);
		return;
	}
	if (mods == BIND_ANY_MODS) {
		XGrabKey(dpy, kc, AnyModifier, w, True, GrabModeAsync,
		    GrabModeAsync);
		return;
	}
	for (i = 0; i < nextra; i++)
		XGrabKey(dpy, kc, mods | extra_masks[i], w, True,
		    GrabModeAsync, GrabModeAsync);
}

static void
grab_button(Window w, int button, unsigned int mods)
{
	int i;

	if (mods == BIND_ANY_MODS) {
		XGrabButton(dpy, (unsigned)button, AnyModifier, w, False,
		    ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
		    GrabModeSync, GrabModeAsync, None, None);
		return;
	}
	for (i = 0; i < nextra; i++)
		XGrabButton(dpy, (unsigned)button, mods | extra_masks[i], w,
		    False, ButtonPressMask | ButtonReleaseMask |
		    PointerMotionMask, GrabModeSync, GrabModeAsync, None, None);
}

static void
grab_bindings(Window w)
{
	int i;

	for (i = 0; i < cfg.nbindings; i++) {
		const Binding *b = &cfg.bindings[i];

		if (b->button != 0)
			grab_button(w, b->button, b->mods);
		else
			grab_key(w, b->mods, b->key);
	}
}

static void
grab_chords(Window w)
{
	int i;
	unsigned int mask;

	for (i = 0; i < cfg.nchords; i++) {
		const Chord *ch = &cfg.chords[i];

		if (ch->first < 1 || ch->first > MAX_BUTTONS ||
		    ch->second < 1 || ch->second > MAX_BUTTONS)
			continue;
		mask = button_mask[ch->first];
		/* passive grab on the second button while the first is held */
		{
			int j;

			for (j = 0; j < nextra; j++)
				XGrabButton(dpy, (unsigned)ch->second,
				    mask | extra_masks[j], w, False,
				    ButtonPressMask | ButtonReleaseMask |
				    PointerMotionMask, GrabModeSync,
				    GrabModeAsync, None, None);
		}
	}
}

/*
 * Watch the first buttons of a chord so that the timeout can be measured and
 * so that a plain click can focus the window under the pointer.  The grab is
 * released at once with ReplayPointer, so clients see the press normally.
 */
static void
grab_plain(Window w)
{
	int b, j;

	for (b = 1; b <= 3; b++) {
		for (j = 0; j < nextra; j++)
			XGrabButton(dpy, (unsigned)b, extra_masks[j], w,
			    False, ButtonPressMask | ButtonReleaseMask |
			    PointerMotionMask, GrabModeSync, GrabModeAsync,
			    None, None);
	}
}

void
input_grab_root(void)
{
	grab_bindings(root);
	grab_chords(root);
	grab_plain(root);
}

void
input_grab_window(Client *c)
{
	if (c->win != None) {
		grab_bindings(c->win);
		grab_chords(c->win);
		grab_plain(c->win);
	}
	if (c->frame != None) {
		grab_bindings(c->frame);
		grab_chords(c->frame);
		grab_plain(c->frame);
	}
}

void
input_ungrab_window(Client *c)
{
	Window windows[2];
	int i;

	windows[0] = c->win;
	windows[1] = c->frame;
	for (i = 0; i < 2; i++) {
		if (windows[i] == None)
			continue;
		XUngrabKey(dpy, AnyKey, AnyModifier, windows[i]);
		XUngrabButton(dpy, AnyButton, AnyModifier, windows[i]);
	}
}

int
input_init(void)
{
	find_numlock();
	input_regrab_all();
	return 0;
}

void
input_finish(void)
{
	XUngrabKey(dpy, AnyKey, AnyModifier, root);
	XUngrabButton(dpy, AnyButton, AnyModifier, root);
}

void
input_regrab_all(void)
{
	Client *c;
	int i;

	XUngrabKey(dpy, AnyKey, AnyModifier, root);
	XUngrabButton(dpy, AnyButton, AnyModifier, root);

	for (i = 0; i < MAX_BINDINGS; i++)
		binding_keycode[i] = 0;
	for (i = 0; i < cfg.nbindings; i++) {
		const Binding *b = &cfg.bindings[i];
		KeySym ks;

		if (b->button != 0)
			continue;
		ks = XStringToKeysym(b->key);
		if (ks != NoSymbol)
			binding_keycode[i] = XKeysymToKeycode(dpy, ks);
	}

	input_grab_root();
	for (c = clients; c != NULL; c = c->next) {
		input_ungrab_window(c);
		input_grab_window(c);
	}
	XSync(dpy, False);
}

/* --------------------------------------------------------------- dispatch */

static Binding *
binding_for_button(unsigned int state, unsigned int button)
{
	int i;

	for (i = 0; i < cfg.nbindings; i++) {
		Binding *b = &cfg.bindings[i];

		if (b->button == 0 || (unsigned int)b->button != button)
			continue;
		if (b->mods == BIND_ANY_MODS || b->mods == state)
			return b;
	}
	return NULL;
}

static Chord *
chord_for(int first, unsigned int second)
{
	int i;

	for (i = 0; i < cfg.nchords; i++) {
		if (cfg.chords[i].first == first &&
		    (unsigned int)cfg.chords[i].second == second)
			return &cfg.chords[i];
	}
	return NULL;
}

static int
chord_in_time(int first, Time t)
{
	long delta;

	if (cfg.chord_timeout_ms <= 0)
		return 1;
	if (first < 1 || first > MAX_BUTTONS)
		return 1;
	if (press_time[first] == 0)
		return 1;
	delta = (long)(t - press_time[first]);
	if (delta < 0)
		return 1;
	return delta <= cfg.chord_timeout_ms;
}

void
input_handle_key(XKeyEvent *ev)
{
	unsigned int clean = ev->state & ~(LockMask | numlock_mask);
	int i;

	for (i = 0; i < cfg.nbindings; i++) {
		Binding *b = &cfg.bindings[i];

		if (b->button != 0)
			continue;
		if (binding_keycode[i] != ev->keycode)
			continue;
		if (b->mods != BIND_ANY_MODS && b->mods != clean)
			continue;
		action_run(&b->action, 0);
		return;
	}
}

void
input_handle_button_press(XButtonEvent *ev)
{
	unsigned int clean = ev->state & ~(LockMask | numlock_mask);
	Binding *b;
	Chord *ch = NULL;
	int first = 0;
	int consumed = 0;

	/* 1. a mouse binding with a modifier */
	b = binding_for_button(clean, ev->button);
	if (b != NULL) {
		consumed = action_run(&b->action, 0);
		if (!consumed) {
			XAllowEvents(dpy, AsyncPointer, ev->time);
			chord_active = 1;
			chord_down = 1;
			chord_first = (int)ev->button;
			chord_second = (int)ev->button;
		}
		return;
	}

	/* 2. the second button of a chord */
	if (clean == Button1Mask)
		first = 1;
	else if (clean == Button2Mask)
		first = 2;
	else if (clean == Button3Mask)
		first = 3;

	if (first != 0) {
		ch = chord_for(first, ev->button);
		if (ch != NULL && chord_in_time(first, ev->time)) {
			pith_debug("chord %d -> %u: %s", first, ev->button,
			    action_name(ch->action.type));
			consumed = action_run(&ch->action, 0);
			if (!consumed) {
				XAllowEvents(dpy, AsyncPointer, ev->time);
				chord_active = 1;
				chord_down = 2;
				chord_first = first;
				chord_second = (int)ev->button;
			}
			return;
		}
	}

	/* 3. an ordinary press: remember it, then let it through untouched */
	if (ev->button <= MAX_BUTTONS)
		press_time[ev->button] = ev->time;

	if (ev->button == Button1) {
		Client *c = client_under_pointer();

		if (c != NULL && c != focused)
			client_focus(c);
	}
	if ((ev->button == Button4 || ev->button == Button5) &&
	    client_under_pointer() == NULL) {
		/* the wheel over the empty plane scrolls the view */
		plane_scroll(ev->button == Button4 ? DIR_UP : DIR_DOWN,
		    cfg.scroll_step);
		wm_apply_view();
	}

	XAllowEvents(dpy, ReplayPointer, ev->time);
}

void
input_handle_button_release(XButtonEvent *ev)
{
	if (chord_active) {
		if ((int)ev->button == chord_second ||
		    (int)ev->button == chord_first) {
			chord_down--;
			if (chord_down <= 0) {
				chord_active = 0;
				XUngrabPointer(dpy, CurrentTime);
				XSync(dpy, False);
			}
		}
		/* the buttons of a chord never reach the application */
		return;
	}
	if (ev->button <= MAX_BUTTONS)
		press_time[ev->button] = 0;
	XAllowEvents(dpy, ReplayPointer, ev->time);
}

void
input_handle_motion(XMotionEvent *ev)
{
	(void)ev;
}
