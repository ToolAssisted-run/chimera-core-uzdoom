/* chimera_uzdoom.h - what UZDoom's platform layer (this folder) and the
 * patches ask of the core's driver (uzdoom-driver.cpp), and the driver of
 * the platform layer. Plain C names: the patched engine declares the ones it
 * calls itself. */
#ifndef CHIMERA_UZDOOM_H
#define CHIMERA_UZDOOM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the driver, for the engine ---- */

/* The machine's clock in nanoseconds: it moves only between frames, by one
 * tic (1/35 s) a frame. */
uint64_t chimera_clock_ns(void);
/* Ends the frame without a new picture (the engine waits for its next tic). */
void chimera_idle(void);
/* Ends the frame: the picture is drawn (uzplat_picture). */
void chimera_present(void);
/* The next key the frame pressed or released, as a DirectInput scan code
 * (UZDoom's key numbers); 0 when there is none left. */
int chimera_next_key(int *dik, int *down);
/* The engine stopped with this message (I_FatalError and its kin). */
void chimera_fatal(const char *message);
/* The seed the game's random numbers start from (a setting). */
uint32_t chimera_rng_seed(void);
/* Whether the engine reached its main loop: before, a finished picture does
 * not end a frame (the startup is part of Init). */
int chimera_in_startup(void);

/* ---- the platform layer, for the driver ---- */

/* The last picture: BGRA, its top row first. */
const uint32_t *uzplat_picture(int *width, int *height);

/* The saved games the machine holds (chimera_seams.c): every file the game
 * wrote whose name ends in .zds, each under its name without the folder.
 * Read only, so an export changes nothing of the machine. */
int chimera_saves_count(void);
const char *chimera_saves_name(int index);
int64_t chimera_saves_size(int index);
const uint8_t *chimera_saves_data(int index);
/* A file of the machine's own with these bytes, under path (made, or
 * replaced): a saved game the project gives back. 0 when memory runs out. */
int chimera_memfile_put(const char *path, const void *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
