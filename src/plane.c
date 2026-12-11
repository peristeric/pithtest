/*
 * plane.c -- the infinite desktop plane.
 *
 * Windows live at 64 bit world coordinates.  The viewport (view_x, view_y)
 * moves across that plane; a window's screen coordinate is always
 * world - view.  Nothing here calls Xlib, so the arithmetic is exercised
 * directly by tests/test_geometry.c.
 */

#include "pithwm.h"

Coord view_x = 0;
Coord view_y = 0;
int screen_w = 0;
int screen_h = 0;

/* Keep world coordinates inside a range that cannot overflow a Coord. */
static Coord
clamp_world(Coord v)
{
	if (v > WORLD_LIMIT)
		return WORLD_LIMIT;
	if (v < -WORLD_LIMIT)
		return -WORLD_LIMIT;
	return v;
}

void
plane_set_view(Coord x, Coord y)
{
	view_x = clamp_world(x);
	view_y = clamp_world(y);
}

/*
 * Move the viewport.  "scroll left" shows what is to the left, so the
 * viewport decreases; the windows on screen consequently move right.
 */
void
plane_scroll(int dir, long amount)
{
	Coord step;

	if (amount < 0)
		amount = 0;
	if (amount == 0)
		amount = (cfg.scroll_step > 0) ? cfg.scroll_step : 64;
	step = (Coord)amount;

	switch (dir) {
	case DIR_LEFT:
		plane_set_view(view_x - step, view_y);
		break;
	case DIR_RIGHT:
		plane_set_view(view_x + step, view_y);
		break;
	case DIR_UP:
		plane_set_view(view_x, view_y - step);
		break;
	case DIR_DOWN:
		plane_set_view(view_x, view_y + step);
		break;
	default:
		break;
	}
}

/* Put the centre of the rectangle (wx, wy, w, h) in the middle of the screen. */
void
plane_center(Coord wx, Coord wy, int w, int h)
{
	Coord x, y;

	x = wx + (Coord)(w / 2) - (Coord)(screen_w / 2);
	y = wy + (Coord)(h / 2) - (Coord)(screen_h / 2);
	plane_set_view(x, y);
}

/*
 * World coordinate -> screen coordinate.  X11 positions are 16 bit, so the
 * difference is clamped.  Callers hide windows that fall outside the clamp
 * range instead of drawing them at the wrong place.
 */
int
plane_screen(Coord world, Coord view)
{
	Coord d;

	d = world - view;
	if (d > SCREEN_LIMIT)
		return SCREEN_LIMIT;
	if (d < -SCREEN_LIMIT)
		return -SCREEN_LIMIT;
	return (int)d;
}

Coord
plane_from_screen(int screen)
{
	return view_x + (Coord)screen;	/* caller picks the axis */
}

/*
 * Frame layout.  The client is placed inside a frame that holds the inner
 * border and, unless it sits on an edge, the title bar.  All sizes exclude
 * the outer X11 border, which is added by decor.c.
 */
void
frame_layout(int w, int h, int ibw, int th, int tpos,
    int *fw, int *fh, int *cx, int *cy)
{
	int side_title, top_title;

	if (ibw < 0)
		ibw = 0;
	if (th < 0)
		th = 0;

	side_title = (tpos == TITLE_LEFT || tpos == TITLE_RIGHT) ? th : 0;
	top_title = (tpos == TITLE_TOP || tpos == TITLE_BOTTOM) ? th : 0;

	*fw = w + 2 * ibw + side_title;
	*fh = h + 2 * ibw + top_title;
	*cx = ibw + (tpos == TITLE_LEFT ? th : 0);
	*cy = ibw + (tpos == TITLE_TOP ? th : 0);
}
