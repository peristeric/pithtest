/*
 * test_geometry.c -- plane arithmetic, frame layout, fullscreen state and the
 * client list.  Links without Xlib.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

static int failures;
static int checks;

#define CHECK(cond) do {						\
	checks++;							\
	if (!(cond)) {							\
		fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++;						\
	}								\
} while (0)

static void
reset_plane(void)
{
	plane_set_view(0, 0);
	cfg.scroll_step = 64;
	cfg.scroll_drag = 1;
	cfg.scroll_step = 64;
}

static void
test_translation(void)
{
	reset_plane();
	CHECK(plane_screen(100, 0) == 100);
	CHECK(plane_screen(100, 40) == 60);
	CHECK(plane_screen(-100, 40) == -140);

	plane_set_view(1000, 500);
	CHECK(plane_screen(1000, view_x) == 0);
	CHECK(plane_screen(1040, view_x) == 40);

	/* far coordinates clamp instead of wrapping */
	CHECK(plane_screen(WORLD_LIMIT, 0) == SCREEN_LIMIT);
	CHECK(plane_screen(-WORLD_LIMIT, 0) == -SCREEN_LIMIT);
	CHECK(plane_screen(0, WORLD_LIMIT) == -SCREEN_LIMIT);
}

static void
test_scroll(void)
{
	reset_plane();
	plane_scroll(DIR_LEFT, 64);
	CHECK(view_x == -64);
	CHECK(view_y == 0);
	/* scrolling left moves the viewport left, windows move right */
	CHECK(plane_screen(0, view_x) == 64);

	plane_scroll(DIR_RIGHT, 128);
	CHECK(view_x == 64);

	plane_scroll(DIR_UP, 10);
	CHECK(view_y == -10);
	plane_scroll(DIR_DOWN, 30);
	CHECK(view_y == 20);

	/* amount 0 falls back to scroll_step */
	plane_set_view(0, 0);
	plane_scroll(DIR_RIGHT, 0);
	CHECK(view_x == cfg.scroll_step);
}

static void
test_view_limits(void)
{
	reset_plane();
	plane_set_view(WORLD_LIMIT * 4, -WORLD_LIMIT * 4);
	CHECK(view_x == WORLD_LIMIT);
	CHECK(view_y == -WORLD_LIMIT);
	/* no overflow in the difference */
	CHECK(plane_screen(-WORLD_LIMIT, WORLD_LIMIT) == -SCREEN_LIMIT);
}

static void
test_center(void)
{
	reset_plane();
	screen_w = 800;
	screen_h = 600;
	plane_set_view(0, 0);
	plane_center(2000, 1000, 100, 50);
	CHECK(view_x == 2000 + 50 - 400);
	CHECK(view_y == 1000 + 25 - 300);
	screen_w = 0;
	screen_h = 0;
}

static void
test_frame_layout(void)
{
	int fw, fh, cx, cy;

	/* nothing but the inner border */
	frame_layout(100, 50, 1, 12, TITLE_TOP, &fw, &fh, &cx, &cy);
	CHECK(fw == 102);
	CHECK(fh == 50 + 2 + 12);
	CHECK(cx == 1);
	CHECK(cy == 13);

	frame_layout(100, 50, 1, 12, TITLE_BOTTOM, &fw, &fh, &cx, &cy);
	CHECK(fw == 102);
	CHECK(fh == 64);
	CHECK(cx == 1);
	CHECK(cy == 1);

	frame_layout(100, 50, 2, 10, TITLE_LEFT, &fw, &fh, &cx, &cy);
	CHECK(fw == 100 + 4 + 10);
	CHECK(fh == 54);
	CHECK(cx == 12);
	CHECK(cy == 2);

	frame_layout(100, 50, 2, 10, TITLE_RIGHT, &fw, &fh, &cx, &cy);
	CHECK(fw == 114);
	CHECK(fh == 54);
	CHECK(cx == 2);
	CHECK(cy == 2);

	/* no decorations at all */
	frame_layout(100, 50, 0, 0, TITLE_TOP, &fw, &fh, &cx, &cy);
	CHECK(fw == 100);
	CHECK(fh == 50);
	CHECK(cx == 0);
	CHECK(cy == 0);
}

static void
test_fullscreen_state(void)
{
	FsState fs;
	Coord x, y;
	int w, h;

	memset(&fs, 0, sizeof fs);
	fs_begin(&fs, 120, 340, 400, 300);
	CHECK(fs.active == 1);
	CHECK(fs_end(&fs, &x, &y, &w, &h) == 1);
	CHECK(x == 120);
	CHECK(y == 340);
	CHECK(w == 400);
	CHECK(h == 300);
	CHECK(fs.active == 0);

	/* a second restore does nothing */
	CHECK(fs_end(&fs, &x, &y, &w, &h) == 0);
	CHECK(x == 120);
}

static Client *
mkclient(Window win, int mapped, int hidden)
{
	Client *c;

	c = xcalloc(1, sizeof *c);
	c->win = win;
	c->frame = win + 1000;
	c->mapped = mapped;
	c->hidden = hidden;
	c->w = 100;
	c->h = 100;
	return c;
}

static void
test_client_list(void)
{
	Client *a, *b, *c, *d, *found;

	clients = NULL;
	a = mkclient(1, 1, 0);		/* oldest */
	client_list_add(a);
	b = mkclient(2, 1, 0);
	client_list_add(b);
	c = mkclient(3, 1, 1);		/* hidden, must be skipped */
	client_list_add(c);

	/* newest first */
	CHECK(clients == c);
	CHECK(client_by_window(2) == b);
	CHECK(client_by_window(99) == NULL);
	CHECK(client_by_frame(1003) == c);

	CHECK(client_selectable(a) == 1);
	CHECK(client_selectable(c) == 0);

	/* cycling skips the hidden window and wraps */
	CHECK(client_cycle(NULL, 1) == b);
	CHECK(client_cycle(b, 1) == a);
	CHECK(client_cycle(a, 1) == b);
	CHECK(client_cycle(b, -1) == a);
	CHECK(client_cycle(a, -1) == b);

	/* removing the heading client (destroyed window) keeps the list sane */
	client_list_remove(c);
	CHECK(clients == b);
	CHECK(client_by_window(3) == NULL);
	CHECK(client_cycle(b, 1) == a);
	CHECK(client_cycle(a, 1) == b);

	client_list_remove(a);
	CHECK(client_cycle(NULL, 1) == b);
	CHECK(client_cycle(b, 1) == b);
	CHECK(client_cycle(b, -1) == b);

	/* a destroyed focused window leaves no dangling candidate */
	client_list_remove(b);
	CHECK(clients == NULL);
	CHECK(client_cycle(NULL, 1) == NULL);
	CHECK(client_by_window(2) == NULL);

	free(a);
	free(b);
	free(c);

	/* serials increase so that creation order is stable */
	d = mkclient(4, 1, 0);
	client_list_add(d);
	found = client_cycle(NULL, 1);
	CHECK(found == d);
	CHECK(d->serial > 0);
	client_list_remove(d);
	free(d);
}

static void
test_frame_offset_math(void)
{
	/* the world position of a frame plus the offsets must land the client
	 * exactly where the user dropped it */
	Client c;
	int fw, fh;

	memset(&c, 0, sizeof c);
	frame_layout(300, 200, 1, 12, TITLE_TOP, &fw, &fh, &c.cx, &c.cy);
	c.fw = fw;
	c.fh = fh;
	c.obw = 1;
	c.wx = 500;
	c.wy = -700;

	/* screen position of the frame's outer corner is wx - view */
	plane_set_view(400, -800);
	CHECK(plane_screen(c.wx, view_x) == 100);
	CHECK(plane_screen(c.wy, view_y) == 100);

	/* the client's screen position adds the inner offset and the border */
	CHECK(plane_screen(c.wx, view_x) + c.obw + c.cx == 101 + 1);
}

int
main(void)
{
	test_translation();
	test_scroll();
	test_view_limits();
	test_center();
	test_frame_layout();
	test_fullscreen_state();
	test_client_list();
	test_frame_offset_math();

	if (failures != 0) {
		fprintf(stderr, "test_geometry: %d of %d checks failed\n",
		    failures, checks);
		return 1;
	}
	printf("test_geometry: %d checks passed\n", checks);
	return 0;
}
