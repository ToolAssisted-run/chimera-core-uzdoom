/* harness.h - what run-native.cpp and run-wbx.c share: the schedule of a run
 * (frames, the controls held, pictures to write) and the digests both print,
 * so the native reference and the sandboxed core diff line for line.
 *
 * Options:
 *   --frames N          frames to run after Init (default 600)
 *   --input FILE        lines "FROM TO MASK [FORWARD SIDE TURN LOOK FLY WEAPON
 *                       [MOUSETURN MOUSELOOK]]":
 *                       the buttons (uz_button_names bits, hex) held from
 *                       frame FROM to TO inclusive, and the axes
 *                       (uz_axis_names) if given - the last line that gives
 *                       them for a frame wins; an axis no line gives is 0
 *   --shot F PATH       write frame F's picture as a TGA
 *   --digest-every K    print the digest every K frames (default 35)
 *   --audio FILE        write the sound, raw 16-bit stereo at 44100 Hz
 *   --dump-state FILE   write the Game State domain after the last frame
 *   --savedata-out DIR  after the last frame, write what Export Save Data
 *                       exports (the saved games) into DIR, each under its
 *                       name, and print a line "savedata NAME SIZE" for each
 */
#ifndef UZ_HARNESS_H
#define UZ_HARNESS_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

/* A file of the harness's own on the host's disk. Not fopen: the native
 * reference's fopen for writing is the machine's (platform/chimera_seams.c). */
static inline FILE *uzh_create(const char *path)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	return fd < 0 ? NULL : fdopen(fd, "wb");
}

#define UZH_AXES 8
struct uzh_range { long from, to; uint64_t mask; int has_axes; int axes[UZH_AXES]; };
struct uzh_opts
{
	long frames;
	long digest_every;
	struct uzh_range ranges[1024];
	int nranges;
	long shot_at[64];
	const char *shot_path[64];
	int nshots;
	const char *audio_path;	/* --audio FILE: the sound, raw 16-bit stereo 44100 Hz */
	const char *state_path;	/* --dump-state FILE: the Game State domain after the last frame */
	const char *savedata_dir;	/* --savedata-out DIR: the exported saved games after the last frame */
};

static inline double uzh_now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static inline uint64_t uzh_fnv(uint64_t h, const void *p, size_t n)
{
	const uint8_t *b = (const uint8_t *)p;
	for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; }
	return h;
}

static inline int uzh_parse(int argc, char **argv, int first, struct uzh_opts *o)
{
	memset(o, 0, sizeof *o);
	o->frames = 600;
	o->digest_every = 35;
	for (int i = first; i < argc; i++)
	{
		if (!strcmp(argv[i], "--frames") && i + 1 < argc) o->frames = strtol(argv[++i], 0, 0);
		else if (!strcmp(argv[i], "--audio") && i + 1 < argc) o->audio_path = argv[++i];
		else if (!strcmp(argv[i], "--dump-state") && i + 1 < argc) o->state_path = argv[++i];
		else if (!strcmp(argv[i], "--savedata-out") && i + 1 < argc) o->savedata_dir = argv[++i];
		else if (!strcmp(argv[i], "--digest-every") && i + 1 < argc) o->digest_every = strtol(argv[++i], 0, 0);
		else if (!strcmp(argv[i], "--shot") && i + 2 < argc && o->nshots < 64)
		{
			o->shot_at[o->nshots] = strtol(argv[++i], 0, 0);
			o->shot_path[o->nshots++] = argv[++i];
		}
		else if (!strcmp(argv[i], "--input") && i + 1 < argc)
		{
			FILE *f = fopen(argv[++i], "r");
			if (!f) { perror(argv[i]); return 0; }
			char line[256];
			while (fgets(line, sizeof line, f) && o->nranges < 1024)
			{
				struct uzh_range r;
				unsigned long long m;
				if (line[0] == '#') continue;
				memset(&r, 0, sizeof r);
				int n = sscanf(line, "%ld %ld %llx %d %d %d %d %d %d %d %d", &r.from, &r.to, &m, &r.axes[0], &r.axes[1],
				               &r.axes[2], &r.axes[3], &r.axes[4], &r.axes[5], &r.axes[6], &r.axes[7]);
				if (n >= 3) { r.mask = m; r.has_axes = n > 3; o->ranges[o->nranges++] = r; }
			}
			fclose(f);
		}
	}
	return 1;
}

static inline uint64_t uzh_mask(const struct uzh_opts *o, long frame)
{
	uint64_t m = 0;
	for (int i = 0; i < o->nranges; i++)
		if (frame >= o->ranges[i].from && frame <= o->ranges[i].to) m |= o->ranges[i].mask;
	return m;
}

static inline void uzh_axes(const struct uzh_opts *o, long frame, int axes[UZH_AXES])
{
	memset(axes, 0, sizeof(int) * UZH_AXES);
	for (int i = 0; i < o->nranges; i++)
		if (o->ranges[i].has_axes && frame >= o->ranges[i].from && frame <= o->ranges[i].to)
			memcpy(axes, o->ranges[i].axes, sizeof(int) * UZH_AXES);
}

static inline void uzh_write_file(const char *path, const void *data, size_t n)
{
	FILE *f = uzh_create(path);
	if (!f) { perror(path); return; }
	fwrite(data, 1, n, f);
	fclose(f);
}

/* one exported file, written as dir/name */
static inline void uzh_write_savedata(const char *dir, const char *name, const void *data, int64_t size)
{
	char path[4096];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	uzh_write_file(path, data, (size_t)size);
	printf("savedata %s %lld\n", name, (long long)size);
}

static inline void uzh_write_tga(const char *path, const uint32_t *bgra, int w, int h)
{
	FILE *f = uzh_create(path);
	if (!f) { perror(path); return; }
	uint8_t hd[18] = {0};
	hd[2] = 2; hd[12] = w & 255; hd[13] = w >> 8; hd[14] = h & 255; hd[15] = h >> 8; hd[16] = 32; hd[17] = 0x28;
	fwrite(hd, 1, 18, f);
	fwrite(bgra, 4, (size_t)w * h, f);
	fclose(f);
}

static inline uint64_t uzh_picture_digest(const uint32_t *v, int w, int h)
{
	return uzh_fnv(1469598103934665603ULL, v, (size_t)w * h * 4);
}

#endif
