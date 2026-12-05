/* uzdoom-driver.cpp - UZDoom run one frame at a time.
 *
 * UZDoom's main loop owns the program: D_DoomMain loads everything, then
 * D_DoomLoop runs tics and draws forever, waiting for the clock in between.
 * A core is called one frame at a time. So the engine runs on a stack of its
 * own (coroutine.c) and hands control back where a frame ends - when a
 * picture is finished (the OpenGL swap, chimera_present) or when it would
 * wait for its next tic (chimera_idle) - and the next FrameAdvance hands it
 * control again. Nothing is threaded: both stacks run on the caller's thread,
 * and both are guest memory, so a savestate carries the suspended engine.
 *
 * Time is the machine's: it moves only between frames, by one tic. A tic is
 * 28571429 ns, 1/35 s rounded up, so that whole tics of the clock are whole
 * tics of the engine's own arithmetic (i_time.cpp) for millions of tics. The
 * clock starts at one second: the engine takes a zero for "not started". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "coroutine.h"
#include "platform/chimera_uzdoom.h"
#include "uzdoom-driver.h"

// ---- the engine's (UZDoom's own names) ----
#include "cmdlib.h"
#include "gamestate.h"
#include "m_argv.h"
#include "dikeys.h"
extern FArgs *Args;
int GameMain();
extern int gametic;

static const uint64_t k_tic_ns = 28571429ULL;
static const uint64_t k_clock_base = 1000000000ULL;
static const size_t k_engine_stack = 64u << 20;

/* the controls, as keys of UZDoom's default bindings (defbinds.txt) */
const char *const uz_button_names[UZ_BUTTON_COUNT] = {
	"Forward", "Backward", "Turn Left", "Turn Right",
	"Fire", "Use", "Run", "Strafe",
	"Strafe Left", "Strafe Right", "Jump", "Crouch",
	"Weapon 1", "Weapon 2", "Weapon 3", "Weapon 4",
	"Weapon 5", "Weapon 6", "Weapon 7", "Next Weapon",
	"Previous Item", "Next Item", "Use Item", "Automap",
	"Menu", "Enter", "Yes", "No",
	"Up", "Down", "Left", "Right",
};
static const int k_button_keys[UZ_BUTTON_COUNT] = {
	DIK_W, DIK_S, DIK_LEFT, DIK_RIGHT,
	DIK_LCONTROL, DIK_E, DIK_LSHIFT, DIK_LMENU,
	DIK_A, DIK_D, DIK_SPACE, DIK_C,
	DIK_1, DIK_2, DIK_3, DIK_4,
	DIK_5, DIK_6, DIK_7, DIK_SLASH,
	DIK_LBRACKET, DIK_RBRACKET, DIK_RETURN, DIK_TAB,
	DIK_ESCAPE, DIK_RETURN, DIK_Y, DIK_N,
	DIK_UP, DIK_DOWN, DIK_LEFT, DIK_RIGHT,
};

static struct
{
	void *host_sp;
	void *engine_sp;
	uint64_t frames;
	int presented;      // the frame ended with a picture
	int dead;           // the engine stopped (error or quit)
	int input_reads;    // whether this frame ran a tic
	int queue[2 * UZ_BUTTON_COUNT][2];
	int queue_len, queue_pos;
	char error[1024];
	std::vector<std::string> *args;
	std::vector<char *> *argv;
} g;

// ---- the two stacks ----

static void to_host(void) { chimera_co_switch(&g.engine_sp, g.host_sp); }
static void to_engine(void) { chimera_co_switch(&g.host_sp, g.engine_sp); }

extern "C" void chimera_co_entry(void)
{
	int ret = -1;
	try
	{
		Args = new FArgs((int)g.argv->size(), g.argv->data());
		progdir = "";
		ret = GameMain();
	}
	catch (...)
	{
		if (!g.error[0]) snprintf(g.error, sizeof g.error, "UZDoom stopped on an exception");
	}
	if (!g.error[0]) snprintf(g.error, sizeof g.error, "UZDoom quit (%d)", ret);
	g.dead = 1;
	for (;;) to_host();
}

// ---- what the engine asks of the driver (chimera_uzdoom.h) ----

extern "C" uint64_t chimera_clock_ns(void) { return k_clock_base + g.frames * k_tic_ns; }

extern "C" int chimera_in_startup(void) { return gamestate == GS_STARTUP; }

extern "C" void chimera_idle(void)
{
	g.presented = 0;
	to_host();
}

extern "C" void chimera_present(void)
{
	if (chimera_in_startup()) return;
	g.presented = 1;
	to_host();
}

extern "C" int chimera_next_key(int *dik, int *down)
{
	if (g.queue_pos >= g.queue_len) return 0;
	*dik = g.queue[g.queue_pos][0];
	*down = g.queue[g.queue_pos][1];
	g.queue_pos++;
	return 1;
}

extern "C" void chimera_fatal(const char *message)
{
	fprintf(stderr, "uzdoom core: %s\n", message);
	snprintf(g.error, sizeof g.error, "%s", message);
}

extern "C" uint32_t chimera_rng_seed(void) { return 0x5eed; }

// ---- the core's side ----

static int read_args(char *err, int errsz)
{
	g.args = new std::vector<std::string>();
	g.argv = new std::vector<char *>();
	g.args->push_back("uzdoom");
	FILE *f = fopen("uzdoom-args.txt", "rb");
	if (!f)
	{
		snprintf(err, errsz, "no uzdoom-args.txt");
		return 0;
	}
	char line[1024];
	while (fgets(line, sizeof line, f))
	{
		size_t n = strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
		if (n) g.args->push_back(line);
	}
	fclose(f);
	for (auto &a : *g.args) g.argv->push_back(&a[0]);
	g.argv->push_back(nullptr);
	g.argv->pop_back();
	return 1;
}

extern "C" int uzdrv_init(char *err, int errsz)
{
	if (!read_args(err, errsz)) return 0;
	g.engine_sp = chimera_co_create(k_engine_stack);
	if (!g.engine_sp)
	{
		snprintf(err, errsz, "no memory for the engine's stack");
		return 0;
	}
	to_engine();
	if (g.dead)
	{
		snprintf(err, errsz, "%s", g.error);
		return 0;
	}
	return 1;
}

extern "C" void uzdrv_frame(uint64_t buttons)
{
	if (g.dead) return;
	// what the controls changed, as key presses and releases
	g.queue_len = g.queue_pos = 0;
	static bool down_now[256];
	bool down_want[256] = {};
	for (int i = 0; i < UZ_BUTTON_COUNT; i++)
		if (buttons >> i & 1) down_want[k_button_keys[i]] = true;
	for (int k = 0; k < 256; k++)
		if (down_want[k] != down_now[k])
		{
			g.queue[g.queue_len][0] = k;
			g.queue[g.queue_len][1] = down_want[k];
			g.queue_len++;
			down_now[k] = down_want[k];
		}
	const int tic = gametic;
	g.frames++;
	to_engine();
	// a frame whose tic ran read the controls; a wipe's or a pause's did not
	g.input_reads = gametic != tic;
}

extern "C" const uint32_t *uzdrv_video(int *w, int *h) { return uzplat_picture(w, h); }
extern "C" int uzdrv_input_was_read(void) { return g.input_reads > 0; }
extern "C" uint64_t uzdrv_frames(void) { return g.frames; }
extern "C" int uzdrv_gametic(void) { return gametic; }
extern "C" const char *uzdrv_error(void) { return g.error; }
