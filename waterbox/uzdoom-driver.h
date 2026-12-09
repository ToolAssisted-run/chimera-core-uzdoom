/* uzdoom-driver.h - the core's driver over UZDoom (uzdoom-driver.cpp), for
 * the guest ABI (wbx-entry.cpp) and the native reference (run-native.cpp). */
#ifndef UZDOOM_DRIVER_H
#define UZDOOM_DRIVER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The controls, in waterbox.config's order: buttons (FrameAdvance's packed
 * mask and SetButton), then axes (SetAxis). */
#define UZ_BUTTON_COUNT 47
#define UZ_AXIS_COUNT 8
extern const char *const uz_button_names[UZ_BUTTON_COUNT];
extern const char *const uz_axis_names[UZ_AXIS_COUNT];

/* The sound of a frame: one tic, 1260 stereo samples at 44100 Hz. */
#define UZ_AUDIO_RATE 44100
#define UZ_AUDIO_FRAMES 1260

/* Starts the engine from the project ("settings" and "slots", Chimera's;
 * the native reference finds the same files in its work dir) and runs it to
 * its main loop; 0 and a message on failure. */
int uzdrv_init(char *err, int errsz);
void uzdrv_set_button(int index, int down);
void uzdrv_set_axis(int index, int value);
/* one frame: one tic of the game (or one step of a wipe); the packed mask's
 * buttons are held besides those set one at a time */
void uzdrv_frame(uint64_t buttons);
const uint32_t *uzdrv_video(int *w, int *h);
const int16_t *uzdrv_audio(int *frames);
int uzdrv_input_was_read(void);
uint64_t uzdrv_frames(void);
int uzdrv_gametic(void);
const char *uzdrv_error(void);

/* memory domains */
int uzdrv_domain_count(void);
const char *uzdrv_domain_name(int i);
uint8_t *uzdrv_domain_ptr(int i);
int64_t uzdrv_domain_size(int i);

#ifdef __cplusplus
}
#endif

#endif
