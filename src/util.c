/*
 * util.c -- small helpers shared by every module.  No X11 calls here so the
 * unit tests can link this object without libX11.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pithwm.h"

void *
xmalloc(size_t n)
{
	void *p;

	p = malloc(n ? n : 1);
	if (p == NULL)
		pith_die("out of memory");
	return p;
}

void *
xcalloc(size_t n, size_t sz)
{
	void *p;

	p = calloc(n ? n : 1, sz ? sz : 1);
	if (p == NULL)
		pith_die("out of memory");
	return p;
}

void *
xrealloc(void *p, size_t n)
{
	void *q;

	q = realloc(p, n ? n : 1);
	if (q == NULL)
		pith_die("out of memory");
	return q;
}

char *
xstrdup(const char *s)
{
	char *p;

	if (s == NULL)
		return NULL;
	p = xmalloc(strlen(s) + 1);
	strcpy(p, s);
	return p;
}

/* Enabled with PITHWM_DEBUG; see the troubleshooting section of README.md. */
static int debug_on = -1;

void
pith_debug(const char *fmt, ...)
{
	va_list ap;

	if (debug_on < 0)
		debug_on = getenv("PITHWM_DEBUG") != NULL;
	if (!debug_on)
		return;
	fputs(PITHWM_EXE ": debug: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

void
pith_warn(const char *fmt, ...)
{
	va_list ap;

	fputs(PITHWM_EXE ": ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

void
pith_die(const char *fmt, ...)
{
	va_list ap;

	fputs(PITHWM_EXE ": ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	exit(1);
}
