/* wbx-entry.cpp - the Chimera guest ABI over uzdoom-driver. */
#include <stdint.h>
#include <string.h>

#include <emulibc.h>

#include "uzdoom-driver.h"
#include "platform/chimera_uzdoom.h"

/* this core's windows in Chimera's Game menu: miniBox's ready-made Export
 * Save Data, built on the exports below (Chimera has no tool of its own for a
 * core, Chimera issue 610) */
#define WBX_WINDOWS_IMPLEMENTATION
#include <waterbox_windows.h>

static char g_load_error[1024];
/* Turbo: the picture is not read, but the engine draws every frame all the
 * same - what the renderer marks (the automap's seen lines, the sectors
 * drawn) is part of the game. */
ECL_INVISIBLE int g_render = 1;

extern "C" {

/* The machine's specification, version 3 (miniBox's docs/MACHINE-SPEC.md,
 * "Virtual time"), for its mmap: a bare address hint is kept only where the
 * pages are free. Under version 2 it maps there whatever lives there, and
 * LLVM's code generator inside llvmpipe asks for the page next to one it
 * has just got by such a hint (chimera-core-supermodel found it wiping its
 * picture buffer). Version 3's own clock (a clock read advances it a
 * microsecond) reaches nothing of the game: its time is the driver's. */
/* (declared extern first: a C++ const at namespace scope is otherwise
 * internal, inside extern "C" braces too, and the host, which finds the
 * symbol by name, would run the core as version 2 - as it did until
 * 2026-12-07, when LLVM's hinted mappings landed on musl's blocks and
 * Reelism 2 crashed at its first change of level; build-core.sh checks) */
__attribute__((visibility("default"))) extern const unsigned int __wbx_machine_spec;
__attribute__((used)) const unsigned int __wbx_machine_spec = 3;

ECL_EXPORT const char *GetLoadError(void) { return g_load_error; }

ECL_EXPORT int Init(void)
{
	g_load_error[0] = 0;
	return uzdrv_init(g_load_error, (int)sizeof g_load_error);
}

ECL_EXPORT void SetButton(int32_t index, int32_t state) { uzdrv_set_button(index, state); }
ECL_EXPORT void SetAxis(int32_t index, int32_t value) { uzdrv_set_axis(index, value); }
ECL_EXPORT int IsButtonActive(int32_t index) { return index >= 0 && index < UZ_BUTTON_COUNT; }
ECL_EXPORT int IsAxisActive(int32_t index) { return index >= 0 && index < UZ_AXIS_COUNT; }

ECL_EXPORT void FrameAdvance(uint64_t packed) { uzdrv_frame(packed); }

ECL_EXPORT void SetRenderingEnabled(int on) { g_render = on != 0; }

ECL_EXPORT uint32_t *GetVideoBgra(void)
{
	int w, h;
	return (uint32_t *)uzdrv_video(&w, &h);
}
ECL_EXPORT int GetVideoWidth(void) { int w, h; uzdrv_video(&w, &h); return w; }
ECL_EXPORT int GetVideoHeight(void) { int w, h; uzdrv_video(&w, &h); return h; }
/* 320x200 and 640x400 are shown at 4:3, as on a CRT */
ECL_EXPORT int GetDisplayAspectX(void) { return 4; }
ECL_EXPORT int GetDisplayAspectY(void) { return 3; }

ECL_EXPORT int16_t *GetAudio(void)
{
	int n;
	return (int16_t *)uzdrv_audio(&n);
}
ECL_EXPORT int GetAudioSampleCount(void)
{
	int n;
	uzdrv_audio(&n);
	return n;
}

ECL_EXPORT int GetVsyncNumerator(void) { return 35; }
ECL_EXPORT int GetVsyncDenominator(void) { return 1; }

ECL_EXPORT int InputWasRead(void) { return uzdrv_input_was_read(); }
ECL_EXPORT uint64_t GetCycleCount(void) { return uzdrv_frames(); }
ECL_EXPORT int GetGameTic(void) { return uzdrv_gametic(); }

/* Export Save Data (Chimera issue 790): the saved games the game wrote, each
 * under its own name, which the project's Saved games slot takes back */
ECL_EXPORT int32_t GetSaveDataFileCount(void) { return chimera_saves_count(); }
ECL_EXPORT const char *GetSaveDataFileName(int32_t i) { return chimera_saves_name(i); }
ECL_EXPORT int64_t GetSaveDataFileSize(int32_t i) { return chimera_saves_size(i); }
ECL_EXPORT const uint8_t *GetSaveDataFileBuffer(int32_t i) { return chimera_saves_data(i); }

ECL_EXPORT int GetMemoryDomainCount(void) { return uzdrv_domain_count(); }
ECL_EXPORT const char *GetMemoryDomainName(int i) { return uzdrv_domain_name(i); }
ECL_EXPORT uint8_t *GetMemoryDomainPtr(int i) { return uzdrv_domain_ptr(i); }
ECL_EXPORT int64_t GetMemoryDomainSize(int i) { return uzdrv_domain_size(i); }
ECL_EXPORT int GetMemoryDomainWritable(int i) { return 0; }

}
