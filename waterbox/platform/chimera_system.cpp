/* chimera_system.cpp - UZDoom's system layer for the Chimera core, in place
 * of src/common/platform/posix/sdl/{i_system,i_main,st_start}.cpp,
 * posix/i_system_posix.cpp, posix/i_steam.cpp and unix/i_specialpaths.cpp.
 *
 * The machine has no host behind it: no folders of the user's, no Steam or
 * GOG installation to look in, no clipboard, no shell, no launcher window.
 * Its files are the ones Chimera mounts, by name, in one flat namespace; the
 * configuration is the core's (its settings become the command line), never
 * a file of the host's. A fatal error goes to the driver, which reports it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cvars.h"
#include "cmdlib.h"
#include "engineerrors.h"
#include "i_interface.h"
#include "i_specialpaths.h"
#include "i_system.h"
#include "m_argv.h"
#include "printf.h"
#include "st_start.h"
#include "version.h"
#include "vm.h"
#include "common/scripting/dap/GameEventEmit.h"

#include "chimera_uzdoom.h"

double PerfToSec, PerfToMillisec;
bool PerfAvailable;
CVAR(String, queryiwad_key, "shift", CVAR_GLOBALCONFIG | CVAR_ARCHIVE);
CVAR(Bool, con_printansi, false, CVAR_GLOBALCONFIG|CVAR_ARCHIVE);
CVAR(Bool, con_4bitansi, false, CVAR_GLOBALCONFIG|CVAR_ARCHIVE);

extern const char * const BACKEND = "Chimera";
FString sys_ostype = "Chimera";
FArgs *Args;

FString I_DetectOS() { return "Chimera core (miniBox)"; }

void I_SetIWADInfo() {}

extern "C" int I_FileAvailable(const char *filename) { return 0; }

void I_ShowFatalError(const char *message)
{
	if (CVMAbortException::stacktrace.IsNotEmpty())
		Printf("%s", CVMAbortException::stacktrace.GetChars());
	chimera_fatal(message);
}

void CalculateCPUSpeed()
{
	// no performance counter: the statistics are not the machine's
	PerfAvailable = false;
	PerfToMillisec = PerfToSec = 0.;
}

void CleanProgressBar() {}
void RedrawProgressBar(int CurPos, int MaxPos) {}

void I_PrintStr(const char *cp)
{
	// the console's text without its colour codes
	FString out;
	for (const char *p = cp; *p; )
	{
		if (*p == 0x1c)
		{
			p++;
			if (*p == '[') { while (*p && *p != ']') p++; if (*p) p++; }
			else if (*p) p++;
		}
		else if (*p == 0x1d || *p == 0x1e || *p == 0x1f) p++;
		else out += *p++;
	}
	fputs(out.GetChars(), stdout);
	fflush(stdout);
}

bool HoldingQueryKey(const char *key) { return false; }

// the game is the project's: no launcher
bool I_PickIWad(bool showwin, FStartupSelectionInfo &info) { return true; }

void I_PutInClipboard(const char *str) {}
FString I_GetFromClipboard(bool use_primary_selection) { return ""; }

// one flat namespace: names are taken as they are
FString I_GetCWD() { return ""; }
bool I_ChDir(const char *path) { return false; }

unsigned int I_MakeRNGSeed() { return chimera_rng_seed(); }

void I_OpenShellFolder(const char *infolder) {}

bool I_WriteIniFailed(const char *filename) { return false; }

TArray<FString> I_GetBethesdaPath() { return TArray<FString>(); }
FString I_GetSteamPath() { return ""; }
TArray<FString> I_GetGogPaths() { return TArray<FString>(); }

// ---- the startup screen: text only, nothing drawn ----

FStartupScreen *FStartupScreen::CreateInstance(int max_progress)
{
	return new FStartupScreen(max_progress);
}

// ---- special paths: none of the host's ----
// The configuration file is never read nor written (the settings are the
// command line); saves and screenshots are names in the machine's namespace.

FString GetUserFile(const char *file) { return file; }
const char *GetConfigPath() { return ""; }
const char *GetCachePath() { return ""; }
const char *GetDataPath() { return ""; }
FString M_GetAppDataPath(bool create) { return ""; }
FString M_GetCachePath(bool create, FString ns) { return ""; }
FString M_GetAutoexecPath() { return "chimera-no-autoexec.cfg"; }
FString M_GetConfigPath(bool for_reading) { return "chimera-no-config.ini"; }
FString M_GetDocumentsPath() { return ""; }
FString M_GetScreenshotsPath() { return ""; }
FString M_GetSavegamesPath() { return ""; }
FString M_GetDemoPath() { return ""; }
FString M_GetNormalizedPath(const char *path) { return path; }

// ---- no ZScript debug server (it listens on a socket) ----

namespace DebugServer
{
namespace RuntimeEvents
{
	void EmitInstructionExecutionEvent(VMFrameStack *, VMReturn *, int, const VMOP *) {}
	void EmitLogEvent(int, const char *) {}
	void EmitExceptionEvent(EVMAbortException, const std::string &, const std::string &) {}
	bool IsDebugServerRunning() { return false; }
}
}
