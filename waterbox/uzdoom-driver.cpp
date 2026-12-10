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
 * clock starts at one second: the engine takes a zero for "not started".
 *
 * The controls are the tic command (patch 0008, owner 2026-12-06): Forward,
 * Side, Turn, Look and Fly are its values, the buttons its bits; the weapon
 * and inventory controls the engine's own commands, sent on the frame they
 * are pressed; the menu's controls are keys. */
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
#include "d_event.h"
#include "d_player.h"
#include "g_levellocals.h"
#include "actor.h"
#include "savegamemanager.h"
#include "doommenu.h"
extern FArgs *Args;
int GameMain();
extern int gametic;

extern "C" {
int chimera_setting_str(const char *key, char *out, int outsz);
long chimera_setting_long(const char *key, long dflt);
int chimera_slot_count(const char *id);
const char *chimera_slot_name(const char *id, int index, char *out, int outsz);
void chimera_sound_mix(int16_t *dest, int frames);
void uzosm_set_driver(const char *name);
}

static const uint64_t k_tic_ns = 28571429ULL;
static const uint64_t k_clock_base = 1000000000ULL;
static const size_t k_engine_stack = 64u << 20;

// ---- the controls (waterbox.config's order) ----

enum
{
	B_FIRE, B_ALTFIRE, B_USE, B_JUMP, B_CROUCH, B_RUN, B_RELOAD, B_ZOOM,
	B_USER1, B_USER2, B_USER3, B_USER4, B_TURN180,
	B_FORWARD, B_BACKWARD, B_STRAFELEFT, B_STRAFERIGHT, B_TURNLEFT, B_TURNRIGHT, B_LOOKUP, B_LOOKDOWN,
	B_WEAPNEXT, B_WEAPPREV, B_INVNEXT, B_INVPREV, B_INVUSE, B_INVDROP,
	B_SLOT1, B_SLOT0 = B_SLOT1 + 9,
	B_MENU, B_ENTER, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_YES, B_NO, B_AUTOMAP, B_PAUSE,
	B_COUNT
};
static_assert(B_COUNT == UZ_BUTTON_COUNT, "the button table");

const char *const uz_button_names[UZ_BUTTON_COUNT] = {
	"P1 Fire", "P1 Alt Fire", "P1 Use", "P1 Jump", "P1 Crouch", "P1 Run", "P1 Reload", "P1 Zoom",
	"P1 User 1", "P1 User 2", "P1 User 3", "P1 User 4", "P1 Turn 180",
	"P1 Forward", "P1 Backward", "P1 Strafe Left", "P1 Strafe Right", "P1 Turn Left", "P1 Turn Right", "P1 Look Up", "P1 Look Down",
	"P1 Next Weapon", "P1 Previous Weapon", "P1 Next Item", "P1 Previous Item", "P1 Use Item", "P1 Drop Item",
	"P1 Slot 1", "P1 Slot 2", "P1 Slot 3", "P1 Slot 4", "P1 Slot 5", "P1 Slot 6", "P1 Slot 7", "P1 Slot 8", "P1 Slot 9", "P1 Slot 0",
	"Menu", "Enter", "Up", "Down", "Left", "Right", "Yes", "No", "Automap", "Pause",
};
// the tic command's bits (d_event.h)
static const uint32_t k_button_bits[B_TURN180 + 1] = {
	BT_ATTACK, BT_ALTATTACK, BT_USE, BT_JUMP, BT_CROUCH, BT_RUN, BT_RELOAD, BT_ZOOM,
	BT_USER1, BT_USER2, BT_USER3, BT_USER4, BT_TURN180,
};
// the menu's controls as keys
static const int k_button_keys[UZ_BUTTON_COUNT] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	DIK_ESCAPE, DIK_RETURN, DIK_UP, DIK_DOWN, DIK_LEFT, DIK_RIGHT, DIK_Y, DIK_N, DIK_TAB, DIK_PAUSE,
};

// Mouse Turn and Mouse Look (chimera#757, owner 2026-12-09) are added to the tic's
// turn and look, after Turn and Look Speed (or the turn and look buttons): the
// mouse's own controls, so the stick and the keys keep theirs. Last, so a movie
// made before they were has its columns where they were.
enum { A_FORWARD, A_SIDE, A_TURN, A_LOOK, A_FLY, A_WEAPON, A_MOUSE_TURN, A_MOUSE_LOOK, A_COUNT };
static_assert(A_COUNT == UZ_AXIS_COUNT, "the axis table");
const char *const uz_axis_names[UZ_AXIS_COUNT] = {
	"P1 Forward Speed", "P1 Side Speed", "P1 Turn Speed", "P1 Look Speed", "P1 Fly Speed", "P1 Weapon Slot",
	"P1 Mouse Turn", "P1 Mouse Look",
};
static const int k_axis_min[UZ_AXIS_COUNT] = { -128, -128, -32768, -32768, -32768, 0, -32768, -32768 };
static const int k_axis_max[UZ_AXIS_COUNT] = { 127, 127, 32767, 32767, 32767, 10, 32767, 32767 };

// ---- the Game State domain: what a tool reads, the same bytes in both builds ----

#pragma pack(push, 1)
struct GameState
{
	int32_t gametic;
	int32_t maptime;
	int32_t frames;
	int32_t health;
	double x, y, z;
	double vx, vy, vz;
	double angle, pitch;
	int32_t kills, total_kills, items, total_items, secrets, total_secrets;
	int32_t lag_frames;
};
#pragma pack(pop)

static struct
{
	void *host_sp;
	void *engine_sp;
	uint64_t frames;
	int dead;
	int input_read;
	int lag;
	// the frame's controls
	uint8_t set_buttons[UZ_BUTTON_COUNT];
	uint8_t held[UZ_BUTTON_COUNT];	// what the last frame held
	int axes[UZ_AXIS_COUNT];
	int last_weapon;
	uint32_t tic_buttons;
	int tic_weapon, tic_items;	// the frame's presses, for its tic
	int dig_forward, dig_side, dig_turn, dig_look;	// the movement buttons' values
	int queue[UZ_BUTTON_COUNT * 2][2];
	int queue_len, queue_pos;
	int16_t audio[UZ_AUDIO_FRAMES * 2];
	GameState state;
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
		// the core's own files are Chimera's package assets, mounted as
		// "/uzdoom.pk3"; the native reference has them in its work dir
		FILE *f = fopen("/uzdoom.pk3", "rb");
		progdir = f ? "/" : "./";
		if (f) fclose(f);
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

extern "C" void chimera_idle(void) { to_host(); }

extern "C" void chimera_present(void)
{
	if (chimera_in_startup()) return;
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

static uint32_t g_rng_seed;
extern "C" uint32_t chimera_rng_seed(void) { return g_rng_seed; }

/* patch 0008: the tic command of this frame */
extern "C" int chimera_ticcmd(int *forward, int *side, int *up, int *yaw, int *pitch, uint32_t *buttons, int *weapon, int *items)
{
	*forward = g.axes[A_FORWARD] ? g.axes[A_FORWARD] : g.dig_forward;
	*side = g.axes[A_SIDE] ? g.axes[A_SIDE] : g.dig_side;
	*up = g.axes[A_FLY];
	// the mouse's turn and look added to the stick's (or the buttons'), kept in the command's 16 bits
	auto sum = [](int a, int b) { const int v = a + b; return v < -32768 ? -32768 : v > 32767 ? 32767 : v; };
	*yaw = sum(g.axes[A_TURN] ? g.axes[A_TURN] : g.dig_turn, g.axes[A_MOUSE_TURN]);
	*pitch = sum(g.axes[A_LOOK] ? g.axes[A_LOOK] : g.dig_look, g.axes[A_MOUSE_LOOK]);
	*buttons = g.tic_buttons;
	*weapon = g.tic_weapon;
	*items = g.tic_items;
	// a press is one command, for the first tic that reads it
	g.tic_weapon = -1;
	g.tic_items = 0;
	g.input_read = 1;
	return 1;
}

// ---- the project ----

static std::string setting(const char *key, const char *dflt)
{
	char v[512];
	return chimera_setting_str(key, v, (int)sizeof v) ? std::string(v) : std::string(dflt);
}

static bool ends_with(const std::string &s, const char *suffix)
{
	const size_t n = strlen(suffix);
	if (s.size() < n) return false;
	for (size_t i = 0; i < n; i++)
	{
		char a = s[s.size() - n + i], b = suffix[i];
		if (a >= 'A' && a <= 'Z') a += 32;
		if (a != b) return false;
	}
	return true;
}

static int build_args(char *err, int errsz)
{
	auto &a = *(g.args = new std::vector<std::string>());
	g.argv = new std::vector<char *>();
	char name[512];
	if (!chimera_slot_name("iwad", 0, name, sizeof name))
	{
		snprintf(err, errsz, "error.no_iwad");
		return 0;
	}
	a.push_back("uzdoom");
	a.push_back("-iwad");
	a.push_back(name);
	const int nfiles = chimera_slot_count("files");
	std::vector<std::string> files, dehs;
	for (int i = 0; i < nfiles; i++)
		if (chimera_slot_name("files", i, name, sizeof name))
			(ends_with(name, ".deh") || ends_with(name, ".bex") ? dehs : files).push_back(name);
	if (!files.empty())
	{
		a.push_back("-file");
		for (auto &f : files) a.push_back(f);
	}
	for (auto &d : dehs)
	{
		a.push_back("-deh");
		a.push_back(d);
	}

	const std::string picture = setting("picture", "320x200");
	const bool big = picture == "640x400";
	a.insert(a.end(), { "-width", big ? "640" : "320", "-height", big ? "400" : "200" });
	const long skill = chimera_setting_long("skill", 4);
	if (skill < 1 || skill > 5) { snprintf(err, errsz, "error.setting_range\x1fskill\x1f%ld\x1f" "1\x1f" "5", skill); return 0; }
	a.insert(a.end(), { "-skill", std::to_string(skill) });
	const long compat = chimera_setting_long("compatibility", 0);
	if (compat < 0 || compat > 8) { snprintf(err, errsz, "error.setting_range\x1f" "compatibility\x1f%ld\x1f" "0\x1f" "8", compat); return 0; }
	g_rng_seed = (uint32_t)chimera_setting_long("rngSeed", 0);

	// UZDoom's own settings the core fixes: the software renderer, one tic a
	// frame with no interpolation, no frame limiter (the OPL synthesizer for
	// music is chimera_sound.cpp's choice), and Enter not bound to Use Item (it is
	// the menu's key here; Use Item is its own control)
	const std::string opengl = setting("opengl", "llvmpipe");
	if (opengl != "llvmpipe" && opengl != "softpipe") { snprintf(err, errsz, "error.setting_value\x1fopengl\x1f%s", opengl.c_str()); return 0; }
	uzosm_set_driver(opengl.c_str());
	const std::string renderer = setting("renderer", "paletted");
	a.insert(a.end(), {
		"+vid_rendermode", renderer == "truecolor" ? "1" : "0",
		"+vid_scalefactor", "1",
		"+cl_capfps", "1", "+r_multithreaded", "0", "+r_ticstability", "0", "+vid_maxfps", "0",
		"+compatmode", std::to_string(compat),
		"+unbind", "enter",
	});
	const std::string map = setting("startMap", "");
	if (!map.empty()) a.insert(a.end(), { "+map", map });
	for (auto &s : a) g.argv->push_back(&s[0]);
	return 1;
}

/* The project's Saved games slot (Chimera issue 790): each file, a saved game
 * Export Save Data wrote (or one of UZDoom's own .zds saves), becomes a file
 * of the machine's own in the game's save folder, as if the game had written
 * it, before the seal: in the sealed baseline, listed by Load Game, and in no
 * savestate until the game changes it. The engine is past its startup here,
 * so the folder (G_GetSavegamesFolder, the IWAD's) is known. A file that is
 * not a saved game is refused: a project's progress silently ignored is worse
 * than one that does not start. */
static int seed_saves(char *err, int errsz)
{
	const int n = chimera_slot_count("savedata");
	char name[512];
	for (int i = 0; i < n; i++)
	{
		if (!chimera_slot_name("savedata", i, name, sizeof name)) continue;
		const char *base = strrchr(name, '/');
		base = base ? base + 1 : name;
		std::vector<unsigned char> bytes;
		FILE *f = fopen(name, "rb");
		if (f)
		{
			unsigned char buf[65536];
			size_t got;
			while ((got = fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + got);
			fclose(f);
		}
		// a .zds is a zip: "PK\3\4" first
		if (!ends_with(base, ".zds") || bytes.size() < 4 || memcmp(bytes.data(), "PK\x03\x04", 4) != 0)
		{
			snprintf(err, errsz, "error.not_a_save\x1f%s", name);
			return 0;
		}
		if (!chimera_memfile_put(G_BuildSaveName(base).GetChars(), bytes.data(), bytes.size()))
		{
			snprintf(err, errsz, "error.save_no_memory\x1f%s", name);
			return 0;
		}
	}
	// the load menu lists the folder anew
	if (n > 0) savegameManager.ClearSaveGames();
	return 1;
}

extern "C" int uzdrv_init(char *err, int errsz)
{
	g.tic_weapon = -1;
	g.last_weapon = 0;
	if (!build_args(err, errsz)) return 0;
	g.engine_sp = chimera_co_create(k_engine_stack);
	if (!g.engine_sp)
	{
		snprintf(err, errsz, "error.no_memory");
		return 0;
	}
	to_engine();
	if (g.dead)
	{
		snprintf(err, errsz, "error.engine_stopped\x1f%s", g.error);
		return 0;
	}
	return seed_saves(err, errsz);
}

extern "C" void uzdrv_set_button(int index, int down)
{
	if (index >= 0 && index < UZ_BUTTON_COUNT) g.set_buttons[index] = down ? 1 : 0;
}

extern "C" void uzdrv_set_axis(int index, int value)
{
	if (index < 0 || index >= UZ_AXIS_COUNT) return;
	if (value < k_axis_min[index]) value = k_axis_min[index];
	if (value > k_axis_max[index]) value = k_axis_max[index];
	g.axes[index] = value;
}

static void update_state(void)
{
	GameState &s = g.state;
	memset(&s, 0, sizeof s);
	s.gametic = gametic;
	s.frames = (int32_t)g.frames;
	s.lag_frames = g.lag;
	if (primaryLevel)
	{
		s.maptime = primaryLevel->maptime;
		s.kills = primaryLevel->killed_monsters;
		s.total_kills = primaryLevel->total_monsters;
		s.items = primaryLevel->found_items;
		s.total_items = primaryLevel->total_items;
		s.secrets = primaryLevel->found_secrets;
		s.total_secrets = primaryLevel->total_secrets;
	}
	player_t &p = players[consoleplayer];
	s.health = p.health;
	if (p.mo)
	{
		const DVector3 pos = p.mo->Pos();
		s.x = pos.X; s.y = pos.Y; s.z = pos.Z;
		s.vx = p.mo->Vel.X; s.vy = p.mo->Vel.Y; s.vz = p.mo->Vel.Z;
		s.angle = p.mo->Angles.Yaw.Degrees();
		s.pitch = p.mo->Angles.Pitch.Degrees();
	}
}

extern "C" void uzdrv_frame(uint64_t packed)
{
	if (g.dead) return;
	bool now[UZ_BUTTON_COUNT];
	for (int i = 0; i < UZ_BUTTON_COUNT; i++)
		now[i] = g.set_buttons[i] || (packed >> i & 1);

	// the tic command's bits
	g.tic_buttons = 0;
	for (int i = 0; i <= B_TURN180; i++)
		if (now[i]) g.tic_buttons |= k_button_bits[i];
	if (now[B_RUN]) g.tic_buttons |= BT_SPEED;
	// the movement buttons, for an axis left at 0: the speeds the keys give
	// in UZDoom (g_game.cpp forwardmove, sidemove, angleturn, lookspeed),
	// walking or with Run held
	const int run = now[B_RUN] ? 1 : 0;
	static const int fwd[2] = { 25, 50 }, sid[2] = { 24, 40 }, trn[2] = { 640, 1280 }, lok[2] = { 450, 512 };
	g.dig_forward = (now[B_FORWARD] ? fwd[run] : 0) - (now[B_BACKWARD] ? fwd[run] : 0);
	g.dig_side = (now[B_STRAFERIGHT] ? sid[run] : 0) - (now[B_STRAFELEFT] ? sid[run] : 0);
	g.dig_turn = (now[B_TURNLEFT] ? trn[run] : 0) - (now[B_TURNRIGHT] ? trn[run] : 0);
	g.dig_look = (now[B_LOOKUP] ? lok[run] : 0) - (now[B_LOOKDOWN] ? lok[run] : 0);
	// presses: the frame a control goes down
	auto pressed = [&](int i) { return now[i] && !g.held[i]; };
	g.tic_weapon = -1;
	g.tic_items = 0;
	if (pressed(B_WEAPNEXT)) g.tic_weapon = 100;
	if (pressed(B_WEAPPREV)) g.tic_weapon = 101;
	for (int i = B_SLOT1; i <= B_SLOT0; i++)
		if (pressed(i)) g.tic_weapon = (i - B_SLOT1 + 1) % 10;
	const int w = g.axes[A_WEAPON];
	if (w != 0 && w != g.last_weapon) g.tic_weapon = w % 10;	// 10 is slot 0, the key 0's
	g.last_weapon = w;
	if (pressed(B_INVNEXT)) g.tic_items |= 1;
	if (pressed(B_INVPREV)) g.tic_items |= 2;
	if (pressed(B_INVUSE)) g.tic_items |= 4;
	if (pressed(B_INVDROP)) g.tic_items |= 8;
	// the menu's controls, as key presses and releases
	g.queue_len = g.queue_pos = 0;
	for (int i = B_MENU; i < UZ_BUTTON_COUNT; i++)
		if (now[i] != (bool)g.held[i])
		{
			g.queue[g.queue_len][0] = k_button_keys[i];
			g.queue[g.queue_len][1] = now[i];
			g.queue_len++;
		}
	for (int i = 0; i < UZ_BUTTON_COUNT; i++) g.held[i] = now[i];

	g.input_read = 0;
	g.frames++;
	to_engine();
	if (!g.input_read) g.lag++;
	chimera_sound_mix(g.audio, UZ_AUDIO_FRAMES);
	update_state();
}

extern "C" const uint32_t *uzdrv_video(int *w, int *h) { return uzplat_picture(w, h); }
extern "C" const int16_t *uzdrv_audio(int *frames) { *frames = UZ_AUDIO_FRAMES; return g.audio; }
extern "C" int uzdrv_input_was_read(void) { return g.input_read; }
extern "C" uint64_t uzdrv_frames(void) { return g.frames; }
extern "C" int uzdrv_gametic(void) { return gametic; }
extern "C" const char *uzdrv_error(void) { return g.error; }

extern "C" int uzdrv_domain_count(void) { return 1; }
extern "C" const char *uzdrv_domain_name(int i) { return i == 0 ? "Game State" : ""; }
extern "C" uint8_t *uzdrv_domain_ptr(int i) { return i == 0 ? (uint8_t *)&g.state : nullptr; }
extern "C" int64_t uzdrv_domain_size(int i) { return i == 0 ? (int64_t)sizeof g.state : 0; }
