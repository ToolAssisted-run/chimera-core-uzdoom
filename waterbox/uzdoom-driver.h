/* uzdoom-driver.h - the core's driver over UZDoom (uzdoom-driver.cpp), for
 * the guest ABI (wbx-entry.cpp) and the native reference (run-native.cpp). */
#ifndef UZDOOM_DRIVER_H
#define UZDOOM_DRIVER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the controls, in the order of the packed mask FrameAdvance takes: each is
 * a key of UZDoom's default bindings (see uzdoom-driver.cpp) */
#define UZ_BUTTON_COUNT 32
extern const char *const uz_button_names[UZ_BUTTON_COUNT];

/* starts the engine with the arguments in the mounted file uzdoom-args.txt
 * (one per line) and runs it to its main loop; 0 and a message on failure */
int uzdrv_init(char *err, int errsz);
/* one frame: one tic of the game (or one step of a wipe), the controls held */
void uzdrv_frame(uint64_t buttons);
/* the picture (BGRA, top row first) */
const uint32_t *uzdrv_video(int *w, int *h);
int uzdrv_input_was_read(void);
uint64_t uzdrv_frames(void);
/* game tics run so far (gametic), for the harnesses */
int uzdrv_gametic(void);
/* the error that stopped the engine, or "" */
const char *uzdrv_error(void);

#ifdef __cplusplus
}
#endif

#endif
