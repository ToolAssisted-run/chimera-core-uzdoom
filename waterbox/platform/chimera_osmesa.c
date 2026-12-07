/* chimera_osmesa.c - the OpenGL UZDoom's 2D layer is drawn with: Mesa's
 * softpipe behind OSMesa, compiled into the core (setup-mesa.sh), drawing into
 * a buffer in the machine's memory. Its own file because Mesa's GL headers and
 * UZDoom's GL loader (gl_load.h, which defines every GL name as a pointer)
 * cannot share one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/osmesa.h>

static OSMesaContext g_ctx;
static char g_driver[16] = "llvmpipe";

/* which of Mesa's two software drivers draws: llvmpipe (machine code from
 * LLVM, the default) or softpipe (interpreted, about a tenth of the speed) -
 * the OpenGL setting, given by the driver before the engine starts */
void uzosm_set_driver(const char *name)
{
	snprintf(g_driver, sizeof g_driver, "%s", name);
}
static unsigned char *g_buf;
static int g_w, g_h;

/* UZDoom's GL loader (gl_load.c) looks every function up by name through
 * this, the SDL backend's name for it. Every function is Mesa's, linked in. */
void *SDL_GL_GetProcAddress(const char *proc)
{
	return (void *)OSMesaGetProcAddress(proc);
}

/* A 3.3 core context (what UZDoom's GL backend asks for, gl_interface.cpp)
 * with depth and stencil, on a w x h BGRA buffer whose top row comes first:
 * the picture Chimera reads, with no conversion. */
int uzosm_create(int w, int h)
{
	static const int attribs[] = {
		OSMESA_FORMAT, OSMESA_BGRA,
		OSMESA_DEPTH_BITS, 24,
		OSMESA_STENCIL_BITS, 8,
		OSMESA_ACCUM_BITS, 0,
		OSMESA_PROFILE, OSMESA_CORE_PROFILE,
		OSMESA_CONTEXT_MAJOR_VERSION, 3,
		OSMESA_CONTEXT_MINOR_VERSION, 3,
		0
	};
	if (g_ctx) return 1;
	/* Mesa reads its environment: nothing of the host's may choose the
	 * driver, its threads or its version, and the shader disk cache (a
	 * folder of the host's, and a thread) is off, in both builds */
	static const char *const host_knobs[] = {
		"LP_NUM_THREADS", "LP_DEBUG", "LP_PERF", "LP_NATIVE_VECTOR_WIDTH", "GALLIVM_DEBUG",
		"GALLIVM_PERF", "MESA_GL_VERSION_OVERRIDE", "MESA_GLSL_VERSION_OVERRIDE", "MESA_EXTENSION_OVERRIDE",
		"MESA_DEBUG", "MESA_NO_ERROR", "MESA_SHADER_CACHE_DIR", "ST_DEBUG", "SOFTPIPE_DEBUG", "MESA_SHADER_CACHE_MAX_SIZE",
	};
	for (size_t i = 0; i < sizeof host_knobs / sizeof host_knobs[0]; i++) unsetenv(host_knobs[i]);
	setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
	setenv("GALLIUM_DRIVER", g_driver, 1);
	g_ctx = OSMesaCreateContextAttribs(attribs, NULL);
	if (!g_ctx)
	{
		fprintf(stderr, "uzdoom core: OSMesa could not make a 3.3 core context\n");
		return 0;
	}
	g_buf = (unsigned char *)calloc((size_t)w * h, 4);
	if (!g_buf || !OSMesaMakeCurrent(g_ctx, g_buf, GL_UNSIGNED_BYTE, w, h))
	{
		fprintf(stderr, "uzdoom core: OSMesa could not take the %dx%d buffer\n", w, h);
		return 0;
	}
	OSMesaPixelStore(OSMESA_Y_UP, 0);
	g_w = w;
	g_h = h;
	return 1;
}

/* the frame is finished: everything drawn is in the buffer */
void uzosm_finish(void)
{
	if (g_ctx) glFinish();
}

const unsigned char *uzosm_buffer(int *w, int *h)
{
	*w = g_w;
	*h = g_h;
	return g_buf;
}

void uzosm_destroy(void)
{
	if (g_ctx) OSMesaDestroyContext(g_ctx);
	g_ctx = NULL;
	free(g_buf);
	g_buf = NULL;
}
