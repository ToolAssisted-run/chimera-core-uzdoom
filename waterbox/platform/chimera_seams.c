/* chimera_seams.c - what the engine and its libraries reach in the C library,
 * answered by the core. Linked with -Wl,--wrap=<name> for each __wrap_ below,
 * in both builds (build-core.sh), so the native reference and the sandboxed
 * core are the same machine.
 *
 *   time        the machine's calendar: the clock's start plus the machine's
 *               clock. In the sandbox the start is the one Chimera gives the
 *               machine (the project's Starting Clock; miniBox's clock reads
 *               it), natively the spec's default, 2017-05-27 12:44:28 UTC.
 *               ZScript's SystemTime reads it, so a mod may act on it.
 *   fopen (to write), unlink, remove, rename, scandir, stat
 *               what the game writes - its saves, the autosaves of a mod -
 *               are files in the machine's own memory: written, read back,
 *               listed (the load menu's scandir), renamed and removed there,
 *               so they are in every savestate and nothing reaches a disk.
 *               Chimera's files are read-only and stay as they are.
 *   mkdir, access, getcwd
 *               no folder is made (folders are a name's prefix), a name is
 *               there when it opens, and there is no working folder.
 *               Native and sandbox alike.
 *   fopen, open, stat, lstat
 *               a name UZDoom makes from its search path "." ("./x") is the
 *               mounted name x: miniBox's files are one flat set of names.
 *               The saved games among them leave through Export Save Data
 *               and come back from the project's Saved games slot
 *               (chimera_saves_*, chimera_memfile_put; Chimera issue 790).
 *   rand, srand musl's generator in both builds (glibc's is another sequence),
 *               its state in the machine's memory: UZDoom picks a sound of a
 *               random set with rand() (s_sound.cpp), and which sound plays
 *               decides when it ends, which a mod can ask.
 *   pthread_create
 *               refused, loudly: the core is one thread (patch 0006 runs the
 *               renderers' workers on the main thread), and a thread that
 *               started anyway would be a machine that is not reproducible.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <dirent.h>
#include <stdint.h>
#ifndef CHIMERA_GUEST
#include <execinfo.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <stdarg.h>

#include "chimera_uzdoom.h"

#define CHIMERA_CLOCK_START 1495889068LL

static const char *flat(const char *path);
struct memfile;
static struct memfile *memfile_find(const char *name);

static long long clock_start(void)
{
#ifdef CHIMERA_GUEST
	static long long start = -1;
	if (start < 0)
	{
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		start = ts.tv_sec;
	}
	return start;
#else
	return CHIMERA_CLOCK_START;
#endif
}

time_t __wrap_time(time_t *t)
{
	time_t v = (time_t)(clock_start() + (long long)((chimera_clock_ns() - 1000000000ULL) / 1000000000ULL));
	if (t) *t = v;
	return v;
}

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg)
{
	(void)thread; (void)attr; (void)start; (void)arg;
	fprintf(stderr, "uzdoom core: something started a thread; the core is one thread\n");
#ifndef CHIMERA_GUEST
	{	/* the native reference says who */
		void *frames[32];
		int n = backtrace(frames, 32);
		backtrace_symbols_fd(frames, n, 2);
	}
#endif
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
	if (memfile_find(flat(path))) return 0;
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

/* ---- the machine's own files: what the game writes ---- */

struct memfile
{
	char *name;
	unsigned char *data;
	size_t size, cap;
	struct memfile *next;
};
static struct memfile *g_memfiles;

static struct memfile *memfile_find(const char *name)
{
	for (struct memfile *m = g_memfiles; m; m = m->next)
		if (!strcmp(m->name, name)) return m;
	return NULL;
}

static struct memfile *memfile_make(const char *name)
{
	struct memfile *m = memfile_find(name);
	if (m) return m;
	m = (struct memfile *)calloc(1, sizeof *m);
	m->name = strdup(name);
	/* kept sorted by name: a listing is in the same order every time */
	struct memfile **at = &g_memfiles;
	while (*at && strcmp((*at)->name, name) < 0) at = &(*at)->next;
	m->next = *at;
	*at = m;
	return m;
}

static void memfile_drop(const char *name)
{
	for (struct memfile **at = &g_memfiles; *at; at = &(*at)->next)
		if (!strcmp((*at)->name, name))
		{
			struct memfile *m = *at;
			*at = m->next;
			free(m->name);
			free(m->data);
			free(m);
			return;
		}
}

struct memcookie { struct memfile *file; size_t pos; };

static ssize_t mc_read(void *c, char *buf, size_t n)
{
	struct memcookie *k = (struct memcookie *)c;
	if (k->pos >= k->file->size) return 0;
	if (n > k->file->size - k->pos) n = k->file->size - k->pos;
	memcpy(buf, k->file->data + k->pos, n);
	k->pos += n;
	return (ssize_t)n;
}

static ssize_t mc_write(void *c, const char *buf, size_t n)
{
	struct memcookie *k = (struct memcookie *)c;
	struct memfile *m = k->file;
	if (k->pos + n > m->cap)
	{
		size_t cap = m->cap ? m->cap : 4096;
		while (cap < k->pos + n) cap *= 2;
		unsigned char *d = (unsigned char *)realloc(m->data, cap);
		if (!d) { errno = ENOSPC; return -1; }
		memset(d + m->cap, 0, cap - m->cap);
		m->data = d;
		m->cap = cap;
	}
	memcpy(m->data + k->pos, buf, n);
	k->pos += n;
	if (k->pos > m->size) m->size = k->pos;
	return (ssize_t)n;
}

static int mc_seek(void *c, off_t *off, int whence)
{
	struct memcookie *k = (struct memcookie *)c;
	long long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long long)k->pos : (long long)k->file->size;
	long long to = base + *off;
	if (to < 0) { errno = EINVAL; return -1; }
	k->pos = (size_t)to;
	*off = (off_t)to;
	return 0;
}

static int mc_close(void *c) { free(c); return 0; }

static FILE *memfile_open(struct memfile *m, const char *mode, int append)
{
	struct memcookie *k = (struct memcookie *)calloc(1, sizeof *k);
	k->file = m;
	k->pos = append ? m->size : 0;
	cookie_io_functions_t io = { mc_read, mc_write, mc_seek, mc_close };
	return fopencookie(k, mode, io);
}

FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode)
{
	const char *name = flat(path);
	if (strchr(mode, 'w') || strchr(mode, 'a'))
	{
		struct memfile *m = memfile_make(name);
		if (strchr(mode, 'w')) m->size = 0;
		return memfile_open(m, mode, strchr(mode, 'a') != NULL);
	}
	struct memfile *m = memfile_find(name);
	if (m) return memfile_open(m, mode, 0);
	return __real_fopen(name, mode);
}

int __wrap_unlink(const char *path)
{
	if (!memfile_find(flat(path))) { errno = ENOENT; return -1; }
	memfile_drop(flat(path));
	return 0;
}
int __wrap_remove(const char *path) { return __wrap_unlink(path); }
int __wrap_rename(const char *a, const char *b)
{
	struct memfile *m = memfile_find(flat(a));
	if (!m) { errno = EROFS; return -1; }
	char *to = strdup(flat(b));
	unsigned char *data = m->data;
	size_t size = m->size, cap = m->cap;
	m->data = NULL;
	memfile_drop(flat(a));
	memfile_drop(to);
	struct memfile *n = memfile_make(to);
	free(n->data);
	n->data = data;
	n->size = size;
	n->cap = cap;
	free(to);
	return 0;
}

/* a folder is the prefix of a name: "freedoom2/" lists freedoom2/auto00.zds */
int __wrap_scandir(const char *dir, struct dirent ***list, int (*sel)(const struct dirent *),
                   int (*cmp)(const struct dirent **, const struct dirent **))
{
	char prefix[1024];
	snprintf(prefix, sizeof prefix, "%s", flat(dir));
	size_t pl = strlen(prefix);
	if (pl && prefix[pl - 1] != '/' && pl + 1 < sizeof prefix) { prefix[pl++] = '/'; prefix[pl] = 0; }
	int n = 0, cap = 8;
	struct dirent **out = (struct dirent **)malloc(cap * sizeof *out);
	for (struct memfile *m = g_memfiles; m; m = m->next)
	{
		if (strncmp(m->name, prefix, pl) != 0 || strchr(m->name + pl, '/')) continue;
		struct dirent *e = (struct dirent *)calloc(1, sizeof *e);
		snprintf(e->d_name, sizeof e->d_name, "%s", m->name + pl);
		e->d_type = DT_REG;
		if (sel && !sel(e)) { free(e); continue; }
		if (n == cap) { cap *= 2; out = (struct dirent **)realloc(out, cap * sizeof *out); }
		out[n++] = e;
	}
	if (cmp && n > 1) qsort(out, n, sizeof *out, (int (*)(const void *, const void *))cmp);
	*list = out;
	return n;
}

/* ---- the saved games: what Export Save Data writes (Chimera issue 790) ----
 * Every file the game wrote whose name ends in .zds, UZDoom's saved games
 * (its own saves, quicksaves and autosaves, a mod's too), under its name
 * without the folder (the folder is the game's: G_GetSavegamesFolder), which
 * is the name the project's Saved games slot gives it back under. Read only:
 * listing them changes nothing of the machine, so an export between two
 * frames leaves the machine as it was. */
static int memfile_is_save(const struct memfile *m)
{
	const size_t n = strlen(m->name);
	if (m->size == 0 || n < 4) return 0;
	const char *e = m->name + n - 4;
	return e[0] == '.' && (e[1] | 32) == 'z' && (e[2] | 32) == 'd' && (e[3] | 32) == 's';
}

static const struct memfile *memfile_save(int index)
{
	for (const struct memfile *m = g_memfiles; m; m = m->next)
		if (memfile_is_save(m) && index-- == 0) return m;
	return NULL;
}

int chimera_saves_count(void)
{
	int n = 0;
	for (const struct memfile *m = g_memfiles; m; m = m->next)
		if (memfile_is_save(m)) n++;
	return n;
}

const char *chimera_saves_name(int index)
{
	const struct memfile *m = memfile_save(index);
	if (!m) return NULL;
	const char *base = strrchr(m->name, '/');
	return base ? base + 1 : m->name;
}

int64_t chimera_saves_size(int index)
{
	const struct memfile *m = memfile_save(index);
	return m ? (int64_t)m->size : 0;
}

const uint8_t *chimera_saves_data(int index)
{
	const struct memfile *m = memfile_save(index);
	return m ? m->data : NULL;
}

/* A file of the machine's own, made with these bytes: a saved game the
 * project gives back, put where the game keeps its saves before the seal */
int chimera_memfile_put(const char *path, const void *data, size_t size)
{
	struct memfile *m = memfile_make(flat(path));
	unsigned char *d = (unsigned char *)malloc(size ? size : 1);
	if (!d) return 0;
	memcpy(d, data, size);
	free(m->data);
	m->data = d;
	m->size = m->cap = size;
	return 1;
}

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

static int memfile_stat(const char *name, struct stat *st)
{
	struct memfile *m = memfile_find(name);
	size_t nl = strlen(name);
	int folder = 0;
	if (!m && nl)
		for (struct memfile *f = g_memfiles; f; f = f->next)
			if (!strncmp(f->name, name, nl) && (name[nl - 1] == '/' || f->name[nl] == '/')) { folder = 1; break; }
	if (!m && !folder) return -1;
	memset(st, 0, sizeof *st);
	st->st_mode = folder ? S_IFDIR | 0755 : S_IFREG | 0644;
	st->st_size = m ? (off_t)m->size : 0;
	st->st_nlink = 1;
	return 0;
}

int __real_stat(const char *path, struct stat *st);
int __wrap_stat(const char *path, struct stat *st)
{
	if (memfile_stat(flat(path), st) == 0) return 0;
	return __real_stat(flat(path), st);
}
int __real_lstat(const char *path, struct stat *st);
int __wrap_lstat(const char *path, struct stat *st)
{
	if (memfile_stat(flat(path), st) == 0) return 0;
	return __real_lstat(flat(path), st);
}

static uint64_t g_rand_seed;
void __wrap_srand(unsigned s) { g_rand_seed = s - 1; }
int __wrap_rand(void)
{
	g_rand_seed = 6364136223846793005ULL * g_rand_seed + 1;
	return (int)(g_rand_seed >> 33);
}

