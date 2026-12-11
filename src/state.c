/*
 * state.c -- pure client bookkeeping: list order, cycling, fullscreen
 * save/restore.  No Xlib calls, so tests/test_geometry.c links this file
 * directly.
 */

#include "pithwm.h"

#include <stddef.h>

/* Newest first, so cycling follows creation order from new to old. */
Client *clients;

void
client_list_add(Client *c)
{
	c->next = clients;
	clients = c;
	c->serial = client_serial_next();
}

void
client_list_remove(Client *c)
{
	Client **pp;

	for (pp = &clients; *pp != NULL; pp = &(*pp)->next) {
		if (*pp == c) {
			*pp = c->next;
			c->next = NULL;
			return;
		}
	}
}

Client *
client_by_window(Window w)
{
	Client *c;

	for (c = clients; c != NULL; c = c->next)
		if (c->win == w)
			return c;
	return NULL;
}

Client *
client_by_frame(Window f)
{
	Client *c;

	for (c = clients; c != NULL; c = c->next)
		if (c->frame == f)
			return c;
	return NULL;
}

/*
 * A window takes part in cycling when it is mapped by us and not hidden by
 * the plane (that is, it is on screen or can be brought there).
 */
int
client_selectable(const Client *c)
{
	return c != NULL && c->mapped && !c->hidden;
}

/* dir > 0: next in creation order; dir < 0: previous.  Wraps around. */
Client *
client_cycle(Client *from, int dir)
{
	Client *c, *first, *before, *last;
	int n = 0;

	first = NULL;
	for (c = clients; c != NULL; c = c->next) {
		if (!client_selectable(c))
			continue;
		if (first == NULL)
			first = c;
		n++;
	}
	if (n == 0)
		return NULL;
	if (from == NULL || !client_selectable(from))
		return first;

	if (dir > 0) {
		for (c = from->next; c != NULL; c = c->next)
			if (client_selectable(c))
				return c;
		return first;
	}

	/* previous: the last selectable entry that comes before "from" */
	before = NULL;
	for (c = clients; c != NULL && c != from; c = c->next)
		if (client_selectable(c))
			before = c;
	if (before != NULL)
		return before;

	last = NULL;
	for (c = clients; c != NULL; c = c->next)
		if (client_selectable(c))
			last = c;
	return last;
}

unsigned long
client_serial_next(void)
{
	static unsigned long serial = 0;

	return ++serial;
}

void
fs_begin(FsState *fs, Coord wx, Coord wy, int w, int h)
{
	fs->active = 1;
	fs->wx = wx;
	fs->wy = wy;
	fs->w = w;
	fs->h = h;
}

/* Returns 1 when a saved geometry was restored, 0 when there was none. */
int
fs_end(FsState *fs, Coord *wx, Coord *wy, int *w, int *h)
{
	if (!fs->active)
		return 0;
	if (wx != NULL)
		*wx = fs->wx;
	if (wy != NULL)
		*wy = fs->wy;
	if (w != NULL)
		*w = fs->w;
	if (h != NULL)
		*h = fs->h;
	fs->active = 0;
	return 1;
}
