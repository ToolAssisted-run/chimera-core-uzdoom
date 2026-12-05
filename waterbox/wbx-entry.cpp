/* wbx-entry.cpp - the Chimera guest ABI over uzdoom-driver (milestone 1: the
 * picture, the controls, the clock; no sound yet). */
#include <stdint.h>
#include <string.h>

#include <emulibc.h>

#include "uzdoom-driver.h"

static char g_load_error[1024];
/* Turbo: the picture is not read, but the engine draws every frame all the
 * same - what the renderer marks (the automap's seen lines, the drawn
 * sectors) is part of the game. */
ECL_INVISIBLE int g_render = 1;

extern "C" {

ECL_EXPORT const char *GetLoadError(void) { return g_load_error; }

ECL_EXPORT int Init(void)
{
	g_load_error[0] = 0;
	return uzdrv_init(g_load_error, (int)sizeof g_load_error);
}

ECL_EXPORT void FrameAdvance(uint64_t packed) { uzdrv_frame(packed); }

ECL_EXPORT void SetRenderingEnabled(int on) { g_render = on != 0; }

ECL_EXPORT uint32_t *GetVideoBgra(void)
{
	int w, h;
	return (uint32_t *)uzdrv_video(&w, &h);
}
ECL_EXPORT int GetVideoWidth(void) { int w, h; uzdrv_video(&w, &h); return w; }
ECL_EXPORT int GetVideoHeight(void) { int w, h; uzdrv_video(&w, &h); return h; }

ECL_EXPORT int GetVsyncNumerator(void) { return 35; }
ECL_EXPORT int GetVsyncDenominator(void) { return 1; }

ECL_EXPORT int InputWasRead(void) { return uzdrv_input_was_read(); }
ECL_EXPORT uint64_t GetCycleCount(void) { return uzdrv_frames(); }
ECL_EXPORT int GetGameTic(void) { return uzdrv_gametic(); }

}
