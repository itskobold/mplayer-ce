#ifndef __PLAT_GEKKO_H__
#define __PLAT_GEKKO_H__

#ifdef GEKKO

#include <gctypes.h>

extern bool reset_pressed;
extern bool power_pressed;

void DVDGekkoTick(bool silent);
bool DVDGekkoMount();

void plat_init(int *argc, char **argv[]);
void plat_deinit(int rc);

/* mplayer.c */
int mplayer_is_paused(void);
int mplayer_in_dvdnav_menu(void);
void mplayer_trick_play(int dir);
void mplayer_cancel_trick_play(void);
int mplayer_trick_play_active(void);

/* libmenu/vf_menu.c */
int vf_menu_is_shown(void);

/* libao2/ao_gekko.c: silence output (keeps A/V timing) during trick play */
void ao_gekko_set_mute(int mute);

#ifdef HW_RVL
extern bool dvd_mode;
void plat_playback_started(void);
void plat_home_pressed(void);
#endif

#endif

#endif
