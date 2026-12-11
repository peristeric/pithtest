/*
 * decor.c -- window frames, borders and titles.
 *
 * Decorations are plain rectangles drawn with Xlib.  When libpng is
 * available a theme directory can replace them with tiled PNG images; the
 * frame geometry always comes from decor_layout() so that the rest of the
 * window manager does not need to know which style is in use.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

static GC gc;
static XFontStruct *font;
static int font_ascent, font_descent;

static unsigned long col_active_outer;
static unsigned long col_active_inner;
static unsigned long col_inactive_outer;
static unsigned long col_inactive_inner;
static unsigned long col_title_active;
static unsigned long col_title_inactive;
static unsigned long col_selection;

/* ------------------------------------------------------------------- colours */

static unsigned long
parse_colour(const char *name, unsigned long fallback)
{
	XColor colour;

	if (name == NULL || *name == '\0')
		return fallback;
	if (!XParseColor(dpy, DefaultColormap(dpy, screen_num), name,
		&colour)) {
		pith_warn("colour '%s' is not valid; using a default", name);
		return fallback;
	}
	if (!XAllocColor(dpy, DefaultColormap(dpy, screen_num), &colour)) {
		pith_warn("colour '%s' cannot be allocated; using a default",
		    name);
		return fallback;
	}
	return colour.pixel;
}

static void
load_colours(void)
{
	unsigned long black = BlackPixel(dpy, screen_num);
	unsigned long white = WhitePixel(dpy, screen_num);

	col_active_outer = parse_colour(cfg.active_outer, white);
	col_active_inner = parse_colour(cfg.active_inner, black);
	col_inactive_outer = parse_colour(cfg.inactive_outer, white);
	col_inactive_inner = parse_colour(cfg.inactive_inner, black);
	col_title_active = parse_colour(cfg.title_active, white);
	col_title_inactive = parse_colour(cfg.title_inactive, white);
	col_selection = parse_colour(cfg.selection_colour, white);

	XSetWindowBackground(dpy, root, black);
	XClearWindow(dpy, root);
}

/* --------------------------------------------------------------- PNG themes */

#ifdef HAVE_PNG

#include <png.h>

enum { P_TL, P_T, P_TR, P_L, P_R, P_BL, P_B, P_BR, P_COUNT };

typedef struct Part {
	Pixmap pixmap;
	int w, h;
	int present;
} Part;

typedef struct Theme {
	int loaded;
	int top, left, right, bottom;
	int title_h;
	Part active[P_COUNT];
	Part inactive[P_COUNT];
} Theme;

static Theme theme;

static const char *const part_names[P_COUNT] = {
	"top_left.png", "top.png", "top_right.png", "left.png",
	"right.png", "bottom_left.png", "bottom.png", "bottom_right.png"
};

/* Load a PNG file into a pixmap of the default visual's depth. */
static int
load_png(const char *path, Part *out)
{
	png_image image;
	unsigned char *rgba;
	int x, y;
	XImage *xi;
	char *data;
	Visual *vis = DefaultVisual(dpy, screen_num);
	int depth = DefaultDepth(dpy, screen_num);

	memset(&image, 0, sizeof image);
	image.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_file(&image, path))
		return -1;
	image.format = PNG_FORMAT_RGBA;
	rgba = xmalloc(PNG_IMAGE_SIZE(image));
	if (!png_image_finish_read(&image, NULL, rgba, 0, NULL)) {
		free(rgba);
		png_image_free(&image);
		return -1;
	}

	data = xcalloc((size_t)image.width * (size_t)image.height, 4);
	xi = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, data,
	    (unsigned)image.width, (unsigned)image.height, 32, 0);
	if (xi == NULL) {
		free(rgba);
		free(data);
		png_image_free(&image);
		return -1;
	}
	for (y = 0; y < (int)image.height; y++) {
		for (x = 0; x < (int)image.width; x++) {
			const unsigned char *p =
			    rgba + ((size_t)y * image.width + x) * 4;
			unsigned long r = p[0], g = p[1], b = p[2];
			unsigned long px;

			px = ((r * vis->red_mask / 255) << 16) & vis->red_mask;
			px |= ((g * vis->green_mask / 255) << 8) &
			    vis->green_mask;
			px |= (b * vis->blue_mask / 255) & vis->blue_mask;
			XPutPixel(xi, x, y, px);
		}
	}
	out->pixmap = XCreatePixmap(dpy, root, (unsigned)image.width,
	    (unsigned)image.height, (unsigned)depth);
	XPutImage(dpy, out->pixmap, gc, xi, 0, 0, 0, 0,
	    (unsigned)image.width, (unsigned)image.height);
	out->w = (int)image.width;
	out->h = (int)image.height;
	out->present = 1;

	XDestroyImage(xi);		/* frees "data" too */
	free(rgba);
	png_image_free(&image);
	return 0;
}

static void
theme_free(void)
{
	int i;

	for (i = 0; i < P_COUNT; i++) {
		if (theme.active[i].present && theme.active[i].pixmap != None)
			XFreePixmap(dpy, theme.active[i].pixmap);
		if (theme.inactive[i].present &&
		    theme.inactive[i].pixmap != None)
			XFreePixmap(dpy, theme.inactive[i].pixmap);
	}
	memset(&theme, 0, sizeof theme);
}

static void
theme_read_info(const char *path)
{
	FILE *fp;
	char line[512];

	fp = fopen(path, "r");
	if (fp == NULL)
		return;
	while (fgets(line, sizeof line, fp) != NULL) {
		char *eq, *key, *val, *p;
		long v;

		p = strchr(line, '\n');
		if (p != NULL)
			*p = '\0';
		eq = strchr(line, '=');
		if (eq == NULL)
			continue;
		*eq = '\0';
		key = line;
		val = eq + 1;
		while (*key == ' ' || *key == '\t')
			key++;
		while (*val == ' ' || *val == '\t')
			val++;
		p = key + strlen(key);
		while (p > key && (p[-1] == ' ' || p[-1] == '\t'))
			*--p = '\0';
		p = val + strlen(val);
		while (p > val && (p[-1] == ' ' || p[-1] == '\t'))
			*--p = '\0';
		if (*val == '"' && p > val + 1 && p[-1] == '"') {
			val++;
			p[-1] = '\0';
		}
		if (!strcmp(key, "top") || !strcmp(key, "left") ||
		    !strcmp(key, "right") || !strcmp(key, "bottom")) {
			v = strtol(val, &p, 10);
			if (p == val || v < 0 || v > 256)
				continue;
			if (!strcmp(key, "top"))
				theme.top = (int)v;
			else if (!strcmp(key, "left"))
				theme.left = (int)v;
			else if (!strcmp(key, "right"))
				theme.right = (int)v;
			else
				theme.bottom = (int)v;
		}
	}
	fclose(fp);
}

int
decor_theme_load(const char *path)
{
	static const char *const sides[2] = { "active", "inactive" };
	char file[4096];
	int s, i, ok = 0;

	theme_free();
	if (path == NULL || *path == '\0')
		return -1;

	theme.title_h = 0;
	for (s = 0; s < 2; s++) {
		for (i = 0; i < P_COUNT; i++) {
			Part *part = s == 0 ? &theme.active[i] :
			    &theme.inactive[i];

			snprintf(file, sizeof file, "%s/%s/%s", path,
			    sides[s], part_names[i]);
			if (load_png(file, part) == 0)
				ok = 1;
		}
	}
	if (!ok) {
		pith_warn("%s: no usable theme images; using simple "
		    "decorations", path);
		theme_free();
		return -1;
	}
	snprintf(file, sizeof file, "%s/info", path);
	theme_read_info(file);
	theme.loaded = 1;
	return 0;
}

/* Tile a part along the given rectangle. */
static void
paint_part(Window win, const Part *part, int x, int y, int w, int h)
{
	int tw, th, yy, xx;

	if (!part->present || part->w <= 0 || part->h <= 0 || w <= 0 || h <= 0)
		return;
	tw = part->w;
	th = part->h;
	for (yy = 0; yy < h; yy += th) {
		int rh = h - yy < th ? h - yy : th;

		for (xx = 0; xx < w; xx += tw) {
			int rw = w - xx < tw ? w - xx : tw;

			XCopyArea(dpy, part->pixmap, win, gc, 0, 0,
			    (unsigned)rw, (unsigned)rh, x + xx, y + yy);
		}
	}
}

static void
paint_theme_frame(Client *c)
{
	const Part *parts = (focused == c || c->fs.active) ?
	    theme.active : theme.inactive;
	int fw = c->fw, fh = c->fh;
	int t = theme.top, l = theme.left, r = theme.right, b = theme.bottom;

	if (fw <= 2 * l + 2 * r || fh <= 2 * t + 2 * b)
		return;

	paint_part(c->frame, &parts[P_TL], 0, 0, l, t);
	paint_part(c->frame, &parts[P_T], l, 0, fw - l - r, t);
	paint_part(c->frame, &parts[P_TR], fw - r, 0, r, t);
	paint_part(c->frame, &parts[P_L], 0, t, l, fh - t - b);
	paint_part(c->frame, &parts[P_R], fw - r, t, r, fh - t - b);
	paint_part(c->frame, &parts[P_BL], 0, fh - b, l, b);
	paint_part(c->frame, &parts[P_B], l, fh - b, fw - l - r, b);
	paint_part(c->frame, &parts[P_BR], fw - r, fh - b, r, b);
}

#else /* !HAVE_PNG */

int
decor_theme_load(const char *path)
{
	if (path != NULL)
		pith_warn("PNG themes are not available in this build; "
		    "using simple decorations");
	return -1;
}

#endif /* HAVE_PNG */

/* --------------------------------------------------------------------- setup */

unsigned long
decor_selection_pixel(void)
{
	return col_selection;
}

int
decor_init(void)
{
	gc = XCreateGC(dpy, root, 0, NULL);
	if (gc == NULL) {
		pith_warn("cannot create a graphics context");
		return -1;
	}
	font = XLoadQueryFont(dpy, cfg.font != NULL ? cfg.font : "fixed");
	if (font == NULL)
		font = XLoadQueryFont(dpy, "fixed");
	if (font != NULL) {
		XSetFont(dpy, gc, font->fid);
		font_ascent = font->ascent;
		font_descent = font->descent;
	} else {
		pith_warn("no usable font; titles will not be drawn");
		font_ascent = font_descent = 0;
	}
	load_colours();
#ifdef HAVE_PNG
	if (cfg.theme_path != NULL)
		decor_theme_load(cfg.theme_path);
#endif
	return 0;
}

void
decor_finish(void)
{
#ifdef HAVE_PNG
	theme_free();
#endif
	if (font != NULL) {
		XFreeFont(dpy, font);
		font = NULL;
	}
	if (gc != NULL) {
		XFreeGC(dpy, gc);
		gc = NULL;
	}
}

/* Re-read colours (after a reload) and repaint every window. */
void
decor_reload(void);

/* -------------------------------------------------------------------- layout */

void
decor_layout(Client *c)
{
	int ibw = 0, obw = 0, th = 0, tpos = TITLE_TOP;

	if (c->fullscreen) {
		ibw = obw = th = 0;
	} else if (cfg.decorations) {
		ibw = cfg.inner_border_width;
		obw = cfg.outer_border_width;
		if (cfg.title && font != NULL) {
			th = cfg.title_height;
			tpos = cfg.title_position;
		}
	}
	c->ibw = ibw;
	c->obw = obw;
	c->th = th;
	c->tpos = tpos;
	frame_layout(c->w, c->h, ibw, th, tpos, &c->fw, &c->fh, &c->cx, &c->cy);
}

static unsigned long
frame_background(const Client *c)
{
	int active = (focused == c);

	if (!cfg.decorations || c->ibw == 0)
		return active ? col_active_outer : col_inactive_outer;
	return active ? col_active_inner : col_inactive_inner;
}

static unsigned long
frame_border(const Client *c)
{
	return (focused == c) ? col_active_outer : col_inactive_outer;
}

void
decor_setup_frame(Client *c)
{
	XSetWindowAttributes attr;
	unsigned long mask;

	attr.background_pixel = frame_background(c);
	attr.border_pixel = frame_border(c);
	attr.event_mask = SubstructureRedirectMask | SubstructureNotifyMask |
	    ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
	    ExposureMask | EnterWindowMask;
	mask = CWBackPixel | CWBorderPixel | CWEventMask;

	c->frame = XCreateWindow(dpy, root, 0, 0, (unsigned)c->fw,
	    (unsigned)c->fh, (unsigned)c->obw, CopyFromParent, InputOutput,
	    CopyFromParent, mask, &attr);
}

/* ---------------------------------------------------------------- title text */

static int
title_area(const Client *c, int *x, int *y, int *w, int *h)
{
	if (c->th <= 0)
		return 0;
	switch (c->tpos) {
	case TITLE_BOTTOM:
		*x = 0;
		*y = c->fh - c->th;
		*w = c->fw;
		*h = c->th;
		return 1;
	case TITLE_LEFT:
		*x = 0;
		*y = 0;
		*w = c->th;
		*h = c->fh;
		return 1;
	case TITLE_RIGHT:
		*x = c->fw - c->th;
		*y = 0;
		*w = c->th;
		*h = c->fh;
		return 1;
	default:
		*x = 0;
		*y = 0;
		*w = c->fw;
		*h = c->th;
		return 1;
	}
}

static void
draw_title(Client *c)
{
	int x, y, w, h, pad, len, i;
	int vertical;
	unsigned long colour;

	if (font == NULL || c->title[0] == '\0')
		return;
	if (!title_area(c, &x, &y, &w, &h))
		return;

	pad = cfg.title_padding;
	if (pad < 0)
		pad = 0;
	vertical = (c->tpos == TITLE_LEFT || c->tpos == TITLE_RIGHT);
	colour = (focused == c) ? col_title_active : col_title_inactive;
	XSetForeground(dpy, gc, colour);

	len = (int)strlen(c->title);
	if (vertical) {
		/* Xlib cannot rotate text: stack the characters instead */
		int lineh = font_ascent + font_descent;

		if (lineh <= 0)
			return;
		for (i = 0; i < len; i++) {
			char ch = c->title[i];
			int cw = XTextWidth(font, &ch, 1);
			int cx = x + (w - cw) / 2;
			int cy = y + pad + i * lineh + font_ascent;

			if (cy > y + h - font_descent)
				break;
			if (ch == ' ')
				continue;
			XDrawString(dpy, c->frame, gc, cx, cy, &ch, 1);
		}
		return;
	}

	while (len > 0 && XTextWidth(font, c->title, len) > w - 2 * pad)
		len--;
	if (len <= 0)
		return;

	{
		int tw = XTextWidth(font, c->title, len);
		int tx;

		switch (cfg.title_align) {
		case ALIGN_CENTER:
			tx = x + (w - tw) / 2;
			break;
		case ALIGN_END:
			tx = x + w - pad - tw;
			break;
		default:
			tx = x + pad;
			break;
		}
		if (tx < x + 1)
			tx = x + 1;
		XDrawString(dpy, c->frame, gc, tx,
		    y + (h - (font_ascent + font_descent)) / 2 + font_ascent,
		    c->title, len);
	}
}

/* --------------------------------------------------------------------- paint */

void
decor_paint(Client *c)
{
	if (c->frame == None)
		return;

	XSetWindowBackground(dpy, c->frame, frame_background(c));
	XSetWindowBorder(dpy, c->frame, frame_border(c));
	XClearWindow(dpy, c->frame);

#ifdef HAVE_PNG
	if (theme.loaded) {
		paint_theme_frame(c);
		return;
	}
#endif
	draw_title(c);
}

void
decor_paint_all(void)
{
	Client *c;

	for (c = clients; c != NULL; c = c->next)
		decor_paint(c);
}

/* Reload colours and optional theme after a configuration change. */
void
decor_reload(void)
{
	load_colours();
#ifdef HAVE_PNG
	theme_free();
	if (cfg.theme_path != NULL)
		decor_theme_load(cfg.theme_path);
#endif
	if (cfg.font != NULL) {
		XFontStruct *f = XLoadQueryFont(dpy, cfg.font);

		if (f == NULL)
			f = XLoadQueryFont(dpy, "fixed");
		if (f != NULL) {
			if (font != NULL)
				XFreeFont(dpy, font);
			font = f;
			XSetFont(dpy, gc, font->fid);
			font_ascent = font->ascent;
			font_descent = font->descent;
		}
	}
	decor_paint_all();
}
