/*
 * config.c -- configuration defaults, the text parser and the action parser.
 *
 * This file deliberately contains no Xlib calls: every value is kept as text
 * or a number and resolved later by decor.c / wm.c.  That keeps the parser
 * unit-testable (tests/test_config.c) and makes reload validation cheap.
 */

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

/* The one and only configuration. */
Config cfg;

#define LINE_LEN 4096

static const char *cur_path = "(defaults)";
static int cur_line;

static void
report(const char *fmt, ...)
{
	va_list ap;

	fprintf(stderr, PITHWM_EXE ": %s:%d: ", cur_path, cur_line);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* ------------------------------------------------------------------ commands */

/* Copy words into a NULL terminated argv array. */
static int
parse_words(char **words, int nwords, char *argv[], int *argc)
{
	int i;

	if (nwords < 1) {
		report("empty command");
		return -1;
	}
	if (nwords > MAX_ARGS - 1) {
		report("command has too many words (maximum %d)", MAX_ARGS - 1);
		return -1;
	}
	for (i = 0; i < nwords; i++)
		argv[i] = xstrdup(words[i]);
	argv[nwords] = NULL;
	*argc = nwords;
	return 0;
}

int
command_parse(char **words, int nwords, Command *out)
{
	memset(out, 0, sizeof *out);
	return parse_words(words, nwords, out->argv, &out->argc);
}

void
command_free(Command *c)
{
	int i;

	for (i = 0; i < c->argc; i++) {
		free(c->argv[i]);
		c->argv[i] = NULL;
	}
	c->argc = 0;
}

void
command_copy(Command *dst, const Command *src)
{
	int i;

	memset(dst, 0, sizeof *dst);
	for (i = 0; i < src->argc; i++)
		dst->argv[i] = xstrdup(src->argv[i]);
	dst->argv[src->argc] = NULL;
	dst->argc = src->argc;
}

/* ------------------------------------------------------------------- actions */

static const struct {
	const char *name;
	ActionType type;
} action_names[] = {
	{ "none",       ACT_NONE },   /* unbind a binding or chord */
	{ "move",       ACT_MOVE },
	{ "resize",     ACT_RESIZE },
	{ "scroll",     ACT_SCROLL },
	{ "kbscroll",   ACT_KBSCROLL },
	{ "nudge",      ACT_NUDGE },
	{ "grow",       ACT_GROW },
	{ "next",       ACT_NEXT },
	{ "prev",       ACT_PREV },
	{ "jump",       ACT_JUMP },
	{ "center",     ACT_CENTER },
	{ "fullscreen", ACT_FULLSCREEN },
	{ "killwsel",   ACT_KILLWSEL },
	{ "fastkill",   ACT_FASTKILL },
	{ "term",       ACT_TERM },
	{ "spawn",      ACT_SPAWN },
	{ "reload",     ACT_RELOAD },
	{ "quit",       ACT_QUIT },
};

const char *
action_name(ActionType t)
{
	size_t i;

	for (i = 0; i < sizeof action_names / sizeof action_names[0]; i++)
		if (action_names[i].type == t)
			return action_names[i].name;
	return "none";
}

static int
parse_direction(const char *s, int *dir)
{
	if (!strcmp(s, "left") || !strcmp(s, "l")) {
		*dir = DIR_LEFT;
	} else if (!strcmp(s, "right") || !strcmp(s, "r")) {
		*dir = DIR_RIGHT;
	} else if (!strcmp(s, "up") || !strcmp(s, "u")) {
		*dir = DIR_UP;
	} else if (!strcmp(s, "down") || !strcmp(s, "d")) {
		*dir = DIR_DOWN;
	} else {
		report("expected left, right, up or down, got '%s'", s);
		return -1;
	}
	return 0;
}

static int
parse_amount(const char *s, long *out)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(s, &end, 10);
	if (errno != 0 || end == s || *end != '\0') {
		report("expected a number, got '%s'", s);
		return -1;
	}
	if (v < 0 || v > 100000) {
		report("amount %ld is out of range (0..100000)", v);
		return -1;
	}
	*out = v;
	return 0;
}

/*
 * Parse one action.  A word that is not an action name is treated as a
 * command, exactly like "spawn command ...".
 */
int
action_parse(char **words, int nwords, Action *out)
{
	size_t i;
	ActionType type = ACT_NONE;
	int found = 0;

	memset(out, 0, sizeof *out);
	out->dir = -1;
	out->amount = -1;

	if (nwords < 1) {
		report("missing action");
		return -1;
	}
	for (i = 0; i < sizeof action_names / sizeof action_names[0]; i++) {
		if (!strcmp(words[0], action_names[i].name)) {
			type = action_names[i].type;
			found = 1;
			break;
		}
	}

	if (!found) {
		/* implicit spawn: any word that is not an action is a command */
		out->type = ACT_SPAWN;
		return parse_words(words, nwords, out->argv, &out->argc);
	}

	out->type = type;

	switch (type) {
	case ACT_SPAWN:
		if (nwords == 1) {
			/* "spawn" alone launches the configured terminal */
			return 0;
		}
		return parse_words(words + 1, nwords - 1, out->argv,
		    &out->argc);
	case ACT_KBSCROLL:
	case ACT_NUDGE:
	case ACT_GROW:
		if (nwords < 2) {
			report("%s needs a direction", words[0]);
			return -1;
		}
		if (parse_direction(words[1], &out->dir) != 0)
			goto bad;
		if (nwords >= 3 && parse_amount(words[2], &out->amount) != 0)
			goto bad;
		if (nwords > 3) {
			report("%s takes at most one amount", words[0]);
			goto bad;
		}
		return 0;
	default:
		if (nwords > 1) {
			report("%s takes no arguments", words[0]);
			goto bad;
		}
		return 0;
	}

bad:
	out->type = ACT_NONE;
	return -1;
}

void
action_free(Action *a)
{
	int i;

	for (i = 0; i < a->argc; i++) {
		free(a->argv[i]);
		a->argv[i] = NULL;
	}
	a->argc = 0;
	a->type = ACT_NONE;
}

void
action_copy(Action *dst, const Action *src)
{
	int i;

	memset(dst, 0, sizeof *dst);
	dst->type = src->type;
	dst->dir = src->dir;
	dst->amount = src->amount;
	for (i = 0; i < src->argc; i++)
		dst->argv[i] = xstrdup(src->argv[i]);
	dst->argv[src->argc] = NULL;
	dst->argc = src->argc;
}

/* Pixels to use when the configuration does not name a number. */
long
action_amount(const Action *a)
{
	if (a->amount >= 0)
		return a->amount;
	if (a->type == ACT_KBSCROLL)
		return cfg.scroll_step > 0 ? cfg.scroll_step : 64;
	return 32;
}

/* ------------------------------------------------------------------- values */

static void
set_string(char **slot, const char *v)
{
	free(*slot);
	*slot = xstrdup(v);
}

static int
want_bool(const char *key, const char *v, int *out)
{
	if (!strcmp(v, "enabled") || !strcmp(v, "on") ||
	    !strcmp(v, "true") || !strcmp(v, "yes")) {
		*out = 1;
		return 0;
	}
	if (!strcmp(v, "disabled") || !strcmp(v, "off") ||
	    !strcmp(v, "false") || !strcmp(v, "no")) {
		*out = 0;
		return 0;
	}
	report("%s: expected enabled or disabled, got '%s'", key, v);
	return -1;
}

static int
want_long(const char *key, const char *v, long lo, long hi, long *out)
{
	char *end;
	long n;

	errno = 0;
	n = strtol(v, &end, 10);
	if (errno != 0 || end == v || *end != '\0') {
		report("%s: expected a number, got '%s'", key, v);
		return -1;
	}
	if (n < lo || n > hi) {
		report("%s: %ld is out of range (%ld..%ld)", key, n, lo, hi);
		return -1;
	}
	*out = n;
	return 0;
}

static int
hex_digit(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
	    (c >= 'A' && c <= 'F');
}

static int
want_colour(const char *key, char **slot, const char *v)
{
	size_t len, i;

	if (v[0] == '#') {
		len = strlen(v + 1);
		if (len != 3 && len != 6 && len != 9 && len != 12) {
			report("%s: '%s' is not a hexadecimal colour", key, v);
			return -1;
		}
		for (i = 1; v[i] != '\0'; i++) {
			if (!hex_digit(v[i])) {
				report("%s: '%s' is not a hexadecimal colour",
				    key, v);
				return -1;
			}
		}
	}
	set_string(slot, v);
	return 0;
}

static int
want_title_position(const char *v, int *out)
{
	if (!strcmp(v, "top")) {
		*out = TITLE_TOP;
	} else if (!strcmp(v, "bottom")) {
		*out = TITLE_BOTTOM;
	} else if (!strcmp(v, "left")) {
		*out = TITLE_LEFT;
	} else if (!strcmp(v, "right")) {
		*out = TITLE_RIGHT;
	} else {
		report("title_position: expected top, bottom, left or right, "
		    "got '%s'", v);
		return -1;
	}
	return 0;
}

static int
want_title_align(const char *v, int *out)
{
	if (!strcmp(v, "start") || !strcmp(v, "left")) {
		*out = ALIGN_START;
	} else if (!strcmp(v, "center") || !strcmp(v, "centre")) {
		*out = ALIGN_CENTER;
	} else if (!strcmp(v, "end") || !strcmp(v, "right")) {
		*out = ALIGN_END;
	} else {
		report("title_align: expected start, center or end, got '%s'",
		    v);
		return -1;
	}
	return 0;
}

/* ------------------------------------------------------------- modifiers/keys */

static int
parse_mods(const char *s, unsigned int *mods)
{
	char buf[128];
	char *tok, *next, *p;
	unsigned int m = 0;

	if (!strcmp(s, "any")) {
		*mods = BIND_ANY_MODS;
		return 0;
	}
	if (!strcmp(s, "none") || !strcmp(s, "")) {
		*mods = 0;
		return 0;
	}
	if (strlen(s) >= sizeof buf) {
		report("modifier list is too long");
		return -1;
	}
	strcpy(buf, s);
	for (p = buf; p != NULL && *p != '\0'; p = next) {
		next = strchr(p, '+');
		if (next != NULL)
			*next++ = '\0';
		tok = p;
		if (!strcmp(tok, "super") || !strcmp(tok, "mod4"))
			m |= Mod4Mask;
		else if (!strcmp(tok, "shift"))
			m |= ShiftMask;
		else if (!strcmp(tok, "alt") || !strcmp(tok, "mod1"))
			m |= Mod1Mask;
		else if (!strcmp(tok, "ctrl") || !strcmp(tok, "control"))
			m |= ControlMask;
		else {
			report("unknown modifier '%s'", tok);
			return -1;
		}
	}
	*mods = m;
	return 0;
}

/* "m1".."m5" are mouse buttons, anything else is a keysym name. */
static int
parse_key(const char *s, int *button, char *key, size_t keysz)
{
	if (s[0] == 'm' && s[1] >= '1' && s[1] <= '5' && s[2] == '\0') {
		*button = s[1] - '0';
		key[0] = '\0';
		return 0;
	}
	if (strlen(s) >= keysz) {
		report("key name '%s' is too long", s);
		return -1;
	}
	*button = 0;
	strcpy(key, s);
	return 0;
}

/* ---------------------------------------------------------------- tokenizer */

/*
 * Split one line into words.  Handles whitespace, single and double quotes and
 * backslash escapes.  A '#' at the very start of the line is a comment; a '#'
 * inside a word is kept, so colour values like #eeeeee work.
 */
static int
tokenize(const char *src, char *buf, size_t bufsz, char **argv, int maxargs)
{
	size_t di = 0;
	int argc = 0;
	const char *p = src;

	while (*p != '\0') {
		while (*p != '\0' && isspace((unsigned char)*p))
			p++;
		if (*p == '\0')
			break;
		if (argc >= maxargs) {
			report("too many words on one line (maximum %d)",
			    maxargs);
			return -1;
		}
		argv[argc++] = &buf[di];
		while (*p != '\0' && !isspace((unsigned char)*p)) {
			if (*p == '"' || *p == '\'') {
				char quote = *p++;

				while (*p != '\0' && *p != quote) {
					/* inside a quoted word only \" and \\ are
					 * escapes; other backslashes stay literal */
					if (*p == '\\' && quote == '"' &&
					    (p[1] == '"' || p[1] == '\\' || p[1] == '\''))
						p++;
					if (di + 1 >= bufsz) {
						report("line is too long");
						return -1;
					}
					buf[di++] = *p++;
				}
				if (*p != quote) {
					report("unterminated quote");
					return -1;
				}
				p++;
			} else if (*p == '\\' && p[1] != '\0') {
				p++;
				if (di + 1 >= bufsz) {
					report("line is too long");
					return -1;
				}
				buf[di++] = *p++;
			} else {
				if (di + 1 >= bufsz) {
					report("line is too long");
					return -1;
				}
				buf[di++] = *p++;
			}
		}
		buf[di++] = '\0';
	}
	return argc;
}

/* ------------------------------------------------------------------- parsing */

static int
parse_bind(Config *c, char **w, int n)
{
	Binding *b;
	Action action;
	unsigned int mods;
	int button, i, existing = -1;
	char key[32];

	if (n < 4) {
		report("bind needs: bind modifiers key action [arguments]");
		return -1;
	}
	if (parse_mods(w[1], &mods) != 0)
		return -1;
	if (parse_key(w[2], &button, key, sizeof key) != 0)
		return -1;
	if (button != 0 && mods == 0) {
		report("mouse binding '%s' needs a modifier", w[2]);
		return -1;
	}
	if (action_parse(w + 3, n - 3, &action) != 0)
		return -1;

	/* a later line replaces an earlier or built-in binding */
	for (i = 0; i < c->nbindings; i++) {
		Binding *o = &c->bindings[i];

		if (o->mods == mods && o->button == button &&
		    !strcmp(o->key, key)) {
			existing = i;
			break;
		}
	}
	if (existing >= 0) {
		action_free(&c->bindings[existing].action);
		if (action.type == ACT_NONE) {
			memmove(&c->bindings[existing],
			    &c->bindings[existing + 1],
			    (size_t)(c->nbindings - existing - 1) *
			    sizeof c->bindings[0]);
			c->nbindings--;
			action_free(&action);
		} else {
			c->bindings[existing].action = action;
		}
		return 0;
	}
	if (action.type == ACT_NONE) {
		action_free(&action);
		return 0;
	}
	if (c->nbindings >= MAX_BINDINGS) {
		report("too many bindings (maximum %d)", MAX_BINDINGS);
		action_free(&action);
		return -1;
	}

	b = &c->bindings[c->nbindings];
	memset(b, 0, sizeof *b);
	b->mods = mods;
	b->button = button;
	strcpy(b->key, key);
	b->action = action;
	c->nbindings++;
	return 0;
}

static int
parse_chord(Config *c, char **w, int n)
{
	Chord *ch;
	Action action;
	int first, second, i, existing = -1;
	long a, b;

	if (n < 4) {
		report("chord needs: chord first second action [arguments]");
		return -1;
	}
	if (want_long("chord", w[1], 1, 5, &a) != 0 ||
	    want_long("chord", w[2], 1, 5, &b) != 0)
		return -1;
	first = (int)a;
	second = (int)b;
	if (first == second) {
		report("a chord needs two different buttons (%d %d)",
		    first, second);
		return -1;
	}
	if (action_parse(w + 3, n - 3, &action) != 0)
		return -1;

	/* a later line replaces an earlier or built-in chord */
	for (i = 0; i < c->nchords; i++) {
		if (c->chords[i].first == first &&
		    c->chords[i].second == second) {
			existing = i;
			break;
		}
	}
	if (existing >= 0) {
		action_free(&c->chords[existing].action);
		if (action.type == ACT_NONE) {
			memmove(&c->chords[existing],
			    &c->chords[existing + 1],
			    (size_t)(c->nchords - existing - 1) *
			    sizeof c->chords[0]);
			c->nchords--;
			action_free(&action);
		} else {
			c->chords[existing].action = action;
		}
		return 0;
	}
	if (action.type == ACT_NONE) {
		action_free(&action);
		return 0;
	}
	if (c->nchords >= MAX_CHORDS) {
		report("too many chords (maximum %d)", MAX_CHORDS);
		action_free(&action);
		return -1;
	}

	ch = &c->chords[c->nchords];
	memset(ch, 0, sizeof *ch);
	ch->first = first;
	ch->second = second;
	ch->action = action;
	c->nchords++;
	return 0;
}

static int
parse_autostart(Config *c, char **w, int n)
{
	Command *cmd;

	if (n < 2) {
		report("autostart needs a command");
		return -1;
	}
	if (c->ncommands >= MAX_COMMANDS) {
		report("too many autostart commands (maximum %d)", MAX_COMMANDS);
		return -1;
	}
	cmd = &c->commands[c->ncommands];
	if (command_parse(w + 1, n - 1, cmd) != 0)
		return -1;
	c->ncommands++;
	return 0;
}

static int
parse_line(Config *c, char **w, int n)
{
	long v;

	if (n < 1)
		return 0;

	if (!strcmp(w[0], "bind"))
		return parse_bind(c, w, n);
	if (!strcmp(w[0], "chord"))
		return parse_chord(c, w, n);
	if (!strcmp(w[0], "autostart"))
		return parse_autostart(c, w, n);

	if (!strcmp(w[0], "terminal")) {
		if (n < 2) {
			report("terminal needs a command");
			return -1;
		}
		command_free(&c->terminal);
		return command_parse(w + 1, n - 1, &c->terminal);
	}
	if (!strcmp(w[0], "font")) {
		if (n != 2) {
			report("font needs one font name");
			return -1;
		}
		set_string(&c->font, w[1]);
		return 0;
	}
	if (!strcmp(w[0], "theme")) {
		if (n != 2) {
			report("theme needs a directory, or 'none'");
			return -1;
		}
		if (!strcmp(w[1], "none")) {
			free(c->theme_path);
			c->theme_path = NULL;
		} else {
			set_string(&c->theme_path, w[1]);
		}
		return 0;
	}

	if (n < 2) {
		report("%s needs a value", w[0]);
		return -1;
	}

	if (!strcmp(w[0], "decorations"))
		return want_bool(w[0], w[1], &c->decorations);
	if (!strcmp(w[0], "title"))
		return want_bool(w[0], w[1], &c->title);
	if (!strcmp(w[0], "title_position"))
		return want_title_position(w[1], &c->title_position);
	if (!strcmp(w[0], "title_align"))
		return want_title_align(w[1], &c->title_align);
	if (!strcmp(w[0], "title_height")) {
		if (want_long(w[0], w[1], 0, 200, &v) != 0)
			return -1;
		c->title_height = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "title_padding")) {
		if (want_long(w[0], w[1], 0, 200, &v) != 0)
			return -1;
		c->title_padding = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "outer_border_width")) {
		if (want_long(w[0], w[1], 0, 32, &v) != 0)
			return -1;
		c->outer_border_width = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "inner_border_width")) {
		if (want_long(w[0], w[1], 0, 64, &v) != 0)
			return -1;
		c->inner_border_width = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "active_outer"))
		return want_colour(w[0], &c->active_outer, w[1]);
	if (!strcmp(w[0], "active_inner"))
		return want_colour(w[0], &c->active_inner, w[1]);
	if (!strcmp(w[0], "inactive_outer"))
		return want_colour(w[0], &c->inactive_outer, w[1]);
	if (!strcmp(w[0], "inactive_inner"))
		return want_colour(w[0], &c->inactive_inner, w[1]);
	if (!strcmp(w[0], "title_active"))
		return want_colour(w[0], &c->title_active, w[1]);
	if (!strcmp(w[0], "title_inactive"))
		return want_colour(w[0], &c->title_inactive, w[1]);
	if (!strcmp(w[0], "selection_colour"))
		return want_colour(w[0], &c->selection_colour, w[1]);
	if (!strcmp(w[0], "selection_width")) {
		if (want_long(w[0], w[1], 1, 32, &v) != 0)
			return -1;
		c->selection_width = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "scroll_mode")) {
		if (!strcmp(w[1], "drag"))
			c->scroll_drag = 1;
		else if (!strcmp(w[1], "wheel"))
			c->scroll_drag = 0;
		else {
			report("scroll_mode: expected drag or wheel, got '%s'",
			    w[1]);
			return -1;
		}
		return 0;
	}
	if (!strcmp(w[0], "scroll_step")) {
		if (want_long(w[0], w[1], 1, 8192, &v) != 0)
			return -1;
		c->scroll_step = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "edge_scroll_threshold")) {
		if (want_long(w[0], w[1], 0, 2000, &v) != 0)
			return -1;
		c->edge_scroll_threshold = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "edge_scroll_speed")) {
		if (want_long(w[0], w[1], 1, 1024, &v) != 0)
			return -1;
		c->edge_scroll_speed = (int)v;
		return 0;
	}
	if (!strcmp(w[0], "spawn_under_cursor"))
		return want_bool(w[0], w[1], &c->spawn_under_cursor);
	if (!strcmp(w[0], "focus_follow_mouse"))
		return want_bool(w[0], w[1], &c->focus_follow_mouse);
	if (!strcmp(w[0], "center_on_focus"))
		return want_bool(w[0], w[1], &c->center_on_focus);
	if (!strcmp(w[0], "center_next_prev"))
		return want_bool(w[0], w[1], &c->center_next_prev);
	if (!strcmp(w[0], "animations"))
		return want_bool(w[0], w[1], &c->animations);
	if (!strcmp(w[0], "force_kill"))
		return want_bool(w[0], w[1], &c->force_kill);
	if (!strcmp(w[0], "term_selection"))
		return want_bool(w[0], w[1], &c->term_selection);
	if (!strcmp(w[0], "chord_timeout_ms")) {
		if (want_long(w[0], w[1], 0, 5000, &v) != 0)
			return -1;
		c->chord_timeout_ms = (int)v;
		return 0;
	}

	report("unknown option '%s' (ignored)", w[0]);
	return 0;
}

/* ------------------------------------------------------------------ defaults */

typedef struct DefBind {
	const char *mods;
	const char *key;
	const char *words[4];
} DefBind;

static const DefBind default_bindings[] = {
	{ "super",       "Return", { "spawn", NULL } },
	{ "super",       "Tab",    { "next", NULL } },
	{ "super+shift", "Tab",    { "prev", NULL } },
	{ "super+shift", "r",      { "reload", NULL } },
	{ "super+shift", "q",      { "quit", NULL } },
	{ "super",       "f",      { "fullscreen", NULL } },
	{ "super",       "j",      { "jump", NULL } },
	{ "super",       "c",      { "center", NULL } },
	{ "super",       "h",      { "kbscroll", "left", "256" } },
	{ "super",       "l",      { "kbscroll", "right", "256" } },
	{ "super",       "k",      { "kbscroll", "up", "256" } },
	{ "super",       "m",      { "kbscroll", "down", "256" } },
	{ "super",       "m1",     { "move", NULL } },
	{ "super",       "m3",     { "resize", NULL } },
	{ "alt",         "Tab",    { "next", NULL } },
};

static const struct {
	int first, second;
	const char *words[4];
} default_chords[] = {
	{ 1, 3, { "term", NULL } },
	{ 3, 1, { "killwsel", NULL } },
	{ 3, 2, { "scroll", NULL } },
	{ 2, 1, { "move", NULL } },
	{ 2, 3, { "resize", NULL } },
	{ 1, 2, { "jump", NULL } },
};

void
config_defaults(Config *c)
{
	size_t i;
	char *w[4];

	memset(c, 0, sizeof *c);

	w[0] = (char *)"xterm";
	if (command_parse(w, 1, &c->terminal) != 0)
		c->terminal.argc = 0;

	c->decorations = 1;
	c->title = 1;
	c->title_position = TITLE_TOP;
	c->title_align = ALIGN_START;
	c->title_height = 12;
	c->title_padding = 4;
	c->font = xstrdup("fixed");

	c->outer_border_width = 1;
	c->inner_border_width = 1;
	c->active_outer = xstrdup("#eeeeee");
	c->active_inner = xstrdup("#777777");
	c->inactive_outer = xstrdup("#555555");
	c->inactive_inner = xstrdup("#333333");
	c->title_active = xstrdup("#eeeeee");
	c->title_inactive = xstrdup("#999999");
	c->selection_colour = xstrdup("#ffffff");
	c->selection_width = 2;

	c->scroll_drag = 1;
	c->scroll_step = 64;
	c->edge_scroll_threshold = 64;
	c->edge_scroll_speed = 16;

	c->spawn_under_cursor = 1;
	c->focus_follow_mouse = 0;
	c->center_on_focus = 0;
	c->center_next_prev = 1;

	c->animations = 0;
	c->chord_timeout_ms = 80;
	c->force_kill = 0;
	c->term_selection = 1;
	c->theme_path = NULL;

	cur_path = "(defaults)";
	cur_line = 0;

	for (i = 0; i < sizeof default_bindings / sizeof default_bindings[0]; i++) {
		Binding *b = &c->bindings[c->nbindings];
		int nw = 0;

		while (nw < 4 && default_bindings[i].words[nw] != NULL) {
			w[nw] = (char *)default_bindings[i].words[nw];
			nw++;
		}
		memset(b, 0, sizeof *b);
		parse_mods(default_bindings[i].mods, &b->mods);
		parse_key(default_bindings[i].key, &b->button,
		    b->key, sizeof b->key);
		if (action_parse(w, nw, &b->action) == 0)
			c->nbindings++;
	}

	for (i = 0; i < sizeof default_chords / sizeof default_chords[0]; i++) {
		Chord *ch = &c->chords[c->nchords];
		int nw = 0;

		while (nw < 4 && default_chords[i].words[nw] != NULL) {
			w[nw] = (char *)default_chords[i].words[nw];
			nw++;
		}
		memset(ch, 0, sizeof *ch);
		ch->first = default_chords[i].first;
		ch->second = default_chords[i].second;
		if (action_parse(w, nw, &ch->action) == 0)
			c->nchords++;
	}
}

void
config_free(Config *c)
{
	int i;

	command_free(&c->terminal);
	free(c->font);
	free(c->active_outer);
	free(c->active_inner);
	free(c->inactive_outer);
	free(c->inactive_inner);
	free(c->title_active);
	free(c->title_inactive);
	free(c->selection_colour);
	free(c->theme_path);
	c->font = NULL;
	c->active_outer = NULL;
	c->active_inner = NULL;
	c->inactive_outer = NULL;
	c->inactive_inner = NULL;
	c->title_active = NULL;
	c->title_inactive = NULL;
	c->selection_colour = NULL;
	c->theme_path = NULL;

	for (i = 0; i < c->nbindings; i++)
		action_free(&c->bindings[i].action);
	c->nbindings = 0;

	for (i = 0; i < c->nchords; i++)
		action_free(&c->chords[i].action);
	c->nchords = 0;

	for (i = 0; i < c->ncommands; i++)
		command_free(&c->commands[i]);
	c->ncommands = 0;
}

/*
 * Returns 0 on success, -1 on a bad configuration, -2 when the file does not
 * exist.
 */
int
config_parse_file(Config *c, const char *path)
{
	FILE *fp;
	char line[LINE_LEN];
	char buf[LINE_LEN];
	char *words[MAX_WORDS];
	int lineno = 0;
	int failed = 0;
	int n;

	fp = fopen(path, "r");
	if (fp == NULL) {
		if (errno == ENOENT)
			return -2;
		pith_warn("%s: %s", path, strerror(errno));
		return -1;
	}

	cur_path = path;
	while (fgets(line, sizeof line, fp) != NULL) {
		char *p;

		lineno++;
		cur_line = lineno;

		/* strip the newline */
		p = strchr(line, '\n');
		if (p != NULL)
			*p = '\0';
		p = strchr(line, '\r');
		if (p != NULL)
			*p = '\0';

		/* a '#' as the first non-blank character is a comment */
		for (p = line; *p != '\0' && isspace((unsigned char)*p); p++)
			;
		if (*p == '\0' || *p == '#')
			continue;

		n = tokenize(line, buf, sizeof buf, words, MAX_WORDS);
		if (n < 0) {
			failed = 1;
			continue;
		}
		if (parse_line(c, words, n) != 0)
			failed = 1;
	}
	fclose(fp);
	return failed ? -1 : 0;
}

char *
config_path(void)
{
	static char path[4096];
	const char *home;
	const char *env;

	env = getenv("PITHWM_CONFIG");
	if (env != NULL && *env != '\0') {
		snprintf(path, sizeof path, "%s", env);
		return path;
	}
	home = getenv("HOME");
	if (home == NULL || *home == '\0')
		return NULL;
	snprintf(path, sizeof path, "%s/.pithwmrc", home);
	return path;
}

/*
 * Load the configuration into "dst".  On failure the old configuration is
 * kept untouched: the new one is parsed into a scratch copy first.
 */
int
config_load(Config *dst)
{
	Config tmp;
	char *path;
	int r;

	path = config_path();
	if (path == NULL) {
		pith_warn("HOME is not set; using the built-in defaults");
		return -1;
	}

	config_defaults(&tmp);
	r = config_parse_file(&tmp, path);
	if (r == -2) {
		pith_warn("%s: no configuration file; using built-ins", path);
		r = 0;
	}
	if (r != 0) {
		config_free(&tmp);
		pith_warn("%s: not applied; keeping the previous configuration",
		    path);
		return -1;
	}
	config_free(dst);
	*dst = tmp;
	return 0;
}
