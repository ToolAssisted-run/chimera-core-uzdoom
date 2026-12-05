/* chimera_video.cpp - UZDoom's video for the Chimera core, in place of
 * src/common/platform/posix/sdl/{hardware,sdlglvideo}.cpp.
 *
 * There is no window. The framebuffer is UZDoom's own OpenGL backend
 * (OpenGLRenderer::OpenGLFrameBuffer), which draws the software renderer's
 * 3D view as a texture and the 2D layer over it - the status bar, menus,
 * console, wipe - on an OSMesa context (chimera_osmesa.c) whose buffer is the
 * picture. A swap ends the frame: the driver hands control back to whoever
 * called the core (chimera_present). */
#include "basics.h"
#include "c_dispatch.h"
#include "gl_framebuffer.h"
#include "gl_sysfb.h"
#include "hardware.h"
#include "i_video.h"
#include "m_argv.h"
#include "printf.h"
#include "v_video.h"
#include "version.h"

#include "chimera_uzdoom.h"

extern "C" {
int uzosm_create(int w, int h);
void uzosm_finish(void);
const unsigned char *uzosm_buffer(int *w, int *h);
void uzosm_destroy(void);
}

IVideo *Video;

EXTERN_CVAR (Int, vid_defwidth)
EXTERN_CVAR (Int, vid_defheight)

// the SDL backend's, which menus and the config refer to
CVAR(Bool, gl_debug, false, CVAR_ARCHIVE | CVAR_GLOBALCONFIG | CVAR_NOINITCALL)
CVAR(Bool, gl_es, false, CVAR_ARCHIVE | CVAR_GLOBALCONFIG | CVAR_NOINITCALL)
CVAR(String, vid_sdl_render_driver, "", CVAR_ARCHIVE | CVAR_GLOBALCONFIG | CVAR_NOINITCALL)

static int g_width, g_height;

class ChimeraVideo : public IVideo
{
public:
	DFrameBuffer *CreateFrameBuffer() override
	{
		return new OpenGLRenderer::OpenGLFrameBuffer(nullptr, false);
	}
	void DumpAdapters() override
	{
		Printf("0. [%dx%d, the core's picture]\n", g_width, g_height);
	}
};

void I_ShutdownGraphics()
{
	if (screen)
	{
		DFrameBuffer *s = screen;
		screen = nullptr;
		delete s;
	}
	if (Video)
		delete Video, Video = nullptr;
}

void I_InitGraphics()
{
	Video = new ChimeraVideo();
}

// ---- the framebuffer ----

SystemBaseFrameBuffer::SystemBaseFrameBuffer(void *, bool fullscreen)
	: DFrameBuffer(vid_defwidth, vid_defheight)
{
}

int SystemBaseFrameBuffer::GetClientWidth() { return g_width; }
int SystemBaseFrameBuffer::GetClientHeight() { return g_height; }
bool SystemBaseFrameBuffer::IsFullscreen() { return false; }
void SystemBaseFrameBuffer::ToggleFullscreen(bool yes) {}
// the picture's size is the core's: a menu's resolution changes do nothing
void SystemBaseFrameBuffer::SetWindowSize(int w, int h) {}

SystemGLFrameBuffer::SystemGLFrameBuffer(void *hMonitor, bool fullscreen)
	: SystemBaseFrameBuffer(hMonitor, fullscreen)
{
	g_width = vid_defwidth;
	g_height = vid_defheight;
	if (!uzosm_create(g_width, g_height))
		I_FatalError("Could not make the core's OpenGL context (OSMesa, 3.3 core)");
	GLContext = (void *)1;
}

SystemGLFrameBuffer::~SystemGLFrameBuffer()
{
	uzosm_destroy();
}

int SystemGLFrameBuffer::GetClientWidth() { return g_width; }
int SystemGLFrameBuffer::GetClientHeight() { return g_height; }
void SystemGLFrameBuffer::SetVSync(bool vsync) {}

void SystemGLFrameBuffer::SwapBuffers()
{
	uzosm_finish();
	chimera_present();
}

void I_SetWindowTitle(const char *caption) {}

extern "C" const uint32_t *uzplat_picture(int *width, int *height)
{
	return (const uint32_t *)uzosm_buffer(width, height);
}
