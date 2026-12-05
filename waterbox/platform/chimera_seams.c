/* chimera_seams.c - what the engine and its libraries reach in the C library,
 * answered by the core. Linked with -Wl,--wrap=<name> for each __wrap_ below,
 * in both builds (build-core.sh), so the native reference and the sandboxed
 * core are the same machine.
 *
 *   time        the machine's calendar: the sandbox's clock start (the spec's
 *               default, 2017-05-27 12:44:28 UTC) plus the machine's clock -
 *               ZScript's SystemTime reads it, so a mod may act on it.
 *   mkdir, access, getcwd, unlink, remove, rename
 *               the machine's files are a flat set of names mounted by
 *               Chimera, read-only: nothing is made, removed or renamed (a
 *               sandbox without these calls would end the machine), and a
 *               name is there when it opens. Native and sandbox alike.
 *   fopen, open, stat, lstat
 *               a name UZDoom makes from its search path "." ("./x") is the
 *               mounted name x: miniBox's files are one flat set of names.
 *   pthread_create
 *               refused, loudly: the core is one thread (patch 0006 runs the
 *               renderers' workers on the main thread), and a thread that
 *               started anyway would be a machine that is not reproducible.
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdarg.h>

#include "chimera_uzdoom.h"

#define CHIMERA_CLOCK_START 1495889068LL

static const char *flat(const char *path);

time_t __wrap_time(time_t *t)
{
	time_t v = (time_t)(CHIMERA_CLOCK_START + (long long)((chimera_clock_ns() - 1000000000ULL) / 1000000000ULL));
	if (t) *t = v;
	return v;
}

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg)
{
	(void)thread; (void)attr; (void)start; (void)arg;
	fprintf(stderr, "uzdoom core: something started a thread; the core is one thread\n");
	abort();
}

int __wrap_mkdir(const char *path, mode_t mode)
{
	(void)path; (void)mode;
	errno = EROFS;
	return -1;
}

int __wrap_access(const char *path, int mode)
{
	if (mode & (W_OK | X_OK)) { errno = EROFS; return -1; }
	int fd = open(flat(path), O_RDONLY);
	if (fd < 0) return -1;
	close(fd);
	return 0;
}

char *__wrap_getcwd(char *buf, size_t size)
{
	if (!buf) { buf = malloc(1); if (!buf) return NULL; size = 1; }
	if (size < 1) { errno = ERANGE; return NULL; }
	buf[0] = 0;
	return buf;
}

int __wrap_unlink(const char *path) { (void)path; errno = EROFS; return -1; }
int __wrap_remove(const char *path) { (void)path; errno = EROFS; return -1; }
int __wrap_rename(const char *a, const char *b) { (void)a; (void)b; errno = EROFS; return -1; }

/* "./name" (any number of "./") is "name" */
static const char *flat(const char *path)
{
	while (path && path[0] == '.' && path[1] == '/')
	{
		path += 2;
		while (*path == '/') path++;
	}
	return path;
}

FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode) { return __real_fopen(flat(path), mode); }

int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
	mode_t mode = 0;
	if (flags & O_CREAT)
	{
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	return __real_open(flat(path), flags, mode);
}

int __real_stat(const char *path, struct stat *st);
int __wrap_stat(const char *path, struct stat *st) { return __real_stat(flat(path), st); }
int __real_lstat(const char *path, struct stat *st);
int __wrap_lstat(const char *path, struct stat *st) { return __real_lstat(flat(path), st); }
