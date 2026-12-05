/* gl_sysfb.h - the framebuffer classes UZDoom's OpenGL backend derives from,
 * for the Chimera core: no window, an OSMesa context on a buffer in the
 * machine's memory (chimera_video.cpp). Same interface as the SDL ones
 * (src/common/platform/posix/sdl/gl_sysfb.h). */
#ifndef __POSIX_SDL_GL_SYSFB_H__
#define __POSIX_SDL_GL_SYSFB_H__

#include "gl_system.h"
#include "v_video.h"

class SystemBaseFrameBuffer : public DFrameBuffer
{
	typedef DFrameBuffer Super;

public:
	// this must have the same parameters as the Windows version, even if they are not used!
	SystemBaseFrameBuffer (void *hMonitor, bool fullscreen);

	bool IsFullscreen() override;

	int GetClientWidth() override;
	int GetClientHeight() override;

	void ToggleFullscreen(bool yes) override;
	void SetWindowSize(int client_w, int client_h) override;

protected:
	SystemBaseFrameBuffer () {}
};

class SystemGLFrameBuffer : public SystemBaseFrameBuffer
{
	typedef SystemBaseFrameBuffer Super;

public:
	SystemGLFrameBuffer(void *hMonitor, bool fullscreen);
	~SystemGLFrameBuffer();

	int GetClientWidth() override;
	int GetClientHeight() override;

	virtual void SetVSync(bool vsync) override;
	void SwapBuffers();

protected:
	void *GLContext = nullptr;

	SystemGLFrameBuffer() {}
};

#endif // __POSIX_SDL_GL_SYSFB_H__
