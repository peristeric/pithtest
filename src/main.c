/*
 * main.c -- command line, signals and start-up order.
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

static void
usage(void)
{
	printf("usage: " PITHWM_EXE " [-c file] [-v] [-h]\n"
	    "\n"
	    "  -c, --config FILE   read FILE instead of ~/.pithwmrc\n"
	    "  -v, --version       print the version and exit\n"
	    "  -h, --help          print this help and exit\n");
}

static void
on_hangup(int sig)
{
	(void)sig;
	reload_requested = 1;
}

static void
on_terminate(int sig)
{
	(void)sig;
	running = 0;
}

static void
set_signals(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof sa);
	sigemptyset(&sa.sa_mask);

	sa.sa_handler = on_hangup;
	sigaction(SIGHUP, &sa, NULL);

	sa.sa_handler = on_terminate;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	/* children are reaped automatically */
	signal(SIGCHLD, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
}

int
main(int argc, char **argv)
{
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v") || !strcmp(argv[i], "--version")) {
			printf("%s %s\n", PITHWM_EXE, PITHWM_VERSION);
			return 0;
		} else if (!strcmp(argv[i], "-h") ||
		    !strcmp(argv[i], "--help")) {
			usage();
			return 0;
		} else if (!strcmp(argv[i], "-c") ||
		    !strcmp(argv[i], "--config")) {
			if (i + 1 >= argc) {
				fprintf(stderr, PITHWM_EXE
				    ": -c needs a file name\n");
				return 2;
			}
			setenv("PITHWM_CONFIG", argv[++i], 1);
		} else {
			fprintf(stderr, PITHWM_EXE ": unknown option '%s'\n",
			    argv[i]);
			usage();
			return 2;
		}
	}

	set_signals();

	config_defaults(&cfg);
	config_load(&cfg);	/* a missing or bad file leaves the defaults */

	if (wm_init(argc, argv) != 0) {
		config_free(&cfg);
		return 1;
	}
	wm_run();
	wm_cleanup();
	config_free(&cfg);
	return 0;
}
