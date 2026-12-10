/* run-wbx.c - the core in miniBox's sandbox, as Chimera runs it: every
 * regular file of the work dir mounted under its name (but the harness's
 * outputs), Init, the seal, then the harness's schedule (harness.h), printing
 * the native reference's digests.
 *
 * usage: run-wbx <core.wbx> <workdir> [harness options] [--rerecord]
 *        [--session-at N] [--measure-every K] [--measure-repeat R]
 *
 *   --rerecord        save and load the whole machine before every frame
 *   --session-at N    save at frame N, tear the host down, build a new one,
 *                     load the state there and finish the run in it
 *   --save-state-at N FILE
 *                     write the state taken at frame N to FILE
 *                     (tools/state-pages.py says where its pages are)
 *   --stall-ms N      sleep N ms of the host's time before every frame (the
 *                     machine must not notice)
 *   --measure-every K every K frames: the state's size and the time to save
 *                     and to load it (each R times, default 5; the machine
 *                     goes on from the state it loaded)
 */
#include "minibox.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "harness.h"

/* waterbox.config memoryLayoutMiB: sbrk, sealed, invisible, plain, mmap */
static uint32_t g_layout[5] = { 1024, 512, 16, 16, 2048 };

typedef struct { FILE *f; } freader;
static intptr_t file_read(uintptr_t ud, uint8_t *d, uintptr_t s) { return (intptr_t)fread(d, 1, s, ((freader *)ud)->f); }
typedef struct { uint8_t *b; size_t len, cap, pos; } membuf;
static int32_t mem_write(uintptr_t ud, const uint8_t *d, uintptr_t n)
{
	membuf *m = (membuf *)ud;
	if (m->len + n > m->cap) { m->cap = (m->len + n) * 2 + 64; m->b = realloc(m->b, m->cap); }
	memcpy(m->b + m->len, d, n); m->len += n; return 0;
}
static intptr_t mem_read(uintptr_t ud, uint8_t *d, uintptr_t n)
{
	membuf *m = (membuf *)ud;
	uintptr_t avail = m->len - m->pos; if (n > avail) n = avail;
	memcpy(d, m->b + m->pos, n); m->pos += n; return (intptr_t)n;
}

typedef int (MB_GUEST_ABI *intfn)(void);
typedef void (MB_GUEST_ABI *framefn)(uint64_t);
typedef uintptr_t (MB_GUEST_ABI *ptrfn)(void);
typedef void (MB_GUEST_ABI *setfn)(int32_t, int32_t);
typedef uintptr_t (MB_GUEST_ABI *ptrfn_i)(int);
typedef int64_t (MB_GUEST_ABI *i64fn_i)(int);

static mb_host *g_host;
static const char *g_wbx, *g_workdir;
static intfn g_Init, g_GetVideoWidth, g_GetVideoHeight, g_InputWasRead, g_GetGameTic;
static ptrfn g_GetLoadError, g_GetVideoBgra, g_GetAudio;
static intfn g_GetAudioSampleCount;
static setfn g_SetAxis;
static ptrfn_i g_GetMemoryDomainPtr, g_GetSaveDataFileName, g_GetSaveDataFileBuffer;
static i64fn_i g_GetMemoryDomainSize, g_GetSaveDataFileSize;
static intfn g_GetSaveDataFileCount;
static framefn g_FrameAdvance;
static membuf g_state;

static uintptr_t proc(const char *n)
{
	mb_return r;
	wbx_get_proc_addr(g_host, n, &r);
	if (r.error_message[0] || !r.data) { fprintf(stderr, "export %s: %s\n", n, r.error_message); exit(2); }
	return r.data;
}

static void build_host(void)
{
	FILE *wf = fopen(g_wbx, "rb");
	if (!wf) { perror(g_wbx); exit(1); }
	mb_memory_layout_template layout = {
		(uint64_t)g_layout[0] << 20, (uint64_t)g_layout[1] << 20, (uint64_t)g_layout[2] << 20,
		(uint64_t)g_layout[3] << 20, (uint64_t)g_layout[4] << 20 };
	freader fr = { wf };
	mb_return r;
	wbx_create_host(&layout, "core.wbx", file_read, (uintptr_t)&fr, &r);
	fclose(wf);
	if (r.error_message[0]) { fprintf(stderr, "create: %s\n", r.error_message); exit(1); }
	g_host = (mb_host *)r.data;
	DIR *d = opendir(g_workdir);
	if (!d) { perror(g_workdir); exit(1); }
	struct dirent *de;
	/* sorted, so every host mounts the same files in the same order */
	char names[256][256];
	int n = 0;
	while ((de = readdir(d)) != NULL && n < 256)
	{
		char path[4096];
		snprintf(path, sizeof path, "%s/%s", g_workdir, de->d_name);
		struct stat st;
		if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
		const char *dot = strrchr(de->d_name, '.');
		if (dot && (!strcmp(dot, ".tga") || !strcmp(dot, ".log"))) continue;
		snprintf(names[n++], 256, "%s", de->d_name);
	}
	closedir(d);
	qsort(names, n, 256, (int (*)(const void *, const void *))strcmp);
	for (int i = 0; i < n; i++)
	{
		char path[4096];
		snprintf(path, sizeof path, "%s/%s", g_workdir, names[i]);
		FILE *f = fopen(path, "rb");
		if (!f) { perror(path); exit(1); }
		freader rd = { f };
		wbx_mount_file(g_host, names[i], file_read, (uintptr_t)&rd, false, &r);
		fclose(f);
		if (r.error_message[0]) { fprintf(stderr, "mount %s: %s\n", names[i], r.error_message); exit(1); }
	}
	wbx_activate_host(g_host, &r);
	g_Init = (intfn)proc("Init");
	g_GetLoadError = (ptrfn)proc("GetLoadError");
	g_FrameAdvance = (framefn)proc("FrameAdvance");
	g_GetVideoBgra = (ptrfn)proc("GetVideoBgra");
	g_GetVideoWidth = (intfn)proc("GetVideoWidth");
	g_GetVideoHeight = (intfn)proc("GetVideoHeight");
	g_InputWasRead = (intfn)proc("InputWasRead");
	g_GetGameTic = (intfn)proc("GetGameTic");
	g_GetAudio = (ptrfn)proc("GetAudio");
	g_GetAudioSampleCount = (intfn)proc("GetAudioSampleCount");
	g_SetAxis = (setfn)proc("SetAxis");
	g_GetMemoryDomainPtr = (ptrfn_i)proc("GetMemoryDomainPtr");
	g_GetMemoryDomainSize = (i64fn_i)proc("GetMemoryDomainSize");
	g_GetSaveDataFileCount = (intfn)proc("GetSaveDataFileCount");
	g_GetSaveDataFileName = (ptrfn_i)proc("GetSaveDataFileName");
	g_GetSaveDataFileSize = (i64fn_i)proc("GetSaveDataFileSize");
	g_GetSaveDataFileBuffer = (ptrfn_i)proc("GetSaveDataFileBuffer");
}

static double save_state(void)
{
	mb_return r;
	g_state.len = 0;
	double t = uzh_now();
	wbx_save_state(g_host, mem_write, (uintptr_t)&g_state, &r);
	t = uzh_now() - t;
	if (r.error_message[0]) { fprintf(stderr, "save_state: %s\n", r.error_message); exit(1); }
	return t;
}

static double load_state(void)
{
	mb_return r;
	g_state.pos = 0;
	double t = uzh_now();
	wbx_load_state(g_host, mem_read, (uintptr_t)&g_state, &r);
	t = uzh_now() - t;
	if (r.error_message[0]) { fprintf(stderr, "load_state: %s\n", r.error_message); exit(1); }
	return t;
}

int main(int argc, char **argv)
{
	if (argc < 3) { fprintf(stderr, "usage: run-wbx <core.wbx> <workdir> [options]\n"); return 2; }
	g_wbx = argv[1];
	g_workdir = argv[2];
	int rerecord = 0, repeat = 5, stall_ms = 0;
	long session_at = -1, measure_every = 0, save_at = -1;
	const char *save_path = NULL;
	for (int i = 3; i < argc; i++)
	{
		if (!strcmp(argv[i], "--rerecord")) rerecord = 1;
		else if (!strcmp(argv[i], "--session-at") && i + 1 < argc) session_at = strtol(argv[++i], 0, 0);
		else if (!strcmp(argv[i], "--measure-every") && i + 1 < argc) measure_every = strtol(argv[++i], 0, 0);
		else if (!strcmp(argv[i], "--measure-repeat") && i + 1 < argc) repeat = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--stall-ms") && i + 1 < argc) stall_ms = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--save-state-at") && i + 2 < argc) { save_at = strtol(argv[++i], 0, 0); save_path = argv[++i]; }
		else if (!strcmp(argv[i], "--layout") && i + 1 < argc)
			sscanf(argv[++i], "%u,%u,%u,%u,%u", &g_layout[0], &g_layout[1], &g_layout[2], &g_layout[3], &g_layout[4]);
	}
	static struct uzh_opts o;
	if (!uzh_parse(argc, argv, 3, &o)) return 2;

	build_host();
	double t0 = uzh_now();
	if (g_Init() != 1) { printf("loadError=%s\n", (const char *)g_GetLoadError()); return 1; }
	printf("init %.3f s\n", uzh_now() - t0);
	mb_return r;
	wbx_deactivate_host(g_host, &r);
	double ts = uzh_now();
	wbx_seal(g_host, &r);
	if (r.error_message[0]) { fprintf(stderr, "seal: %s\n", r.error_message); return 1; }
	printf("seal %.3f s\n", uzh_now() - ts);
	wbx_activate_host(g_host, &r);

	int lag = 0;
	uint64_t snd = 1469598103934665603ULL;
	double run_time = 0;
	for (long f = 1; f <= o.frames; f++)
	{
		if (rerecord) { save_state(); load_state(); }
		if (stall_ms) { struct timespec ts = { stall_ms / 1000, (stall_ms % 1000) * 1000000L }; nanosleep(&ts, NULL); }
		if (f == session_at)
		{
			save_state();
			wbx_deactivate_host(g_host, &r);
			wbx_destroy_host(g_host, &r);
			build_host();
			if (g_Init() != 1) { printf("loadError=%s\n", (const char *)g_GetLoadError()); return 1; }
			wbx_deactivate_host(g_host, &r);
			wbx_seal(g_host, &r);
			wbx_activate_host(g_host, &r);
			load_state();
			fprintf(stderr, "session: state of %zu bytes loaded in a new host at frame %ld\n", g_state.len, f);
		}
		if (measure_every && f % measure_every == 0)
		{
			double s = 0, l = 0, smin = 1e9, lmin = 1e9;
			for (int k = 0; k < repeat; k++)
			{
				double a = save_state(), b = load_state();
				s += a; l += b;
				if (a < smin) smin = a;
				if (b < lmin) lmin = b;
			}
			printf("state frame %ld tic %d bytes %zu save %.2f ms (min %.2f) load %.2f ms (min %.2f)\n", f, g_GetGameTic(),
			       g_state.len, s / repeat * 1e3, smin * 1e3, l / repeat * 1e3, lmin * 1e3);
			fflush(stdout);
		}
		if (f == save_at)
		{
			save_state();
			FILE *sf = fopen(save_path, "wb");
			if (sf) { fwrite(g_state.b, 1, g_state.len, sf); fclose(sf); }
		}
		int axes[UZH_AXES];
		uzh_axes(&o, f, axes);
		for (int a = 0; a < UZH_AXES; a++) g_SetAxis(a, axes[a]);
		double tf = uzh_now();
		g_FrameAdvance(uzh_mask(&o, f));
		run_time += uzh_now() - tf;
		if (!g_InputWasRead()) lag++;
		int w = g_GetVideoWidth(), h = g_GetVideoHeight();
		const uint32_t *v = (const uint32_t *)g_GetVideoBgra();
		const int n = g_GetAudioSampleCount();
		const int16_t *au = (const int16_t *)g_GetAudio();
		snd = uzh_fnv(snd, au, (size_t)n * 4);
		if (o.audio_path) { static FILE *af; if (!af) af = uzh_create(o.audio_path); if (af) fwrite(au, 4, n, af); }
		if (o.digest_every && f % o.digest_every == 0)
			printf("frame %ld tic %d lag %d pic %016llx snd %016llx gs %016llx\n", f, g_GetGameTic(), lag,
			       (unsigned long long)uzh_picture_digest(v, w, h), (unsigned long long)snd,
			       (unsigned long long)uzh_fnv(1469598103934665603ULL, (const void *)g_GetMemoryDomainPtr(0),
			                                   (size_t)g_GetMemoryDomainSize(0)));
		for (int s = 0; s < o.nshots; s++)
			if (o.shot_at[s] == f) uzh_write_tga(o.shot_path[s], v, w, h);
	}
	printf("frames %ld in %.3f s: %.1f frames/s\n", o.frames, run_time, o.frames / run_time);
	if (o.state_path) uzh_write_file(o.state_path, (const void *)g_GetMemoryDomainPtr(0), (size_t)g_GetMemoryDomainSize(0));
	/* as Chimera's engine reads them: the list, then each file's bytes where the core says they are */
	if (o.savedata_dir)
		for (int i = 0, n = g_GetSaveDataFileCount(); i < n; i++)
			uzh_write_savedata(o.savedata_dir, (const char *)g_GetSaveDataFileName(i),
			                   (const void *)g_GetSaveDataFileBuffer(i), g_GetSaveDataFileSize(i));
	wbx_deactivate_host(g_host, &r);
	wbx_destroy_host(g_host, &r);
	return 0;
}
