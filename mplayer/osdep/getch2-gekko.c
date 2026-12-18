/*
   getch2_gekko.c - MPlayer TermIO driver for Wii

   Copyright (C) 2008 dhewg

   This library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Lesser General Public
   License as published by the Free Software Foundation; either
   version 2 of the License, or (at your option) any later version.

   This library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public
   License along with this library; if not, write to the
   Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
   Boston, MA 02110-1301 USA.
*/


#include <math.h>
#include <limits.h>

#include "config.h"
#include "keycodes.h"
#include "input/input.h"
#include "mp_fifo.h"
#include "plat_gekko.h"

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#include <wiikeyboard/keyboard.h>
#include <wiikeyboard/wsksymdef.h>

#include <ogc/usbmouse.h>


#define STICK_REPEAT_INITIAL_MS 350
#define STICK_REPEAT_RATE_MS    150

#define IR_OFFSET 96

typedef struct {
	u32 btn;
	int key;
} btn_map;

extern int screenwidth;
extern int screenheight;

int screen_width = 80;
int screen_height = 24;
char *erase_to_end_of_line = NULL;

float m_screenleft_shift = 0.0, m_screenright_shift = 0.0;
float m_screentop_shift = 0.0, m_screenbottom_shift = 0.0;
bool nunchuk_update = false;

static int getch2_status = false;

/* GameCube controller */
static const btn_map gc_map[] = {
	{ PAD_BUTTON_START,	'z' },		/* Home menu (Start alone) */
	{ PAD_BUTTON_A,		'a' },		/* Pause/Play, or Select in menus */
	{ PAD_BUTTON_B,		'b' },		/* Back/Cancel in menus */
	{ PAD_BUTTON_Y,		's' },		/* Subtitles on/off */
	{ PAD_TRIGGER_L,	'l' },		/* Scene back */
	{ PAD_TRIGGER_R,	'r' },		/* Scene forward */
	{ PAD_BUTTON_LEFT,	KEY_LEFT },	/* Fast back, or Left in menus */
	{ PAD_BUTTON_RIGHT,	KEY_RIGHT },	/* Fast forward, or Right in menus */
	{ PAD_BUTTON_UP,	KEY_UP },	/* Up in menus */
	{ PAD_BUTTON_DOWN,	KEY_DOWN }	/* Down in menus */
};

#ifdef HW_RVL
/* Wii Remote (upright, no expansion) */
static const btn_map wiimote_map[] = {
	{ WPAD_BUTTON_HOME,	'z' },		/* Home menu */
	{ WPAD_BUTTON_A,	'a' },		/* Pause/Play, or Select in menus */
	{ WPAD_BUTTON_B,	'b' },		/* Back/Cancel in menus */
	{ WPAD_BUTTON_1,	's' },		/* Subtitles on/off */
	{ WPAD_BUTTON_MINUS,	'l' },		/* Scene back */
	{ WPAD_BUTTON_PLUS,	'r' },		/* Scene forward */
	{ WPAD_BUTTON_LEFT,	KEY_LEFT },	/* Fast back, or Left in menus */
	{ WPAD_BUTTON_RIGHT,	KEY_RIGHT },	/* Fast forward, or Right in menus */
	{ WPAD_BUTTON_UP,	KEY_UP },	/* Up in menus */
	{ WPAD_BUTTON_DOWN,	KEY_DOWN }	/* Down in menus */
};

/* DS4 via fakemote default mode (WPAD_EXP_NUNCHUK):
 * Cross=A, Circle=B, Triangle=1, Options=+, PS=HOME, L1=C, R1=Z */
static const btn_map ds4_nunchuk_map[] = {
	{ WPAD_BUTTON_HOME,		'z' },		/* PS: Home menu */
	{ WPAD_BUTTON_A,		'a' },		/* Cross / Touchpad: Pause/Play or Select */
	{ WPAD_BUTTON_PLUS,		'p' },		/* Options: Pause/Play during playback */
	{ WPAD_BUTTON_B,		'b' },		/* Circle: Back/Cancel in menus */
	{ WPAD_BUTTON_1,		's' },		/* Triangle: Subtitles on/off */
	{ WPAD_NUNCHUK_BUTTON_C,	'l' },		/* L1: Scene back */
	{ WPAD_NUNCHUK_BUTTON_Z,	'r' },		/* R1: Scene forward */
	{ WPAD_BUTTON_LEFT,		KEY_LEFT },	/* D-pad Left: Fast back / Left */
	{ WPAD_BUTTON_RIGHT,		KEY_RIGHT },	/* D-pad Right: Fast forward / Right */
	{ WPAD_BUTTON_UP,		KEY_UP },	/* D-pad Up */
	{ WPAD_BUTTON_DOWN,		KEY_DOWN }	/* D-pad Down */
};

/* DS4 via fakemote Classic mode (WPAD_EXP_CLASSIC):
 * Cross=B, Circle=A, Triangle=X, Options=+, PS=HOME, L1=L, R1=R, L2=ZL, R2=ZR */
static const btn_map ds4_classic_map[] = {
	{ WPAD_CLASSIC_BUTTON_HOME,	'z' },		/* PS: Home menu */
	{ WPAD_CLASSIC_BUTTON_B,	'a' },		/* Cross: Pause/Play or Select */
	{ WPAD_CLASSIC_BUTTON_PLUS,	'p' },		/* Options: Pause/Play during playback */
	{ WPAD_CLASSIC_BUTTON_A,	'b' },		/* Circle: Back/Cancel in menus */
	{ WPAD_CLASSIC_BUTTON_X,	's' },		/* Triangle: Subtitles on/off */
	{ WPAD_CLASSIC_BUTTON_FULL_L,	'l' },		/* L1: Scene back */
	{ WPAD_CLASSIC_BUTTON_FULL_R,	'r' },		/* R1: Scene forward */
	{ WPAD_CLASSIC_BUTTON_ZL,	'[' },		/* L2: Fast back */
	{ WPAD_CLASSIC_BUTTON_ZR,	']' },		/* R2: Fast forward */
	{ WPAD_CLASSIC_BUTTON_LEFT,	KEY_LEFT },	/* D-pad Left: Fast back / Left */
	{ WPAD_CLASSIC_BUTTON_RIGHT,	KEY_RIGHT },	/* D-pad Right: Fast forward / Right */
	{ WPAD_CLASSIC_BUTTON_UP,	KEY_UP },	/* D-pad Up */
	{ WPAD_CLASSIC_BUTTON_DOWN,	KEY_DOWN }	/* D-pad Down */
};

#define STICK_SLOTS (PAD_CHANMAX + WPAD_MAX_WIIMOTES)
#else
#define STICK_SLOTS PAD_CHANMAX
#endif

static int stick_last_dir[STICK_SLOTS];
static u64 stick_next_repeat_ms[STICK_SLOTS];

static void put_key(int key);

static void emit_buttons(u32 down, const btn_map *map, int count)
{
	for (int i = 0; i < count; i++) {
		if (down & map[i].btn)
			put_key(map[i].key);
	}
}

/* Analog stick navigation for DVD and Home menus (inactive during movie playback). */
static void handle_menu_stick(int slot, float nx, float ny, u64 now_ms, bool menu_active)
{
	int dir = 0;

	if (menu_active) {
		float ax = fabsf(nx);
		float ay = fabsf(ny);
		if (ax > 0.5f || ay > 0.5f) {
			if (ax >= ay)
				dir = (nx > 0.0f) ? KEY_RIGHT : KEY_LEFT;
			else
				dir = (ny > 0.0f) ? KEY_UP : KEY_DOWN;
		}
	}

	if (dir == 0) {
		stick_last_dir[slot] = 0;
		return;
	}

	if (dir != stick_last_dir[slot]) {
		stick_last_dir[slot] = dir;
		stick_next_repeat_ms[slot] = now_ms + STICK_REPEAT_INITIAL_MS;
		put_key(dir);
	} else if (now_ms >= stick_next_repeat_ms[slot]) {
		stick_next_repeat_ms[slot] = now_ms + STICK_REPEAT_RATE_MS;
		put_key(dir);
	}
}

#ifdef HW_RVL
static void normalize_wpad_stick(const joystick_t *js, float *nx, float *ny, float fallback_half)
{
	float cx = js->center.x ? (float)js->center.x : fallback_half;
	float cy = js->center.y ? (float)js->center.y : fallback_half;
	float hx = (js->max.x > js->center.x) ? (float)(js->max.x - js->center.x) : fallback_half;
	float hy = (js->max.y > js->center.y) ? (float)(js->max.y - js->center.y) : fallback_half;
	if (hx < 1.0f) hx = fallback_half;
	if (hy < 1.0f) hy = fallback_half;
	*nx = ((float)js->pos.x - cx) / hx;
	*ny = ((float)js->pos.y - cy) / hy;
}
#endif


void get_screen_size()
{
	int new_width, new_height;
	CON_GetMetrics(&new_width, &new_height);
	
	if (new_width > 0)
		screen_width = new_width;
	
	if (new_height > 0)
		screen_height = new_height;
}

void reset_screen_position()
{
	m_screenleft_shift = 0.0;
	m_screenright_shift = 0.0;
	m_screentop_shift = 0.0;
	m_screenbottom_shift = 0.0;
}

void getch2_enable()
{
	if (!getch2_status)
	{
		PAD_Init();
		
#ifdef HW_RVL
		WPAD_Init();
		WPAD_SetVRes(WPAD_CHAN_ALL, screenwidth + (IR_OFFSET * 2), screenheight + (IR_OFFSET * 2));
		WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
		WPAD_SetIdleTimeout(60);
		
		KEYBOARD_Init(NULL);
		//MOUSE_Init();
#endif
	}
	
	getch2_status = true;
}

void getch2_disable()
{
#ifdef HW_RVL
	if (getch2_status)
	{
		/* DVD mode still needs the Wiimote for its exit screen; WPAD can't
		 * be restarted after WPAD_Shutdown(), so plat_deinit shuts it down. */
		if (!dvd_mode) {
			WPAD_Disconnect(WPAD_CHAN_ALL);
			WPAD_Shutdown();
		}
		
		KEYBOARD_Deinit();
		//MOUSE_Deinit();
	}
#endif
	
	getch2_status = false;
}

#ifdef HW_RVL
int getch2_internal(void)
{
	keyboard_event event;
	s32 result = KEYBOARD_GetEvent(&event);

	if (result && (event.type == KEYBOARD_PRESSED))
	{
		switch (event.symbol)
		{
			case KS_Home:
				return KEY_HOME;
			case KS_End:
				return KEY_END;
			case KS_Delete:
				return KEY_DEL;
			case KS_KP_Insert:
				return KEY_INS;
			case KS_BackSpace:
				return KEY_BS;
			case KS_Prior:
				return KEY_PGUP;
			case KS_Next:
				return KEY_PGDWN;
			case KS_Return:
				return KEY_ENTER;
			case KS_Escape:
				return KEY_ESC;
			case KS_Left:
				return KEY_LEFT;
			case KS_Up:
				return KEY_UP;
			case KS_Right:
				return KEY_RIGHT;
			case KS_Down:
				return KEY_DOWN;
		}

		if(KS_f20 >= event.symbol && event.symbol >= KS_f1)
			return KEY_F + 1 + event.symbol - KS_f1;

		return event.symbol;
	}

	return 0;
}
#endif

#ifdef HW_RVL
/*
 * DVD mode controller plan: only the listed buttons do anything, everything
 * else is dropped so it can't trigger MPlayer's built-in key bindings.
 *   Home menu / disc menu: D-pad (and stick), Select (a), Back (b), Home (z)
 *   Playback: Pause/Play (a, p), fast back/forward (LEFT/RIGHT, [ ]),
 *             scene back/forward (l, r), subtitles (s), Home (z)
 */
static bool dvd_key_allowed(int key)
{
	if (vf_menu_is_shown() || mplayer_in_dvdnav_menu()) {
		switch (key) {
			case KEY_UP: case KEY_DOWN: case KEY_LEFT: case KEY_RIGHT:
			case 'a': case 'b':
				return true;
		}
		return false;
	}
	
	switch (key) {
		case 'a': case 'p':
		case KEY_LEFT: case KEY_RIGHT: case '[': case ']':
		case 'l': case 'r':
		case 's':
			return true;
	}
	return false;
}
#endif

/* In DVD mode HOME opens the Home menu instead of sending a key. */
static void put_key(int key)
{
#ifdef HW_RVL
	if (dvd_mode) {
		if (key == 'z')
			plat_home_pressed();
		else if (dvd_key_allowed(key))
			mplayer_put_key(key);
		return;
	}
#endif
	mplayer_put_key(key);
}

void getch2(void)
{
	if (reset_pressed || power_pressed)
	{
		mplayer_put_key(KEY_CLOSE_WIN);
		return;
	}
	
	static s64 lasttime = 0;
	s64 curtime = gettime();
	
	if (getch2_status && (ticks_to_millisecs(curtime - lasttime) > (TB_MSPERSEC / 60)))
	{
		u64 now_ms = ticks_to_millisecs(curtime);
#ifdef HW_RVL
		bool menu_active = vf_menu_is_shown() || mplayer_in_dvdnav_menu();
#else
		bool menu_active = false;
#endif
		
		PAD_ScanPads();
		
		for (int controller = 0; controller < PAD_CHANMAX; controller++)
		{
			u16 down = PAD_ButtonsDown(controller);
			emit_buttons(down, gc_map, sizeof(gc_map) / sizeof(btn_map));
			
			float joy_x = (float)PAD_StickX(controller) / (float)SCHAR_MAX;
			float joy_y = (float)PAD_StickY(controller) / (float)SCHAR_MAX;
			handle_menu_stick(controller, joy_x, joy_y, now_ms, menu_active);
		}
		
#ifdef HW_RVL
		u8 battery = 0;
		WPAD_ScanPads();
		
		for (int channel = 0; channel < WPAD_MAX_WIIMOTES; channel++)
		{
			u32 expansion = WPAD_EXP_NONE;
			s32 result = WPAD_Probe(channel, &expansion);
			
			if (result == WPAD_ERR_NONE)
			{
				WPADData *pointer = WPAD_Data(channel);
				WPADData data = *pointer;
				
				if (battery > 0)
					battery = (battery + data.battery_level) / 2;
				else
					battery = data.battery_level;
				
				u32 down = WPAD_ButtonsDown(channel);
				WPAD_Expansion(channel, &data.exp);
				
				switch (expansion)
				{
					case WPAD_EXP_NUNCHUK:
					{
						float nx = 0.0f, ny = 0.0f;
						emit_buttons(down, ds4_nunchuk_map, sizeof(ds4_nunchuk_map) / sizeof(btn_map));
						normalize_wpad_stick(&data.exp.nunchuk.js, &nx, &ny, 128.0f);
						handle_menu_stick(PAD_CHANMAX + channel, nx, ny, now_ms, menu_active);
						break;
					}
					case WPAD_EXP_CLASSIC:
					{
						float nx = 0.0f, ny = 0.0f;
						emit_buttons(down, ds4_classic_map, sizeof(ds4_classic_map) / sizeof(btn_map));
						normalize_wpad_stick(&data.exp.classic.ljs, &nx, &ny, 32.0f);
						handle_menu_stick(PAD_CHANMAX + channel, nx, ny, now_ms, menu_active);
						break;
					}
					default:
						emit_buttons(down, wiimote_map, sizeof(wiimote_map) / sizeof(btn_map));
						stick_last_dir[PAD_CHANMAX + channel] = 0;
						break;
				}
			}
			else
			{
				stick_last_dir[PAD_CHANMAX + channel] = 0;
			}
		}
		
		double scale = (pow((double)battery, 2) / UCHAR_MAX) / UCHAR_MAX;
		WPAD_SetIdleTimeout((scale * 240) + 60);
#endif
		
#ifdef HW_RVL
		int kb_get = getch2_internal();
		
		if (kb_get > 0)
			mplayer_put_key(kb_get);
#endif
		
		lasttime = curtime;
	}
}

#if defined(HAVE_LANGINFO) && defined(CONFIG_ICONV)
#include <locale.h>
#include <langinfo.h>
#endif

#ifdef CONFIG_ICONV
char* get_term_charset(void)
{
#ifdef HAVE_LANGINFO
  	static const char *charset_aux = "ASCII";
    char *charset = NULL; 
    setlocale(LC_CTYPE, "");
    charset = nl_langinfo(CODESET);
    setlocale(LC_CTYPE, "C");
    if(charset==NULL || charset[0]=='\0')charset=charset_aux;
#else
	static const char *charset = "ASCII";
#endif
	return charset;
}
#endif

