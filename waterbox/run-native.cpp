/* run-native.cpp - the native reference: the same driver and engine as the
 * core, outside the sandbox, run over a work dir (the files the sandbox
 * would have mounted) with the harness's schedule (harness.h).
 *
 * usage: run-native <workdir> [harness options]
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <locale.h>
#include <stdint.h>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>

#include "harness.h"
#include "uzdoom-driver.h"
#include "platform/chimera_uzdoom.h"

/* UZ_PROFILE=<file>: a sampling profile of the frames (not Init), the
 * instruction pointer every millisecond of CPU time, written as hex
 * addresses for tools/profile-report.py */
static uintptr_t g_samples[1 << 20];
static volatile size_t g_nsamples;
static void on_prof(int, siginfo_t *, void *ctx)
{
	if (g_nsamples < sizeof g_samples / sizeof g_samples[0])
		g_samples[g_nsamples++] = (uintptr_t)((ucontext_t *)ctx)->uc_mcontext.gregs[REG_RIP];
}
static void profile_start(void)
{
	struct sigaction sa = {};
	sa.sa_sigaction = on_prof;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigaction(SIGPROF, &sa, nullptr);
	struct itimerval it = {{0, 1000}, {0, 1000}};
	setitimer(ITIMER_PROF, &it, nullptr);
}
static void profile_stop(const char *path)
{
	struct itimerval it = {};
	setitimer(ITIMER_PROF, &it, nullptr);
	FILE *f = uzh_create(path);
	if (!f) return;
	for (size_t i = 0; i < g_nsamples; i++) fprintf(f, "%lx\n", (unsigned long)g_samples[i]);
	fclose(f);
}


int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: run-native <workdir> [options]\n"); return 2; }
	static struct uzh_opts o;
	if (!uzh_parse(argc, argv, 2, &o)) return 2;
	if (chdir(argv[1]) != 0) { perror(argv[1]); return 1; }
	/* The machine gets no environment variables from the host, as in the
	 * sandbox, which gives the core none. UZDoom reads some: with no
	 * language set it takes one from LC_ALL, LC_MESSAGES or LANG, and the
	 * language it finds adds names to its table of names. Every name made
	 * after those then has another number, and the numbers decide the order
	 * of UZDoom's tables keyed by name, which a saved game is written in
	 * (an object's fields, the settings). GitHub's runner sets
	 * LANG=C.UTF-8: the reference wrote its saved games' fields in another
	 * order than the sandbox. The time zone is set: without TZ glibc reads
	 * the host's, and musl in the sandbox uses UTC. */
	const char *prof_env = getenv("UZ_PROFILE");
	static char prof_path[4096];
	if (prof_env) snprintf(prof_path, sizeof prof_path, "%s", prof_env);
	clearenv();
	setenv("TZ", "UTC", 1);
	setlocale(LC_ALL, "C");

	char err[1024] = "";
	double t0 = uzh_now();
	if (!uzdrv_init(err, sizeof err)) { printf("loadError=%s\n", err); return 1; }
	double t1 = uzh_now();
	printf("init %.3f s\n", t1 - t0);

	int lag = 0;
	uint64_t snd = 1469598103934665603ULL;
	const char *prof = prof_env ? prof_path : nullptr;
	if (prof) profile_start();
	double tf = uzh_now();
	for (long f = 1; f <= o.frames; f++)
	{
		int axes[UZH_AXES];
		uzh_axes(&o, f, axes);
		for (int a = 0; a < UZH_AXES; a++) uzdrv_set_axis(a, axes[a]);
		uzdrv_frame(uzh_mask(&o, f));
		if (!uzdrv_input_was_read()) lag++;
		int w, h, n;
		const uint32_t *v = uzdrv_video(&w, &h);
		const int16_t *au = uzdrv_audio(&n);
		snd = uzh_fnv(snd, au, (size_t)n * 4);
		if (o.digest_every && f % o.digest_every == 0)
			printf("frame %ld tic %d lag %d pic %016llx snd %016llx gs %016llx\n", f, uzdrv_gametic(), lag,
			       (unsigned long long)uzh_picture_digest(v, w, h), (unsigned long long)snd,
			       (unsigned long long)uzh_fnv(1469598103934665603ULL, uzdrv_domain_ptr(0), (size_t)uzdrv_domain_size(0)));
		if (o.audio_path) { static FILE *af; if (!af) af = uzh_create(o.audio_path); if (af) fwrite(au, 4, n, af); }
		for (int s = 0; s < o.nshots; s++)
			if (o.shot_at[s] == f) uzh_write_tga(o.shot_path[s], v, w, h);
		if (uzdrv_error()[0]) { printf("stopped at frame %ld: %s\n", f, uzdrv_error()); return 1; }
	}
	double t2 = uzh_now();
	if (prof) profile_stop(prof);
	if (o.state_path) uzh_write_file(o.state_path, uzdrv_domain_ptr(0), (size_t)uzdrv_domain_size(0));
	if (o.savedata_dir)
		for (int i = 0, n = chimera_saves_count(); i < n; i++)
			uzh_write_savedata(o.savedata_dir, chimera_saves_name(i), chimera_saves_data(i), chimera_saves_size(i));
	printf("frames %ld in %.3f s: %.1f frames/s\n", o.frames, t2 - tf, o.frames / (t2 - tf));
	/* no static destructors: the engine is not shut down, as in the sandbox */
	fflush(stdout);
	_exit(0);
}
