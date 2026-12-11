/*
 * test_config.c -- unit tests for the configuration and action parsers.
 * Links against config.o, plane.o, state.o and util.o only: no X server,
 * no libX11.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

#define CHECK_STR(a, b) do {						\
	checks++;							\
	if ((a) == NULL || strcmp((a), (b)) != 0) {			\
		fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n",	\
		    __FILE__, __LINE__, (a) ? (a) : "(null)", (b));	\
		failures++;						\
	}								\
} while (0)

/* Write text to a temporary file and hand back its path. */
static char tmppath[256];

static const char *
write_config(const char *text)
{
	int fd;
	FILE *fp;

	strcpy(tmppath, "/tmp/pithwm-test-XXXXXX");
	fd = mkstemp(tmppath);
	if (fd < 0) {
		perror("mkstemp");
		exit(2);
	}
	fp = fdopen(fd, "w");
	if (fp == NULL) {
		perror("fdopen");
		exit(2);
	}
	fputs(text, fp);
	fclose(fp);
	return tmppath;
}

static void
test_defaults(void)
{
	Config c;

	config_defaults(&c);
	CHECK(c.terminal.argc == 1);
	CHECK_STR(c.terminal.argv[0], "xterm");
	CHECK(c.decorations == 1);
	CHECK(c.title == 1);
	CHECK(c.title_position == TITLE_TOP);
	CHECK(c.outer_border_width == 1);
	CHECK(c.inner_border_width == 1);
	CHECK_STR(c.active_outer, "#eeeeee");
	CHECK(c.scroll_drag == 1);
	CHECK(c.scroll_step == 64);
	CHECK(c.edge_scroll_threshold == 64);
	CHECK(c.edge_scroll_speed == 16);
	CHECK(c.spawn_under_cursor == 1);
	CHECK(c.center_next_prev == 1);
	CHECK(c.chord_timeout_ms == 80);
	CHECK(c.nchords == 6);
	CHECK(c.nbindings == 15);
	CHECK(c.chords[0].action.type == ACT_TERM);
	CHECK(c.chords[1].action.type == ACT_KILLWSEL);
	CHECK(c.chords[2].action.type == ACT_SCROLL);
	CHECK(c.chords[3].action.type == ACT_MOVE);
	CHECK(c.chords[4].action.type == ACT_RESIZE);
	CHECK(c.chords[5].action.type == ACT_JUMP);
	config_free(&c);
}

static void
test_sample_config(void)
{
	Config c;
	const char *path;
	int r;

	memset(&c, 0, sizeof c);
	path = write_config(
	    "# PITH WM configuration\n"
	    "\n"
	    "terminal xterm -fa \"Mono 10\"\n"
	    "decorations enabled\n"
	    "title disabled\n"
	    "title_position bottom\n"
	    "outer_border_width 2\n"
	    "inner_border_width 0\n"
	    "active_outer #eeeeee\n"
	    "inactive_inner #333333\n"
	    "scroll_mode wheel\n"
	    "scroll_step 128\n"
	    "edge_scroll_threshold 40\n"
	    "edge_scroll_speed 8\n"
	    "spawn_under_cursor disabled\n"
	    "center_next_prev enabled\n"
	    "chord_timeout_ms 30\n"
	    "bind super Return spawn xterm\n"
	    "bind super+shift q quit\n"
	    "bind super m1 move\n"
	    "chord 1 3 term\n"
	    "autostart xsetroot -solid black\n");

	r = config_parse_file(&c, path);
	CHECK(r == 0);
	CHECK(c.terminal.argc == 3);
	CHECK_STR(c.terminal.argv[0], "xterm");
	CHECK_STR(c.terminal.argv[1], "-fa");
	CHECK_STR(c.terminal.argv[2], "Mono 10");
	CHECK(c.decorations == 1);
	CHECK(c.title == 0);
	CHECK(c.title_position == TITLE_BOTTOM);
	CHECK(c.outer_border_width == 2);
	CHECK(c.inner_border_width == 0);
	CHECK(c.scroll_drag == 0);
	CHECK(c.scroll_step == 128);
	CHECK(c.edge_scroll_threshold == 40);
	CHECK(c.edge_scroll_speed == 8);
	CHECK(c.spawn_under_cursor == 0);
	CHECK(c.chord_timeout_ms == 30);
	CHECK(c.nbindings == 3);
	CHECK(c.bindings[0].action.type == ACT_SPAWN);
	CHECK(c.bindings[0].mods == Mod4Mask);
	CHECK_STR(c.bindings[0].action.argv[0], "xterm");
	CHECK(c.bindings[1].mods == (Mod4Mask | ShiftMask));
	CHECK(c.bindings[1].button == 0);
	CHECK_STR(c.bindings[1].key, "q");
	CHECK(c.bindings[2].button == 1);
	CHECK(c.nchords == 1);
	CHECK(c.nchords == 1 && c.chords[0].action.type == ACT_TERM);
	CHECK(c.ncommands == 1);
	CHECK(c.ncommands == 1 && c.commands[0].argc == 3);
	CHECK(c.ncommands == 1 &&
	    strcmp(c.commands[0].argv[2], "black") == 0);
	config_free(&c);
	unlink(path);
}

static void
test_quoting(void)
{
	Config c;
	const char *path;
	int r;

	path = write_config(
	    "bind super p spawn printf '%s\\n' \"a b\" 'c d'\n"
	    "autostart echo \"one two\" three\n"
	    "terminal  \t  xterm   -e   sh\n");
	config_defaults(&c);
	c.nbindings = 0;
	c.ncommands = 0;
	r = config_parse_file(&c, path);
	CHECK(r == 0);
	CHECK(c.nbindings == 1);
	if (c.nbindings == 1) {
		/* printf, '%s\n', "a b", "c d" */
		CHECK(c.bindings[0].action.argc == 4);
		CHECK_STR(c.bindings[0].action.argv[0], "printf");
		CHECK_STR(c.bindings[0].action.argv[1], "%s\\n");
		CHECK_STR(c.bindings[0].action.argv[2], "a b");
		CHECK_STR(c.bindings[0].action.argv[3], "c d");
	}
	CHECK(c.terminal.argc == 3);
	CHECK_STR(c.terminal.argv[2], "sh");
	CHECK(c.ncommands == 1);
	CHECK(c.ncommands == 1 && c.commands[0].argc == 3);
	config_free(&c);
	unlink(path);
}

static void
test_unknown_and_comments(void)
{
	Config c;
	const char *path;
	int r;

	path = write_config(
	    "# a comment\n"
	    "   # an indented comment\n"
	    "\n"
	    "nonsense_key 12\n"
	    "scroll_step 32\n");
	config_defaults(&c);
	r = config_parse_file(&c, path);
	CHECK(r == 0);
	CHECK(c.scroll_step == 32);
	config_free(&c);
	unlink(path);
}

static void
test_invalid_values(void)
{
	static const char *bad[] = {
		"scroll_step banana\n",
		"scroll_step -5\n",
		"scroll_step 0\n",
		"outer_border_width 999\n",
		"decorations maybe\n",
		"title_position sideways\n",
		"active_outer #12345\n",
		"active_outer #gggggg\n",
		"chord 1 1 move\n",
		"chord 1 9 move\n",
		"bind super+moon q quit\n",
		"bind super m1 move extra\n",
		"bind super q\n",
		"bind super m1\n",
		"bind none m1 move\n",
		"autostart\n",
		"keyboard_thing\n",
		"font\n",
	};
	size_t i;

	for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		Config c;
		const char *path;
		int r;

		path = write_config(bad[i]);
		config_defaults(&c);
		c.nbindings = 0;
		c.nchords = 0;
		c.ncommands = 0;
		r = config_parse_file(&c, path);
		CHECK(r == -1);
		config_free(&c);
		unlink(path);
	}
}

static Chord *
find_chord(Config *c, int first, int second)
{
	int i;

	for (i = 0; i < c->nchords; i++)
		if (c->chords[i].first == first && c->chords[i].second == second)
			return &c->chords[i];
	return NULL;
}

static Binding *
find_bind(Config *c, unsigned int mods, const char *key)
{
	int i;

	for (i = 0; i < c->nbindings; i++)
		if (c->bindings[i].mods == mods &&
		    !strcmp(c->bindings[i].key, key))
			return &c->bindings[i];
	return NULL;
}

/* user lines replace the built-ins instead of colliding with them */
static void
test_overrides(void)
{
	Config c;
	const char *path;

	config_defaults(&c);
	CHECK(c.nchords == 6);
	CHECK(find_chord(&c, 1, 3) != NULL);

	path = write_config("chord 1 3 none\n"
	    "bind super Tab none\n");
	CHECK(config_parse_file(&c, path) == 0);
	CHECK(c.nchords == 5);
	CHECK(find_chord(&c, 1, 3) == NULL);
	CHECK(c.nbindings == 14);
	CHECK(find_bind(&c, Mod4Mask, "Tab") == NULL);
	unlink(path);

	path = write_config("chord 1 3 killwsel\n"
	    "bind super Tab center\n");
	CHECK(config_parse_file(&c, path) == 0);
	CHECK(c.nchords == 6);
	CHECK(find_chord(&c, 1, 3) != NULL);
	CHECK(find_chord(&c, 1, 3)->action.type == ACT_KILLWSEL);
	CHECK(find_bind(&c, Mod4Mask, "Tab") != NULL);
	CHECK(find_bind(&c, Mod4Mask, "Tab")->action.type == ACT_CENTER);
	unlink(path);

	config_free(&c);
}

static void
test_missing_file(void)
{
	Config c;

	config_defaults(&c);
	CHECK(config_parse_file(&c, "/nonexistent/pithwm.conf") == -2);
	config_free(&c);
}

static void
test_action_parse(void)
{
	Action a;
	char *w[8];
	int n;

	w[0] = (char *)"nudge";
	w[1] = (char *)"left";
	w[2] = (char *)"48";
	n = 3;
	CHECK(action_parse(w, n, &a) == 0);
	CHECK(a.type == ACT_NUDGE);
	CHECK(a.dir == DIR_LEFT);
	CHECK(action_amount(&a) == 48);
	action_free(&a);

	w[0] = (char *)"grow";
	w[1] = (char *)"down";
	CHECK(action_parse(w, 2, &a) == 0);
	CHECK(a.type == ACT_GROW);
	CHECK(a.dir == DIR_DOWN);
	CHECK(a.amount == -1);
	CHECK(action_amount(&a) == 32);
	action_free(&a);

	w[0] = (char *)"fullscreen";
	CHECK(action_parse(w, 1, &a) == 0);
	CHECK(a.type == ACT_FULLSCREEN);
	action_free(&a);

	w[0] = (char *)"spawn";
	w[1] = (char *)"xterm";
	w[2] = (char *)"-e";
	w[3] = (char *)"top";
	CHECK(action_parse(w, 4, &a) == 0);
	CHECK(a.type == ACT_SPAWN);
	CHECK(a.argc == 3);
	CHECK_STR(a.argv[0], "xterm");
	CHECK_STR(a.argv[2], "top");
	action_free(&a);

	/* "spawn" alone means the configured terminal */
	w[0] = (char *)"spawn";
	CHECK(action_parse(w, 1, &a) == 0);
	CHECK(a.type == ACT_SPAWN);
	CHECK(a.argc == 0);
	action_free(&a);

	/* an unknown word is an implicit command */
	w[0] = (char *)"xterm";
	w[1] = (char *)"-e";
	w[2] = (char *)"sh";
	CHECK(action_parse(w, 3, &a) == 0);
	CHECK(a.type == ACT_SPAWN);
	CHECK(a.argc == 3);
	action_free(&a);

	/* copy and free must not leak or share */
	w[0] = (char *)"spawn";
	w[1] = (char *)"a";
	CHECK(action_parse(w, 2, &a) == 0);
	{
		Action b;

		action_copy(&b, &a);
		CHECK(b.argc == 1);
		CHECK(b.argv[0] != a.argv[0]);
		action_free(&b);
	}
	action_free(&a);

	/* bad directions are rejected */
	w[0] = (char *)"nudge";
	w[1] = (char *)"sideways";
	CHECK(action_parse(w, 2, &a) == -1);
	CHECK(a.type == ACT_NONE);
	action_free(&a);
}

static void
test_reload_keeps_old_config(void)
{
	Config c;
	const char *path;

	config_defaults(&c);
	CHECK(c.scroll_step == 64);

	/* point the loader at a broken file */
	path = write_config("scroll_step 999999\n");
	setenv("PITHWM_CONFIG", path, 1);
	CHECK(config_load(&c) == -1);
	CHECK(c.scroll_step == 64);	/* unchanged */
	unlink(path);

	/* and at a good one */
	path = write_config("scroll_step 96\n");
	setenv("PITHWM_CONFIG", path, 1);
	CHECK(config_load(&c) == 0);
	CHECK(c.scroll_step == 96);
	unlink(path);
	unsetenv("PITHWM_CONFIG");
	config_free(&c);
}

static void
test_defaults_reload(void)
{
	Config c;
	const char *path;

	config_defaults(&c);
	path = write_config("title_height 20\n");
	setenv("PITHWM_CONFIG", path, 1);
	CHECK(config_load(&c) == 0);
	CHECK(c.title_height == 20);
	/* defaults survive a reload: the new file only changes what it names */
	CHECK(c.nchords == 6);
	CHECK(c.decorations == 1);
	unlink(path);
	unsetenv("PITHWM_CONFIG");
	config_free(&c);
}

int
main(void)
{
	test_defaults();
	test_sample_config();
	test_quoting();
	test_unknown_and_comments();
	test_invalid_values();
	test_overrides();
	test_missing_file();
	test_action_parse();
	test_reload_keeps_old_config();
	test_defaults_reload();

	if (failures != 0) {
		fprintf(stderr, "test_config: %d of %d checks failed\n",
		    failures, checks);
		return 1;
	}
	printf("test_config: %d checks passed\n", checks);
	return 0;
}
