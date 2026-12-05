/* chimera_input.cpp - UZDoom's input for the Chimera core, in place of
 * src/common/platform/posix/sdl/{i_input,i_joystick,i_gui}.cpp.
 *
 * Levels, not events: Chimera says which controls are held each frame; the
 * driver turns what changed into key presses and releases (chimera_next_key),
 * which reach the engine here as the key events SDL's would have been. The
 * engine reads them in I_StartTic, which NetUpdate calls before it builds
 * each tic's command, so a frame's input is that frame's tic. No mouse and
 * no joystick yet: a controller's buttons are keys (the package's bindings). */
#include "basics.h"
#include "c_buttons.h"
#include "c_cvars.h"
#include "d_eventbase.h"
#include "d_gui.h"
#include "dikeys.h"
#include "i_interface.h"
#include "keydef.h"
#include "m_joy.h"
#include "tarray.h"
#include "v_video.h"

#include "chimera_uzdoom.h"

bool GUICapture;

CVAR (Bool, use_mouse, true, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)
CUSTOM_CVARD (Int, joykey_stop_conflict, -1, CVAR_ARCHIVE|CVAR_GLOBALCONFIG,
	"Detect joypad/keyboard conflicts (not used by the Chimera core)")
{
}

// the character a key types, for the console and text fields (US layout)
static int KeyChar(int dik)
{
	static const char row1[] = "1234567890-=";
	static const char row2[] = "qwertyuiop[]";
	static const char row3[] = "asdfghjkl;'`";
	static const char row4[] = "\\zxcvbnm,./";
	if (dik >= DIK_1 && dik <= DIK_EQUALS) return row1[dik - DIK_1];
	if (dik >= DIK_Q && dik <= DIK_RBRACKET) return row2[dik - DIK_Q];
	if (dik >= DIK_A && dik <= DIK_GRAVE) return row3[dik - DIK_A];
	if (dik >= DIK_BACKSLASH && dik <= DIK_SLASH) return row4[dik - DIK_BACKSLASH];
	switch (dik)
	{
	case DIK_SPACE: return ' ';
	case DIK_RETURN: return '\r';
	case DIK_ESCAPE: return 27;
	case DIK_TAB: return '\t';
	case DIK_BACK: return '\b';
	}
	return 0;
}

static void I_CheckGUICapture()
{
	bool wantCapt = sysCallbacks.WantGuiCapture && sysCallbacks.WantGuiCapture();
	if (wantCapt != GUICapture)
	{
		GUICapture = wantCapt;
		if (wantCapt)
			buttonMap.ResetButtonStates();
	}
}

static int GuiKey(int dik)
{
	switch (dik)
	{
	case DIK_RETURN: case DIK_NUMPADENTER: return GK_RETURN;
	case DIK_PRIOR: return GK_PGUP;
	case DIK_NEXT: return GK_PGDN;
	case DIK_END: return GK_END;
	case DIK_HOME: return GK_HOME;
	case DIK_LEFT: return GK_LEFT;
	case DIK_RIGHT: return GK_RIGHT;
	case DIK_UP: return GK_UP;
	case DIK_DOWN: return GK_DOWN;
	case DIK_DELETE: return GK_DEL;
	case DIK_ESCAPE: return GK_ESCAPE;
	case DIK_BACK: return GK_BACKSPACE;
	case DIK_TAB: return GK_TAB;
	case DIK_F1: return GK_F1;
	}
	return KeyChar(dik);
}

void I_GetEvent()
{
	int dik, down;
	while (chimera_next_key(&dik, &down))
	{
		event_t event = {};
		if (!GUICapture)
		{
			event.type = down ? EV_KeyDown : EV_KeyUp;
			event.data1 = dik;
			event.data2 = KeyChar(dik);
			D_PostEvent(&event);
		}
		else
		{
			event.type = EV_GUI_Event;
			event.subtype = down ? EV_GUI_KeyDown : EV_GUI_KeyUp;
			event.data1 = GuiKey(dik);
			if (event.data1)
				D_PostEvent(&event);
			int ch = KeyChar(dik);
			if (down && ch >= 32 && ch < 127)
			{
				event_t ce = {};
				ce.type = EV_GUI_Event;
				ce.subtype = EV_GUI_Char;
				ce.data1 = ch;
				D_PostEvent(&ce);
			}
		}
	}
}

void I_StartTic()
{
	I_CheckGUICapture();
	I_GetEvent();
}

void I_StartFrame() {}

void I_SetMouseCapture() {}
void I_ReleaseMouseCapture() {}

bool I_SetCursor(FGameTexture *cursorpic) { return true; }

// ---- no joystick: a controller's buttons arrive as keys ----

void I_StartupJoysticks() {}
void I_ShutdownInput() {}
void I_GetJoysticks(TArray<IJoystickConfig *> &sticks) { sticks.Clear(); }
void I_GetAxes(float axes[NUM_AXIS_CODES])
{
	for (int i = 0; i < NUM_AXIS_CODES; ++i)
		axes[i] = 0.0f;
}
void I_Rumble(double high_freq, double low_freq, double left_trig, double right_trig) {}
void I_ProcessJoysticks() {}
void I_JoyConsumeEvent(int instanceID, event_t *event) {}
IJoystickConfig *I_UpdateDeviceList() { return nullptr; }
