/* cvs2_overlay.c - the F1 settings menu and the Esc "quit the game?" prompt, after the MvC2 port's (mvc2_overlay.c).
 *
 * A layered, non-activating popup owned by the game window and as large as it: the last frame stays underneath, dimmed.
 * While it is up the keyboard, the mouse and controller 1 go to the menu and the game is paused: its drawing thread waits in
 * the flip (cvs2_overlay_flip_wait), the sound holds its place, and every pad reads neutral. In an online session the game
 * goes on, which the other PC could not pause for, and this player stands still.
 *
 * Every choice is saved at once in <data>\settings.ini and works at once; the picture settings when the game goes on.
 *  - GAME: music and effects volume, rumble, the bot, unlock everything.
 *  - VIDEO: fullscreen, window size, stretch, border, VSync; render scale, upscaling, sprite filters, hi-res textures (with a
 *    pack), and turning the picture down in online play on a slow PC.
 *  - CONTROLS: the game's Button Config, a line for each button of the pad; buttons swapped.
 *  - KEYBOARD: the key for each control.
 *  - DIRECT (USA): play another PC by its address (cvs2_netplay.c). Start starts the game again for it.
 *
 * Keys: F1 the menu, Esc the prompt; Up/Down choose, Left/Right change, Enter confirms, Tab or Page Up/Down the tabs, Esc
 * closes. Controller 1: Back + Start opens it, A confirms, B or Start closes, LB/RB the tabs. The mouse works too.
 * Other keys go on to the bot (F10) and the unlock switch (F9). */
#include <windows.h>
#ifdef _WIN32
#include <shellapi.h>
#endif
#include <windowsx.h>
#include <xinput.h>   /* XINPUT_STATE and its button bits only: the pad is read through the toolkit */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "video/gpu_present.h"
#include "texture_job.h"
#include "cvs2_ui.h"
#include "cvs2_replay.h"
extern const char *cvs2_fighter_name(int);
#include "cvs2_settings.h"
#include "cvs2_region.h"

extern HWND xbox_fb_window(void);
extern int  xbox_fb_is_fullscreen(void);
extern void xbox_fb_toggle_fullscreen(void);
extern void (*xbox_fb_fullscreen_changed)(int);
extern int  (*xbox_fb_key_hook)(unsigned vk, long lparam, int down);
extern void (*xbox_fb_tick_hook)(void);
extern void xbox_InputKeysClear(void);
extern int  cvs2_voice(int what);
extern void cvs2_voice_set(int what, int v);
extern void xa2_set_muted(int muted);
extern volatile int xbox_input_block, xbox_input_back_start, xbox_apu_hold;
extern DWORD xbox_InputHostState(DWORD port, void *state);     /* controller 1 before mapping, XINPUT_STATE */
extern void cvs2_video_request(int scale, int hires, int sprite_filter, int smooth, int sharpen);
extern int  cvs2_pack_count(void);
extern void cvs2_pack_rescan(void);
/* The pack is there: found by the renderer, or just installed from here (the renderer picks it up next). */
static int pack_ok(void) { return cvs2_pack_count() || tj_state() == TJ_DONE; }
#ifdef __ANDROID__
extern int  port_touch_setting(void), port_turn_setting(void), port_touch_editing(void);
extern void port_touch_set(int on), port_turn_set(int any), port_touch_edit(void), port_touch_edit_done(void);
extern void port_android_report(void), port_android_folder(const char *top);
extern const char *port_storage_big(void), *port_storage_card(void);
extern void port_storage_ask_move(void);
extern int  port_android_unmetered(void);
static int s_folder;                     /* a folder was opened from this menu (folder_tick) */
#endif
extern int  cvs2_border_count(void), cvs2_border_current(void);
extern const char *cvs2_border_name(int i);
extern void cvs2_border_select(int i), cvs2_border_rescan(void), cvs2_border_init(void);
extern int  cvs2_eo_rules_on(void); extern void cvs2_eo_rules_set(int on);
extern int  cvs2_unlock_on(void), cvs2_bot_on(void), cvs2_bot_level(void);
extern void cvs2_unlock_set(int on), cvs2_bot_set(int on), cvs2_bot_level_set(int v);
extern int  cvs2_net_session(void), cvs2_net_delay(void), cvs2_net_delay_auto(void), cvs2_net_ping(void), cvs2_net_waiting(void);
extern void cvs2_net_status(char *out, size_t n), cvs2_net_delay_set(int d), cvs2_net_env(const char *mode);
extern int  cvs2_frame_held;
extern int  cvs2_room_active(void); extern const char *cvs2_room_server(void); extern void cvs2_room_switch(const char *addr), cvs2_room_perf(int slow);
extern int  cvs2_room_player_name(int side, char *out, size_t n);
extern void cvs2_find_start(int port); extern int cvs2_find_state(void), cvs2_find_count(void), cvs2_find_get(int i, char *addr, size_t an, char *desc, size_t dn);
extern const char *cvs2_public_server(void);
extern int  cvs2_live_ready(void), cvs2_live_on(void);
extern int  cvs2_fw_state(void), cvs2_fw_busy(void); extern void cvs2_fw_check(void), cvs2_fw_open(void);
enum { FW_UNKNOWN, FW_OPEN, FW_CLOSED, FW_ASKING, FW_DECLINED, FW_FAILED };      /* cvs2_firewall.c */
#define LOBBY_PORT 7500
extern void cvs2_diag_flush(void);

static volatile int s_active, s_paused;             /* a menu is up; and holds the game */
static int s_settings, s_sel, s_armed, s_quit_yes;  /* s_sel: the chosen line (IT_...) */
static int s_tab, s_start_armed, s_nmode;           /* s_nmode, DIRECT: 0 host, 1 join */
static char s_naddr_txt[64], s_name_txt[24], s_addr_txt[64];
static int s_srv_top, s_found_pick, s_search_user, s_find_seen;   /* ROOM: the servers found; a search asked for */
static int s_from_pad;                              /* the key being handled came from controller 1 */
static int s_osk, s_osk_r, s_osk_c, s_osk_shift;    /* the on-screen keyboard and its key */
static int s_capture = -1; static DWORD s_capture_t; /* KEYBOARD: the line waiting for its key */
static HWND s_win;
static int s_cw, s_ch, s_ox, s_oy;
static int s_pad_valid, s_unblock_wait, s_chord_held;
static DWORD s_unblock_t;
static int s_scale = 1, s_stretch, s_vsync = 1, s_upscaling, s_hires = 1, s_sprite, s_smooth, s_sharpen, s_winsize = 2;
static void log_video(const char *why), draw(void), close_overlay(void);
#define cfg_get(k, d) cvs2_ini_int("display", k, d)
#define cfg_put(k, v) cvs2_ini_put("display", k, v)

/* ---- 60 frames a second online ([display] online_auto, on by default) --------------------------------------------
 * A PC that cannot keep up holds the other one back too. cvs2_frame.c gives how long this PC took to make each frame of a
 * session, without the ones that waited for the other player or ran frames again. When too many take longer than their
 * 60th of a second, the picture is turned down a step, the least visible first, until they do not. Only in sessions: the
 * player's settings are neither changed nor saved over. The step that held is kept for the next session (online_level) with
 * the settings it was found for (online_sig) and the day: after a week one step better is tried again. When all of it
 * turned down is about as slow as before, the picture is not what holds this PC back, and it is left alone for that week
 * (online_level -1). */
typedef struct { int scale, up, sprite, smooth, sharpen, vsync, hires; } Vid;
static int s_auto = 1, s_auto_level, s_auto_on;      /* the setting; the step; in a session, so it applies */
static int vid_at(int level, Vid *v)                 /* the player's settings less level steps; how many steps there are */
{
    int n = 0;
    v->scale = s_scale; v->up = s_upscaling; v->sprite = s_sprite; v->smooth = s_smooth; v->sharpen = s_sharpen;
    v->vsync = s_vsync; v->hires = s_hires;
#define STEP(has_, do_) if (has_) { if (n++ < level) { do_; } }
    STEP(s_vsync, v->vsync = 0)
    STEP(s_scale > 2, v->scale = 2)
    STEP(s_upscaling, v->up = 0)
    STEP(s_sprite, (v->sprite = 0, v->smooth = 0, v->sharpen = 0))
    STEP(s_scale > 1, v->scale = 1)
    STEP(s_hires && cvs2_pack_count(), v->hires = 0)
#undef STEP
    return n;
}
static void video_send(void)
{
    Vid v;
    vid_at(s_auto && s_auto_on ? s_auto_level : 0, &v);
    gpu_present_set_upscale(v.up);
    gpu_present_set_vsync(v.vsync);
    cvs2_video_request(v.scale, v.hires, v.sprite, v.smooth, v.sharpen);
}
static void auto_sig(char *t, size_t n)
{
    snprintf(t, n, "%d%d%d%d%d%d%d", s_scale, s_upscaling, s_sprite, s_smooth, s_sharpen, s_vsync, s_hires);
}
static int auto_day(void)
{
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (int)((((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000u) / 86400u);
}
static void auto_save(void)
{
    char t[16];
    auto_sig(t, sizeof t);
    cvs2_ini_put_str("display", "online_sig", t);
    cfg_put("online_level", s_auto_level);
    cfg_put("online_day", auto_day());
}
static void auto_log(const char *why)
{
    Vid v;
    int n = vid_at(s_auto_level, &v);
    fprintf(stderr, "[VIDEO] online 60 fps: %s, step %d of %d (render scale %dx, upscaling %d, sprite filter %d, vsync %d, hi-res %d)\n",
            why, s_auto_level, n, v.scale, v.up, v.sprite, v.vsync, v.hires);
}
#define AUTO_WINDOW 120                  /* frames judged together */
#define AUTO_LATE   8                    /* this many of them over 18 ms: under about 56 frames a second */
void cvs2_auto_frame(double ms)          /* once for each frame of a session that counts */
{
    static int n, late, slow, settle, done, first_late;
    if (!s_auto_on) {                    /* the session's first frame */
        char was[16], now[16];
        Vid v;
        int most;
        s_auto_on = 1;
        cvs2_ini_str("display", "online_sig", "", was, sizeof was);
        auto_sig(now, sizeof now);
        s_auto_level = strcmp(was, now) ? 0 : cfg_get("online_level", 0);
        if (s_auto_level < 0) done = auto_day() - cfg_get("online_day", 0) < 7;      /* it did not help the last time */
        most = vid_at(0, &v);
        if (s_auto_level < 0) s_auto_level = 0;
        if (s_auto_level > most) s_auto_level = most;
        if (s_auto_level && auto_day() - cfg_get("online_day", 0) >= 7) { s_auto_level--; auto_save(); }
        if (s_auto && s_auto_level) { video_send(); auto_log("as in the last match"); settle = 60; }
    }
    if (s_active) { n = late = slow = 0; return; }
    if (settle > 0) { settle--; return; }
    n++;
    if (ms > 18.0) late++;
    if (n < AUTO_WINDOW) return;
    if (getenv("CVS2_AUTODBG")) fprintf(stderr, "[VIDEO] online 60 fps: step %d, %d of %d frames late\n", s_auto_level, late, n);
    slow = late >= AUTO_LATE ? slow + 1 : 0;
    {   /* the sign beside this player's name in the room: after two slow windows (or a very slow one), gone after two good */
        static int good, shown;
        good = late >= AUTO_LATE ? 0 : good + 1;
        if (slow >= 2 || late >= AUTO_WINDOW / 3) shown = 1; else if (good >= 2) shown = 0;
        cvs2_room_perf(shown);
    }
    if (!s_auto || done) { n = late = 0; return; }
    if (slow >= 2 || late >= AUTO_WINDOW / 3) {        /* twice in a row, or far too slow */
        Vid v;
        int most = vid_at(0, &v), by = late >= AUTO_WINDOW / 3 ? 2 : 1;
        if (s_auto_level < most) {
            if (!first_late) first_late = late;
            s_auto_level = s_auto_level + by > most ? most : s_auto_level + by;
            video_send();
            auto_save();
            auto_log("this PC is too slow");
            settle = 60;                               /* the new textures and targets being made */
        } else {
            done = 1;                                  /* nothing left to turn down */
            if (first_late && late * 4 > first_late * 3) {
                s_auto_level = -1;
                auto_save();
                s_auto_level = 0;
                video_send();
                auto_log("turning the picture down does not make this PC faster: back to its own settings");
            } else auto_log("all turned down, and still under 60");
        }
        slow = 0;
    }
    n = late = 0;
}

/* ---- the menu's lines ---------------------------------------------------- */

#define KEY_ROWS 14
#define SRV_ROWS 3                        /* servers found on one page */
#define REP_ROWS 10                       /* saved matches on one page */
enum { IT_RES, IT_UP, IT_SPRITE, IT_SMOOTH, IT_SHARPEN, IT_VSYNC, IT_HIRES,             /* these change the picture (set_put) */
       IT_FS, IT_WINSIZE, IT_STRETCH, IT_BORDER, IT_AUTO, IT_MUSIC, IT_SFX, IT_RUMBLE, IT_BOT, IT_BOTLEVEL, IT_UNLOCK, IT_EO,
       IT_BTN0, IT_BTN_LAST = IT_BTN0 + CVS2_PAD - 1, IT_MAP0, IT_MAP_LAST = IT_MAP0 + CVS2_MAP - 1, IT_CPAGE, IT_ICONS, IT_SWAP, IT_BDEF,             /* CONTROLS */
       IT_KEY0, IT_KEY_LAST = IT_KEY0 + KEY_ROWS - 1, IT_KDEF,                          /* KEYBOARD */
       IT_NAME, IT_ADDR, IT_SRV0, IT_SRV_LAST = IT_SRV0 + SRV_ROWS - 1, IT_SEARCH, IT_FIND, IT_JOIN, IT_LEAVE, IT_FW,   /* ROOM */
       IT_NMODE, IT_NADDR, IT_DELAY, IT_NSTART,                                         /* DIRECT */
       IT_RSAVE, IT_REP0, IT_REP_LAST = IT_REP0 + REP_ROWS - 1, IT_RPAGE,                /* REPLAYS */
       IT_TOUCH, IT_TURN, IT_LAYOUT, IT_REPORT, IT_STORAGE, IT_BORDERDIR,                            /* Android: GAME, and the borders folder on VIDEO */
       IT_TEXDEL,                                                                        /* VIDEO, while there are hi-res textures to remove */
       IT_LIVE, IT_LIVESET, IT_MIC, IT_MICVOL, IT_NOISE, IT_VOICEVOL,                                                             /* the game's own Xbox Live: DIRECT */
       IT_SEC_SOUND, IT_SEC_GAME, IT_SEC_SCREEN, IT_SEC_PICTURE, IT_SEC_BUTTONS, IT_SEC_YOU, IT_SEC_SERVER, IT_SEC_NET, IT_SEC_REPLAYS, IT_SEC_LIVE,   /* headings, not settings */
       IT_CLOSE, IT_QUIT, SET_ITEMS };
#ifdef CVS2_NET_HOOKS
enum { TAB_GAME, TAB_VIDEO, TAB_CONTROLS, TAB_KEYS, TAB_ROOM, TAB_DIRECT, TAB_REPLAYS, NTABS };
#else
enum { TAB_GAME, TAB_VIDEO, TAB_CONTROLS, TAB_KEYS, NTABS, TAB_ROOM, TAB_DIRECT, TAB_REPLAYS };
#endif
static const char *const TABS[] = { "GAME", "VIDEO", "CONTROLS", "KEYS", "ROOM", "DIRECT", "REPLAYS" };
extern void cvs2_report_make(void);           /* cvs2_report.c */
extern int cvs2_report_state(void), cvs2_report_text(char *out, size_t n), cvs2_report_trouble(void);
#define LAYOUT_ROWS 15                   /* the most lines a tab has; the buttons go under them */

static const char *const SET_LABEL[SET_ITEMS] = {
    "Render Scale", "Upscaling", "Sprite filter", "Smoothing", "Sharpen", "VSync", "Hi-res textures",
    "Fullscreen", "Window size", "Stretch image", "Border", "Online 60 FPS", "Music volume", "Effects volume", "Strong rumble", "Bot", "Bot level", "Unlock everything", "Xbox EO rules",
    "{X}", "{Y}", "{RB}", "{RT}", "{A}", "{B}", "{LB}", "{LT}", "{BACK}", "{L3}", "{R3}",
    "{X}", "{Y}", "{RB}", "{RT}", "{A}", "{B}", "{LB}", "{LT}", "{BACK}", "{L3}", "{R3}", "{START}", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Left stick", "Right stick",
    "Controls for", "Button icons", "Swap buttons", "DEFAULT BUTTONS",
    "Stick up", "Stick down", "Stick left", "Stick right", "X", "Y", "RB", "A", "B", "LB", "RT", "LT", "Start", "Back", "DEFAULT KEYS",
    "Your name", "Server address", "", "", "", "Servers found", "Search for servers", "Join the server", "Leave the room", "Firewall",
    "Play as", "Host's address", "Input delay", "Start",
    "Save every match", "", "", "", "", "", "", "", "", "", "", "Page",
    "On-screen controls", "Screen rotation", "Edit touch controls", "Report a problem", "Move to SD card", "Open border folder", "Remove textures", "Xbox Live", "Setup Insignia", "Microphone", "Microphone level", "Noise filter", "Voice volume",
    "SOUND", "GAMEPLAY", "SCREEN", "PICTURE", "BUTTON CONFIG", "YOU", "LOBBY SERVER", "ANOTHER PC", "SAVED MATCHES", "XBOX LIVE (INSIGNIA)",
    "Close menu", "Quit game" };
static const uint8_t KEY_ROW[KEY_ROWS] = { 16, 17, 18, 19, 10, 11, 12, 8, 9, 13, 15, 14, 4, 5 };   /* each line's row of the toolkit's key map */
static int is_section_row(int i) { return i >= IT_SEC_SOUND && i <= IT_SEC_LIVE; }
static int is_btn_row(int i) { return i >= IT_BTN0 && i <= IT_BTN_LAST; }
static int is_map_row(int i) { return i >= IT_MAP0 && i <= IT_MAP_LAST; }
static int s_cpage;                        /* CONTROLS: 0 AC-ISM's buttons, 1 EO-ISM's, 2 the sticks, the d-pad and START */
static int is_key_row(int i) { return i >= IT_KEY0 && i <= IT_KEY_LAST; }
static int is_rep_row(int i) { return i >= IT_REP0 && i <= IT_REP_LAST; }
static int is_srv_row(int i) { return i >= IT_SRV0 && i <= IT_SRV_LAST; }
static int is_text_row(int i) { return i == IT_NAME || i == IT_ADDR || i == IT_NADDR; }
static int is_button_row(int i) { return i == IT_BDEF || i == IT_KDEF || i == IT_NSTART || i == IT_FIND || i == IT_JOIN || i == IT_LEAVE || i == IT_FW || i == IT_LAYOUT || i == IT_REPORT || i == IT_STORAGE || i == IT_BORDERDIR || i == IT_TEXDEL || i == IT_LIVESET || (i == IT_HIRES && !pack_ok()); }

/* ---- REPLAYS: the matches that were saved (cvs2_replay.c) ---- */
#define REP_MAX 500
static ReplayInfo *s_rep;
static int s_nrep, s_rep_page, s_rep_serial = -1, s_rep_act, s_rep_armed;      /* act: 0 watch, 1 delete, chosen with left and right */
static int rep_pages(void) { return s_nrep ? (s_nrep + REP_ROWS - 1) / REP_ROWS : 1; }
static void rep_look(void)                       /* a file came or went, or the menu opened */
{
    if (s_rep_serial == cvs2_replay_serial() && s_rep) return;
    if (!s_rep && !(s_rep = (ReplayInfo *)calloc(REP_MAX, sizeof *s_rep))) return;
    s_rep_serial = cvs2_replay_serial(); s_nrep = cvs2_replay_list(s_rep, REP_MAX); s_rep_armed = 0;
    if (s_rep_page >= rep_pages()) s_rep_page = rep_pages() - 1;
}
static const ReplayInfo *rep_at(int i) { int k = s_rep_page * REP_ROWS + i - IT_REP0; return s_rep && is_rep_row(i) && k < s_nrep ? &s_rep[k] : NULL; }
static void rep_label(char *out, size_t n, const ReplayInfo *q)
{
    static const char *const MON[13] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char s[2][32]; int i;
    for (i = 0; i < 2; i++) snprintf(s[i], sizeof s[i], q->n[i] > 1 ? "%s +%d" : "%s", cvs2_fighter_name(q->team[i][0]), q->n[i] - 1);
    snprintf(out, n, "%d %s %02d:%02d   %s vs %s", q->when.wDay, MON[q->when.wMonth <= 12 ? q->when.wMonth : 0], q->when.wHour, q->when.wMinute, s[0], s[1]);
}
static void rep_side(char *out, size_t n, const ReplayInfo *q, int i)
{
    static const char *const GR[8] = { "C", "A", "P", "S", "N", "K", "EX1", "EX2" };
    int k; size_t l;
    snprintf(out, n, "%s", cvs2_fighter_name(q->team[i][0]));
    for (k = 1; k < q->n[i]; k++) { l = strlen(out); snprintf(out + l, n - l, ", %s", cvs2_fighter_name(q->team[i][k])); }
    l = strlen(out); snprintf(out + l, n - l, " (%s-Groove)%s", GR[q->groove[i] & 7], q->bots >> i & 1 ? ", played by the bot" : q->online && q->seat == i ? ", you" : "");
}

static int voice_ready(void) { return cvs2_live_ready() || cvs2_live_on(); }   /* (on without an identity: a test) */
/* The lines of the open tab, then Close and Quit. */
static volatile LONG s_tex_removing;                 /* 1: being deleted, 2: done, 3: done, but not all */
static DWORD s_tex_at;
static int tex_here(void)                            /* an installed pack or part of one; looked at twice a second */
{
    static int is; DWORD now = GetTickCount();
    if (s_tex_removing) return 1;
    if (!s_tex_at || now - s_tex_at > 500) { s_tex_at = now | 1; is = tj_state() == TJ_RUNNING ? 0 : tj_here(); }
    return is;
}
static int tab_rows(int *out)
{
    static const int game[] = { IT_SEC_SOUND, IT_MUSIC, IT_SFX, IT_SEC_GAME,
#ifdef __ANDROID__
                                IT_TOUCH, IT_TURN,
#endif
                                IT_EO, IT_RUMBLE, IT_BOT, IT_BOTLEVEL, IT_UNLOCK,
#ifdef __ANDROID__
                                IT_LAYOUT, IT_STORAGE,
#endif
                                IT_REPORT,
                                -1 };
    static const int video[] = { IT_SEC_SCREEN,
#ifndef __ANDROID__
                                 IT_FS, IT_WINSIZE,
#endif
                                 IT_STRETCH, IT_BORDER, IT_VSYNC,
                                 IT_SEC_PICTURE, IT_RES, IT_UP, IT_SPRITE, IT_SMOOTH, IT_SHARPEN, IT_HIRES, IT_AUTO, IT_TEXDEL,
#ifdef __ANDROID__
                                 IT_BORDERDIR,
#endif
                                 -1 };
    static const int direct[] = { IT_SEC_NET, IT_NMODE, IT_NADDR, IT_DELAY, IT_NSTART, IT_SEC_LIVE, IT_LIVE,
                                  IT_MIC, IT_MICVOL, IT_NOISE, IT_VOICEVOL,
#ifdef _WIN32
                                  IT_LIVESET,
#endif
                                  -1 };
    const int *r = s_tab == TAB_GAME ? game : s_tab == TAB_VIDEO ? video : s_tab == TAB_DIRECT ? direct : NULL;
    int n = 0, i;
    if (s_tab == TAB_REPLAYS) {
        rep_look(); out[n++] = IT_RSAVE; out[n++] = IT_SEC_REPLAYS;
        for (i = IT_REP0; i <= IT_REP_LAST; i++) if (rep_at(i)) out[n++] = i;
        if (rep_pages() > 1) out[n++] = IT_RPAGE;
    } else if (s_tab == TAB_ROOM) {
        int c = cvs2_find_count();
        out[n++] = IT_SEC_YOU; out[n++] = IT_NAME; out[n++] = IT_DELAY; out[n++] = IT_SEC_SERVER; out[n++] = IT_ADDR;
        if (cvs2_find_state() == 2 && c && !s_osk) {
            if (s_srv_top >= c) s_srv_top = 0;
            for (i = 0; i < SRV_ROWS && s_srv_top + i < c; i++) out[n++] = IT_SRV0 + i;
        } else out[n++] = IT_SEARCH;                /* how the search goes (with the keyboard open, how many) */
        out[n++] = IT_FIND; out[n++] = IT_JOIN;
        if (cvs2_room_active()) out[n++] = IT_LEAVE;
#ifdef _WIN32
        out[n++] = IT_FW;
#endif
    } else if (r) { for (; *r >= 0; r++) {
#ifdef __ANDROID__
        if (*r == IT_STORAGE && !port_storage_big()[0] && !port_storage_card()[0]) continue;      /* no card in the device */
#endif
        if (*r == IT_TEXDEL && !tex_here()) continue;
        out[n++] = *r; } }
    else if (s_tab == TAB_CONTROLS) {
        out[n++] = IT_CPAGE; out[n++] = IT_ICONS;
        for (i = 0; i < (s_cpage < 2 ? CVS2_PAD : 7); i++) out[n++] = (s_cpage == 0 ? IT_BTN0 : IT_MAP0 + (s_cpage == 1 ? MAP_EO : MAP_NAV)) + i;
        if (s_cpage == 2) out[n++] = IT_SWAP;
        out[n++] = IT_BDEF;
    }
    else for (i = IT_KEY0; i <= IT_KDEF; i++) out[n++] = i;
    out[n++] = IT_CLOSE;
    out[n++] = IT_QUIT;
    return n;
}

static char *text_of(int i, size_t *cap)            /* a text line's text and its size */
{
    if (i == IT_NAME) { *cap = sizeof s_name_txt; return s_name_txt; }
    if (i == IT_ADDR) { *cap = sizeof s_addr_txt; return s_addr_txt; }
    *cap = sizeof s_naddr_txt; return s_naddr_txt;
}
static void trimmed(const char *t, char *out, size_t n)   /* an address as typed, without spaces around it */
{
    size_t k;
    while (*t == ' ') t++;
    snprintf(out, n, "%s", t);
    for (k = strlen(out); k && out[k - 1] == ' '; k--) out[k - 1] = 0;
}

static const char *room_now(void) { return cvs2_room_active() ? cvs2_room_server() : NULL; }     /* the room this game is in, as typed */
static int addr_is_here(void) { char a[64]; trimmed(s_addr_txt, a, sizeof a); return room_now() && !_stricmp(room_now(), a); }
static int online(void) { return cvs2_net_session() || cvs2_room_active(); }

#ifdef __linux__                                    /* the port's renderer (port/src/render_gpu.c), Android too */
#define RES_N 4
#else
#define RES_N 3
#endif
static const char *const SET_RES[4] = { "Original", "Medium", "High", "Screen" };
static const char *const SET_OFFON[2] = { "Off", "On" };
static const char *const SET_SPRITE[4] = { "Off", "xBR", "OmniScale", "ScaleFX" };
static const char *const SET_LEVEL[3] = { "Off", "Low", "High" };
static const char *const SET_STRETCH[2] = { "Off (4:3)", "On (fills window)" };

/* The window's size, 1 to 4 times the console's 640 x 480: how large it may be here. */
static void window_rect(int k, RECT *r)
{
    SetRect(r, 0, 0, 640 * k, 480 * k);
    AdjustWindowRect(r, WS_OVERLAPPEDWINDOW, FALSE);
}
static RECT work_area(void)
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(xbox_fb_window(), MONITOR_DEFAULTTONEAREST), &mi)) SetRect(&mi.rcWork, 0, 0, 1920, 1080);
    return mi.rcWork;
}
static int window_sizes(void)
{
    RECT w = work_area(), r;
    int k;
    for (k = 1; k < 4; k++) { window_rect(k + 1, &r); if (r.right - r.left > w.right - w.left || r.bottom - r.top > w.bottom - w.top) break; }
    return k;
}
static int s_win_due;
static void window_apply(void)
{
    HWND h = xbox_fb_window();
    RECT w = work_area(), r;
    int cw, ch;
    s_win_due = h && xbox_fb_is_fullscreen();       /* then when it is a window again (fullscreen_changed) */
    if (!h || s_win_due) return;
    if (IsZoomed(h)) ShowWindow(h, SW_RESTORE);
    window_rect(s_winsize, &r);
    cw = r.right - r.left; ch = r.bottom - r.top;
    SetWindowPos(h, NULL, w.left + (w.right - w.left - cw) / 2, w.top + (w.bottom - w.top - ch) / 2, cw, ch, SWP_NOZORDER | SWP_NOACTIVATE);
}

static int set_count(int i)
{
    if (i == IT_RPAGE) return rep_pages();
    if (is_rep_row(i)) return 2;
    if (is_btn_row(i)) return CVS2_ACTIONS;
    if (is_map_row(i)) return cvs2_map_count(i - IT_MAP0);
    switch (i) {
    case IT_RES: return RES_N;
    case IT_CPAGE: return 3;
    case IT_ICONS: return 9;
    case IT_SPRITE: case IT_SWAP: return 4;
    case IT_SMOOTH: case IT_SHARPEN: return s_sprite ? 3 : 0;
    case IT_RSAVE: case IT_UP: case IT_FS: case IT_STRETCH: case IT_VSYNC: case IT_AUTO: case IT_RUMBLE: case IT_BOT: case IT_TOUCH: case IT_TURN: return 2;
    case IT_HIRES: return pack_ok() ? 2 : 0;      /* no pack: a button that downloads it */
    case IT_UNLOCK: case IT_EO: return online() ? 0 : 2;
    case IT_LIVE: return cvs2_live_ready() ? 2 : 0;
    case IT_MIC: return voice_ready() ? 3 : 0;
    case IT_MICVOL: return voice_ready() && cvs2_voice(0) ? 21 : 0;   /* 0-200 % in steps of 10 */
    case IT_NOISE: return voice_ready() && cvs2_voice(0) ? 4 : 0;
    case IT_VOICEVOL: return voice_ready() ? 21 : 0;
    case IT_WINSIZE: return window_sizes();
    case IT_BOTLEVEL: return 10;
    case IT_BORDER: return s_stretch ? 0 : cvs2_border_count() + 1;   /* None, then each picture */
    case IT_DELAY: return 10;                                           /* automatic, then 0-8 frames */
    case IT_MUSIC: case IT_SFX: return 21;                              /* 0-100 % in steps of 5 */
    case IT_NMODE: return online() ? 0 : 2;                  /* host, join */
    }
    return 0;
}

static int set_get(int i)
{
    if (is_btn_row(i)) { uint8_t c[CVS2_PAD]; cvs2_pad_mine(c); return c[i - IT_BTN0]; }
    if (is_map_row(i)) return cvs2_map(i - IT_MAP0);
    switch (i) {
    case IT_RES: return s_scale - 1;
    case IT_UP: return s_upscaling;
    case IT_SPRITE: return s_sprite;
    case IT_SMOOTH: return s_smooth;
    case IT_SHARPEN: return s_sharpen;
    case IT_HIRES: return s_hires;
    case IT_AUTO: return s_auto;
    case IT_FS: return xbox_fb_is_fullscreen() ? 1 : 0;
    case IT_WINSIZE: { int n = window_sizes(); return (s_winsize > n ? n : s_winsize) - 1; }
    case IT_STRETCH: return s_stretch;
    case IT_VSYNC: return s_vsync;
    case IT_RUMBLE: return cvs2_rumble_strong();
    case IT_BOT: return cvs2_bot_on();
    case IT_BOTLEVEL: return cvs2_bot_level() - 1;
    case IT_CPAGE: return s_cpage;
    case IT_ICONS: return cvs2_prompt_forced();
    case IT_SWAP: return cvs2_face_swap();
    case IT_UNLOCK: return cvs2_unlock_on();
    case IT_EO: return cvs2_eo_rules_on();
    case IT_LIVE: return cvs2_ini_int("insignia", "on", 1) != 0;
    case IT_MIC: return cvs2_voice(0);
    case IT_MICVOL: return (cvs2_voice(1) + 5) / 10;
    case IT_NOISE: return cvs2_voice(2);
    case IT_VOICEVOL: return (cvs2_voice(3) + 5) / 10;
    case IT_BORDER: return cvs2_border_current() + 1;
    case IT_MUSIC: case IT_SFX: return (cvs2_volume(i == IT_SFX) + 2) / 5;
    case IT_DELAY: {
        char d[16];
        if (cvs2_net_session()) return cvs2_net_delay_auto() ? 0 : cvs2_net_delay() > 8 ? 9 : cvs2_net_delay() + 1;
        cvs2_ini_str("netplay", "delay", "auto", d, sizeof d);
        return d[0] < '0' || d[0] > '9' ? 0 : atoi(d) > 8 ? 9 : atoi(d) + 1;
    }
    case IT_NMODE: return s_nmode;
    case IT_RSAVE: return cvs2_replay_saving();
#ifdef __ANDROID__
    case IT_TOUCH: return port_touch_setting();
    case IT_TURN: return port_turn_setting();
#endif
    case IT_RPAGE: return s_rep_page;
    }
    return 0;
}

const char *cvs2_key_name(int vk)
{
    static char t[40];
#ifdef _WIN32
    UINT sc;
#endif
    switch (vk) {
    case VK_UP: return "Up arrow"; case VK_DOWN: return "Down arrow"; case VK_LEFT: return "Left arrow"; case VK_RIGHT: return "Right arrow";
    case VK_LSHIFT: return "Left Shift"; case VK_RSHIFT: return "Right Shift"; case VK_LCONTROL: return "Left Ctrl"; case VK_RCONTROL: return "Right Ctrl";
    }
#ifndef _WIN32
    { extern int port_key_name(int vk, char *out, size_t n); if (!port_key_name(vk, t, sizeof t)) snprintf(t, sizeof t, "Key %d", vk); }
#else
    sc = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
    if (vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_DIVIDE) sc |= 0x100;
    if (!sc || !GetKeyNameTextA((LONG)(sc << 16), t, sizeof t)) snprintf(t, sizeof t, "Key %d", vk);
#endif
    return t;
}

static const char *set_text(int i)
{
    static char t[96];
    int v = set_get(i);
    if (is_btn_row(i)) return cvs2_action_name[v];
    if (is_rep_row(i)) return i != s_sel ? "" : s_rep_armed ? (s_rep_act ? "Again: delete" : "Again: watch") : s_rep_act ? "Delete" : "Watch";
    if (is_map_row(i)) {                             /* as the pad in use calls it */
        static const char *const NAV[7] = { "Start", "Back", "Up", "Down", "Left", "Right", "None" }, *const ST[4] = { "Left stick", "Right stick", "D-pad", "None" };
        int k = i - IT_MAP0;
        if (k >= MAP_STICK) return ST[v];
        if (k >= MAP_NAV) { const char *w = v < 2 ? ui_prompt_word(v ? "BACK" : "START", cvs2_prompt_pad_style()) : NULL; return w ? w : NAV[v]; }
        return cvs2_eo_name[v];
    }
    if (is_key_row(i)) return s_capture == i ? "Press a key..." : cvs2_key_name(cvs2_key(KEY_ROW[i - IT_KEY0]));
    switch (i) {
    case IT_RES: return SET_RES[v];
    case IT_SPRITE: return SET_SPRITE[v];
    case IT_SMOOTH: case IT_SHARPEN: return s_sprite ? SET_LEVEL[v] : "Needs a sprite filter";
    case IT_STRETCH: return SET_STRETCH[v];
    case IT_WINSIZE: snprintf(t, sizeof t, "%d x %d", 640 * (v + 1), 480 * (v + 1)); return t;
    case IT_RPAGE: snprintf(t, sizeof t, "%d of %d", v + 1, rep_pages()); return t;
    case IT_RSAVE: case IT_UP: case IT_FS: case IT_VSYNC: case IT_RUMBLE: case IT_UNLOCK: case IT_EO: case IT_TOUCH: return SET_OFFON[v];
    case IT_HIRES:
        if (pack_ok()) return SET_OFFON[v];
        {   /* short enough for the line; the hint under the menu has the rest */
            static char t[48]; int st = tj_state();
            if (st == TJ_RUNNING) { tj_short(t, sizeof t); return t; }
            return st == TJ_FAILED ? "Retry download" : st == TJ_STOPPED ? "Resume download" : "Get hi-res textures";
        }
    case IT_TEXDEL: return s_tex_removing ? "Removing..." : s_start_armed && s_sel == i ? "Press again to remove" : "Remove textures";
#ifdef __ANDROID__
    case IT_STORAGE: return s_start_armed && s_sel == i ? "Press again to start" : port_storage_big()[0] ? "Move to built-in storage" : "Move to SD card";
#endif
    case IT_TURN: return v ? "Auto" : "Landscape";
    case IT_MIC: { static const char *const M[3] = { "Off", "Always on", "Push to talk" }; return voice_ready() ? M[v] : "Not set up"; }
    case IT_NOISE: { static const char *const M[4] = { "Off", "Low", "Medium", "High" }; return voice_ready() && cvs2_voice(0) ? M[v] : "Microphone is off"; }
    case IT_MICVOL: if (!voice_ready() || !cvs2_voice(0)) return "Microphone is off"; snprintf(t, sizeof t, "%d%%", v * 10); return t;
    case IT_VOICEVOL: if (!voice_ready()) return "Not set up"; if (!v) return "Off"; snprintf(t, sizeof t, "%d%%", v * 10); return t;
    case IT_LIVE:
        if (!cvs2_live_ready()) return "Not set up";
        if (online()) return v ? "On (not in a room)" : "Off";
        return v == cvs2_live_on() ? SET_OFFON[v] : v ? "On from the next start" : "Off from the next start";
    case IT_BOT: return cvs2_net_session() ? "Not online" : SET_OFFON[v];
    case IT_BOTLEVEL: snprintf(t, sizeof t, "%d of 10", v + 1); return t;
    case IT_AUTO: return !v ? "Off" : s_auto_on && s_auto_level ? "On (turned down now)" : "On";
    case IT_BORDER: return s_stretch ? "Stretch image is on" : !cvs2_border_count() ? "None (add pictures)" : cvs2_border_name(v - 1);
    case IT_CPAGE: { static const char *const P[3] = { "AC-ISM", "EO-ISM", "Sticks and D-pad" }; return P[v]; }
    case IT_ICONS: { static const char *const K[9] = { "Auto", "Keyboard", "Xbox", "Xbox 360", "PlayStation 4", "PlayStation 5", "Nintendo Pro", "Joy-Con", "Retro" }; return K[v % 9]; }
    case IT_SWAP: { static const char *const SW[4] = { "Off", "A and B", "X and Y", "A and B, X and Y" }; return SW[v & 3]; }
    case IT_DELAY: {
        int d = v - 1;
        if (v == 0) {
            if (!cvs2_net_session()) return "Auto (from the ping)";
            snprintf(t, sizeof t, "Auto: %d (ping %d ms)", cvs2_net_delay(), cvs2_net_ping());
        } else if (d) snprintf(t, sizeof t, "%d frame%s (%d ms)", d, d == 1 ? "" : "s", (d * 1000 + 30) / 60);
        else snprintf(t, sizeof t, "None");
        return t;
    }
    case IT_NAME: case IT_ADDR: case IT_NADDR: {
        size_t cap; const char *x = text_of(i, &cap);
        if (s_sel == i) snprintf(t, sizeof t, "%s_", x);                       /* the caret: type here */
        else snprintf(t, sizeof t, "%s", x[0] ? x : i == IT_NAME ? "(type a name)" : i == IT_ADDR ? "(type it, or search)" : "(type the host's IP)");
        return t;
    }
    case IT_SEARCH: {
        int st = cvs2_find_state(), n = cvs2_find_count();
        if (st == 1) return "Searching...";
        if (st == 0) return "Not searched yet";
        if (!n) return "None found";
        snprintf(t, sizeof t, "%d found", n);
        return t;
    }
    case IT_FIND: return cvs2_find_state() == 1 ? "Searching..." : "Search for servers";
    case IT_FW: return cvs2_fw_state() == FW_OPEN ? "Firewall is open" : cvs2_fw_state() == FW_ASKING ? "Answer Windows..." : cvs2_fw_busy() ? "Checking firewall..." : "Open the firewall";
    case IT_JOIN: {
        char a[64];
        trimmed(s_addr_txt, a, sizeof a);
        return !a[0] ? "Type or search first" : addr_is_here() ? "You are in this room" : s_start_armed && s_sel == i ? "Press again to join" : "Join now";
    }
    case IT_LEAVE: return s_start_armed && s_sel == i ? "Press again to leave" : "Leave the room";
    case IT_NMODE:
        if (cvs2_net_session()) { cvs2_net_status(t, sizeof t); return t; }
        return v ? "Player 2: join a host" : "Player 1: host";
    case IT_NSTART: {
        char a[64];
        if (cvs2_room_active()) return "Leave the room first";
        if (cvs2_net_session()) return s_start_armed ? "Press again to end it" : "End the session";
        if (s_start_armed) return "Press again: restarts";
        if (s_nmode == 0) return "Host a match";
        trimmed(s_naddr_txt, a, sizeof a);
        return a[0] ? "Join the host" : "Type the address first";
    }
    }
    return "";
}

static void set_put(int i, int v)
{
    if (is_btn_row(i)) { uint8_t c[CVS2_PAD]; cvs2_pad_mine(c); c[i - IT_BTN0] = (uint8_t)v; cvs2_pad_set(c); return; }
    if (is_map_row(i)) { cvs2_map_set(i - IT_MAP0, v); return; }
    switch (i) {
    case IT_RES: s_scale = v + 1; cfg_put("resolution_scale", s_scale); break;
    case IT_UP: s_upscaling = v; cfg_put("upscaling", v); break;
    case IT_SPRITE: s_sprite = v; cfg_put("sprite_filter", v); break;
    case IT_SMOOTH: s_smooth = v; cfg_put("sprite_smoothing", v); break;
    case IT_SHARPEN: s_sharpen = v; cfg_put("sprite_sharpen", v); break;
    case IT_VSYNC: s_vsync = v; cfg_put("vsync", v); break;
    case IT_HIRES: s_hires = v; cfg_put("hires_textures", v); break;
    case IT_FS: xbox_fb_toggle_fullscreen(); break;
    case IT_WINSIZE: s_winsize = v + 1; cfg_put("window_scale", s_winsize); window_apply(); break;
    case IT_STRETCH: s_stretch = v; cfg_put("stretch", v); gpu_present_set_stretch(v); break;
    case IT_AUTO: s_auto = v; cfg_put("online_auto", v); break;
    case IT_RUMBLE: cvs2_rumble_strong_set(v); break;
    case IT_BOT: cvs2_bot_set(v); break;
    case IT_BOTLEVEL: cvs2_bot_level_set(v + 1); cvs2_ini_put("bot", "level", v + 1); break;
    case IT_CPAGE: s_cpage = v; break;
    case IT_ICONS: cvs2_prompt_force(v); break;
    case IT_SWAP: cvs2_face_swap_set(v); break;
    case IT_UNLOCK: cvs2_unlock_set(v); break;
    case IT_EO: cvs2_eo_rules_set(v); break;
    case IT_LIVE: cvs2_ini_put("insignia", "on", v); break;
    case IT_MIC: cvs2_voice_set(0, v); break;
    case IT_MICVOL: cvs2_voice_set(1, v * 10); break;
    case IT_NOISE: cvs2_voice_set(2, v); break;
    case IT_VOICEVOL: cvs2_voice_set(3, v * 10); break;
    case IT_BORDER: cvs2_border_select(v - 1); break;
    case IT_MUSIC: case IT_SFX: cvs2_volume_set(i == IT_SFX, v * 5); break;
    case IT_DELAY: {
        char d[16];
        if (v == 0) snprintf(d, sizeof d, "auto"); else snprintf(d, sizeof d, "%d", v - 1);
        cvs2_ini_put_str("netplay", "delay", d);
        if (cvs2_net_session()) cvs2_net_delay_set(v - 1);
        break;
    }
    case IT_RSAVE: cvs2_replay_saving_set(v); break;
#ifdef __ANDROID__
    case IT_TOUCH: port_touch_set(v); break;
    case IT_TURN: port_turn_set(v); break;
#endif
    case IT_RPAGE: s_rep_page = v; break;
    case IT_NMODE: s_nmode = v; s_start_armed = 0; cvs2_ini_put_str("netplay", "role", v ? "join" : "host"); break;
    }
    if (i <= IT_HIRES) s_auto_level = 0;            /* another picture: the online step is found again from it */
    if (i <= IT_HIRES || i == IT_AUTO) video_send();
}

/* ---- the on-screen keyboard (a controller's way to type) ------------------- */

#define OSK_ROWS 5
#define OSK_COLS 10
static const char *const OSK_KEYS[4] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._:" };
enum { OSK_SHIFT = -1, OSK_SPACE = -2, OSK_DEL = -3, OSK_DONE = -4 };

/* The last row: Shift (columns 0-2), Space (3-5), Delete (6-7), Done (8-9). */
static int osk_group(int c) { return c < 3 ? 0 : c < 6 ? 3 : c < 8 ? 6 : 8; }
static int osk_group_end(int c) { return c < 3 ? 3 : c < 6 ? 6 : c < 8 ? 8 : 10; }
static int osk_key(int r, int c)
{
    if (r < 4) return OSK_KEYS[r][c];
    c = osk_group(c);
    return c == 0 ? OSK_SHIFT : c == 3 ? OSK_SPACE : c == 6 ? OSK_DEL : OSK_DONE;
}

static void osk_move(int dx, int dy)
{
    if (dy) {
        s_osk_r = (s_osk_r + dy + OSK_ROWS) % OSK_ROWS;
        if (s_osk_r == 4) s_osk_c = osk_group(s_osk_c);
    }
    if (dx) {
        if (s_osk_r == 4) s_osk_c = dx > 0 ? osk_group_end(s_osk_c) % OSK_COLS : osk_group((s_osk_c + OSK_COLS - 1) % OSK_COLS);
        else s_osk_c = (s_osk_c + dx + OSK_COLS) % OSK_COLS;
    }
}

/* ---- drawing --------------------------------------------------------------- */

typedef struct { HDC sdc, mdc; HBITMAP bm; HGDIOBJ oldbm; uint32_t *px; int cw, ch; POINT o; } Canvas;

/* Where things were drawn, in the overlay window's coordinates, for the mouse. */
typedef struct { RECT r, l, rr; int it; } Hit;
static Hit  s_hit[SET_ITEMS];
static int  s_nhit;
static RECT s_vol_bar[2];                           /* the two volume bars, for the mouse */
static RECT s_tab_r[NTABS], s_btn_r[2], s_quit_r[2], s_osk_rc[OSK_ROWS][OSK_COLS];
static int  s_hover = -1, s_hover_tab = -1, s_hover_btn = -1, s_hover_key = -1, s_mouse_in;

/* Over the game. In a room the game is a child of the room's window, which keeps it just past its own right edge while the
 * lobby's screen covers it (place_game, cvs2_room.c): then over the place the game comes back to, the window's top left. */
static void game_origin(HWND game, POINT *o)
{
    HWND up = (GetWindowLongPtrA(game, GWL_STYLE) & WS_CHILD) ? GetParent(game) : NULL; RECT pr; POINT p = { 0, 0 };
    o->x = o->y = 0; ClientToScreen(game, o);
    if (up && GetClientRect(up, &pr) && ClientToScreen(up, &p) && o->x >= p.x + pr.right) *o = p;
}

static int canvas_begin(Canvas *c)
{
    RECT cr;
    BITMAPINFO bi;
    void *bits = NULL;
    HWND game = xbox_fb_window();
    int i;

    c->o.x = c->o.y = 0;
    if (!s_win || !game || IsIconic(game))
        return 0;
    GetClientRect(game, &cr);
    game_origin(game, &c->o);
    c->cw = cr.right; c->ch = cr.bottom;
    if (c->cw <= 0 || c->ch <= 0)
        return 0;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = c->cw; bi.bmiHeader.biHeight = -c->ch;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    c->sdc = GetDC(NULL);
    c->mdc = CreateCompatibleDC(c->sdc);
    c->bm = CreateDIBSection(c->sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!c->bm || !bits) {
        if (c->bm) DeleteObject(c->bm);
        DeleteDC(c->mdc);
        ReleaseDC(NULL, c->sdc);
        return 0;
    }
    c->oldbm = SelectObject(c->mdc, c->bm);
    c->px = (uint32_t *)bits;
    for (i = 0; i < c->cw * c->ch; i++)
        c->px[i] = 0x96000000u;                     /* dim: black, alpha 150 */
    SetBkMode(c->mdc, TRANSPARENT);
    return 1;
}

static void canvas_end(Canvas *c, int dx, int dy, int dw, int dh)
{
    BLENDFUNCTION bf;
    POINT p0 = { 0, 0 };
    SIZE sz;
    int x, y;

    GdiFlush();
    for (y = dy; y < dy + dh; y++)                  /* the dialog itself is opaque */
        for (x = dx; x < dx + dw; x++)
            if (dw == c->cw || !ui_outside(x - dx, y - dy, dw, dh)) c->px[(size_t)y * c->cw + x] |= 0xFF000000u;
            else c->px[(size_t)y * c->cw + x] = 0x96000000u;      /* its cut corners */
    bf.BlendOp = AC_SRC_OVER; bf.BlendFlags = 0; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    sz.cx = c->cw; sz.cy = c->ch;
    UpdateLayeredWindow(s_win, c->sdc, &c->o, &sz, c->mdc, &p0, 0, &bf, ULW_ALPHA);
    s_cw = c->cw; s_ch = c->ch; s_ox = c->o.x; s_oy = c->o.y;
    SelectObject(c->mdc, c->oldbm);
    DeleteObject(c->bm);
    DeleteDC(c->mdc);
    ReleaseDC(NULL, c->sdc);
}

/* Laid out at a base size and scaled to the game window, so every line fits a 640x480 window too. Settings at the left, what the
 * chosen one does at the right. */
#define SET_BASE_W 880
#define SET_BASE_H 676
#define SET_ROWS_W 566                   /* the settings; the panel beside them takes the rest */
#define SET_MARGIN 28
#define ROW_PITCH 31                     /* a settings line and the gap under it */
#define QUIT_BASE_W 600
#define QUIT_BASE_H 226
#define STRIP_TEXT "CAPCOM VS. SNK 2 EO"

static float fit_scale(const Canvas *c, int bw, int bh)
{
    float sx = c->cw * 0.95f / bw, sy = c->ch * 0.95f / bh;
    return sx < sy ? sx : sy;
}

static int row_disabled(int i)
{
    char a[64];
    if (is_section_row(i)) return 1;                /* a heading: never chosen */
    if (is_rep_row(i)) return online();
    switch (i) {
    case IT_SMOOTH: case IT_SHARPEN: return !s_sprite;
    case IT_BORDER: return s_stretch || !cvs2_border_count();
    case IT_HIRES: return !pack_ok() && online();        /* no download beside a match */
    case IT_BOT: case IT_UNLOCK: case IT_EO: case IT_NMODE: case IT_STORAGE: return online();
    case IT_FW: return cvs2_fw_state() == FW_OPEN || cvs2_fw_busy();
    case IT_FIND: return cvs2_find_state() == 1;
    case IT_JOIN: trimmed(s_addr_txt, a, sizeof a); return !a[0] || addr_is_here();
    case IT_NADDR: return online() || s_nmode == 0;
    case IT_NSTART:
        if (cvs2_room_active()) return 1;
        if (cvs2_net_session() || s_nmode == 0) return 0;
        trimmed(s_naddr_txt, a, sizeof a);
        return !a[0];
    }
    return 0;
}

/* The chosen line is still on the tab and can be chosen: else the tab's first that can. */
static void fix_sel(void)
{
    int rows[SET_ITEMS], n = tab_rows(rows), k;
    for (k = 0; k < n; k++) if (rows[k] == s_sel && !row_disabled(s_sel)) return;
    for (k = 0; k < n && row_disabled(rows[k]); k++) {}
    s_sel = rows[k < n ? k : 0];
    s_start_armed = 0;
    if (!is_text_row(s_sel)) s_osk = 0;
}

static void draw_osk(Canvas *c, const UiFonts *f, int x0, int x1, int top, int bottom)
{
    int gap = ui_px(f, 4), kh = (bottom - top - 4 * gap) / OSK_ROWS, kw = (x1 - x0 - 9 * gap) / OSK_COLS, r, col;
    if (kh > ui_px(f, 34)) kh = ui_px(f, 34);
    top = bottom - (OSK_ROWS * kh + 4 * gap);
    for (r = 0; r < OSK_ROWS; r++)
        for (col = 0; col < OSK_COLS; col++) {
            RECT k;
            char lab[16];
            int key = osk_key(r, col), sel, hot, c0 = r == 4 ? osk_group(col) : col, c1 = r == 4 ? osk_group_end(col) : col + 1;
            SetRect(&k, x0 + c0 * (kw + gap), top + r * (kh + gap), x0 + c1 * (kw + gap) - gap, top + r * (kh + gap) + kh);
            s_osk_rc[r][col] = k;
            if (r == 4 && col != c0) continue;      /* one key for the group */
            sel = s_osk_r == r && (r == 4 ? osk_group(s_osk_c) == c0 : s_osk_c == col);
            hot = s_hover_key == r * OSK_COLS + c0;
            if (key > 0) snprintf(lab, sizeof lab, "%c", s_osk_shift && key >= 'a' && key <= 'z' ? key - 32 : key);
            else snprintf(lab, sizeof lab, "%s", key == OSK_SHIFT ? (s_osk_shift ? "SHIFT ON" : "SHIFT")
                                               : key == OSK_SPACE ? "SPACE" : key == OSK_DEL ? "DELETE" : "DONE");
            ui_cell(c->mdc, f, &k, lab, sel, hot);
        }
}

static void settings_hint(char *msg, size_t n)
{
    int kb = cvs2_prompt_style() == PR_KEYS, net = online(); const char *here = room_now(); char who[120] = "";
    const char *ok = kb ? "{k:Enter}" : "{A}", *tabs = kb ? "{k:Tab}" : "{LB} {RB}";
    if (here) snprintf(who, sizeof who, "You are in the room at %s. ", here);
    if (s_osk) {
        snprintf(msg, n, kb ? "On-screen keyboard: click the keys, or type. {k:Enter} done."
                            : "On-screen keyboard: {A} types, {B} deletes, {START} done.");
        return;
    }
    if (is_map_row(s_sel)) {
        int k = s_sel - IT_MAP0;
        if (k >= MAP_STICK) snprintf(msg, n, "What this stick works as, everywhere in the game. EO-ISM moves with the left stick and does special moves with the right one.");
        else if (k >= MAP_NAV) snprintf(msg, n, "What this control works as, everywhere in the game. This menu keeps its own controls, so you can always change it back.");
        else snprintf(msg, n, "What this button does in fights with EO-ISM controls, for controller 1. By pressure: how far you press a trigger makes it light, medium or heavy. Special: that way on the right stick.");
        return;
    }
    if (is_btn_row(s_sel)) {
        snprintf(msg, n, "What this button does in fights with AC-ISM controls, for controller 1. Each button has its own action, and two may have the same. "
                 "EO-ISM, the right-stick controls, has its own page here.");
        return;
    }
    if (is_key_row(s_sel)) {
        if (s_capture == s_sel) snprintf(msg, n, "Press the key for %s. {k:Esc} cancels. A control that had this key gets the old one.", SET_LABEL[s_sel]);
        else snprintf(msg, n, "%s, then press the key for this control. The arrow keys move, and %s.", ok,
                      cvs2_key(20) == 'I' && cvs2_key(21) == 'K' && cvs2_key(22) == 'J' && cvs2_key(23) == 'L' ? "I J K L the right stick (EO-ISM's special moves)"
                      : "the right stick's keys are in settings.ini");
        return;
    }
    if (is_rep_row(s_sel)) {
        const ReplayInfo *q = rep_at(s_sel); char a[140], b[140];
        if (!q) return;
        rep_side(a, sizeof a, q, 0); rep_side(b, sizeof b, q, 1);
        snprintf(msg, n, "1P  %s\n2P  %s\n\n%s, %u:%02u%s\n\n%s: %s. Left/Right: %s.%s", a, b, q->winner == 0 ? "1P won" : q->winner == 1 ? "2P won" : "A draw",
                 q->frames / 3600, q->frames / 60 % 60, q->online ? ", online" : "", ok, s_rep_act ? "delete it (to the recycle bin)" : "watch it", s_rep_act ? "watch" : "delete", s_rep_act ? "" : " A game in progress ends.");
        return;
    }
    if (is_srv_row(s_sel)) {
        snprintf(msg, n, "%s%s or a click puts this server in the address line; then Join now.%s", who, ok, cvs2_find_count() > SRV_ROWS ? " Left/Right: more servers." : "");
        return;
    }
    switch (s_sel) {
    case IT_NAME: snprintf(msg, n, kb ? "%sThe name others see in a room. Type it ({k:Backspace} deletes); click it again for the on-screen keyboard."
                                      : "%sThe name others see in a room. {A}: the on-screen keyboard.", who); return;
    case IT_ADDR: snprintf(msg, n, "%sThe server's address: an IP address or a name, with :port if it is not %d. %s", who, LOBBY_PORT,
                           kb ? "Type it, or let Search fill it in." : "{A}: the on-screen keyboard; or let Search fill it in."); return;
    case IT_SEARCH: case IT_FIND:
        if (cvs2_find_state() == 2 && !cvs2_find_count())
            snprintf(msg, n, "%sNo server answered. One on the internet, or behind a firewall that blocks UDP port %d, is not found: type its address above.", who, LOBBY_PORT);
        else snprintf(msg, n, "%sLooks for servers on your home network and VPNs (Tailscale, ZeroTier, Hamachi, Radmin) and fills in the address.", who);
        return;
    case IT_JOIN: snprintf(msg, n, "%s%s twice to join: the game starts again in the server's room, where you wait your turn, chat, watch and play.", who, ok); return;
    case IT_LEAVE: snprintf(msg, n, "%s%s twice to leave the room; the game starts again on its own.", who, ok); return;
    case IT_FW:
        switch (cvs2_fw_state()) {
        case FW_OPEN: snprintf(msg, n, "Windows Firewall lets other players reach this game on every network, VPNs included."); break;
        case FW_ASKING: snprintf(msg, n, "Windows is asking whether the game may change the firewall: answer Yes (it may be behind this window, on the taskbar)."); break;
        case FW_DECLINED: snprintf(msg, n, "Windows was told no: the firewall is as it was. Press again to be asked again."); break;
        case FW_FAILED: snprintf(msg, n, "The firewall could not be changed (another security program may run it): let the game in there, TCP and UDP."); break;
        default: snprintf(msg, n, "Lets other players reach this game through Windows Firewall on every network, VPNs included (Windows often treats those as "
                                  "\"Public\" and keeps them closed). Windows asks you first."); break;
        }
        return;
    case IT_LIVE:
        if (!cvs2_live_ready()) snprintf(msg, n, "The game's own Xbox Live menu, on Insignia, against real consoles too. It needs your own Xbox console's identity and an Insignia account: %s",
#ifdef _WIN32
                                          "Setup Insignia puts them here.");
#else
                                          "Setup Insignia on a Windows PC makes them; docs/INSIGNIA.md says where they go.");
#endif
        else snprintf(msg, n, "The game's own Xbox Live menu, on Insignia, against real consoles too. It plays as the console does: no rollback, and the bot stays out. "
                      "One console can be signed in on one device at a time. Rooms and direct matches do not use it.");
        return;
    case IT_MIC: snprintf(msg, n, "Voice chat in Xbox Live matches, as with the console's headset. Off: the microphone stays closed. Push to talk: hold a stick pressed in"
#ifdef __ANDROID__
                          " on a controller (with touch controls choose Always on)."
#else
                          ", or Shift or Ctrl on the keyboard."
#endif
                          " The game's own Voice Masking menu changes how you sound."); return;
    case IT_MICVOL: snprintf(msg, n, "How loud the others hear you. Quiet and loud voices are evened out already, so 100%% is right for most."); return;
    case IT_NOISE: snprintf(msg, n, "Keeps fans, keys and breathing out between your words. Lower it if the starts of words are cut off."); return;
    case IT_VOICEVOL: snprintf(msg, n, "How loud you hear the other player in Xbox Live matches."); return;
    case IT_LIVESET: snprintf(msg, n, "Opens a window that puts your Xbox console's identity and your Insignia account into this game. Start the game again afterwards."); return;
    case IT_RSAVE: snprintf(msg, n, "Every match of VS Mode, here or against another PC, is kept as a small file in data\\replays, and you can watch it from this list. "
                                    "%s", net ? "In a session the list is for looking only." : s_nrep ? "" : "None is saved yet."); return;
    case IT_RPAGE: snprintf(msg, n, "%d matches are saved. Left/Right: newer and older ones.", s_nrep); return;
    case IT_MUSIC: case IT_SFX:
        snprintf(msg, n, "%s Left/Right: steps of 5%%; click or drag the bar. %s", s_sel == IT_MUSIC
                 ? "How loud the music is, from off to full; effects and voices stay as they are."
                 : "How loud the effects and voices are, from off to full; the music stays as it is.",
                 net ? "Heard at once." : "The game is paused while this menu is open: you hear the change when it closes.");
        return;
    case IT_TOUCH: snprintf(msg, n, "The stick and buttons on the touch screen. Off: for a controller. Touch the screen and the MENU button comes up, then fades away."); return;
    case IT_TURN: snprintf(msg, n, "Auto: the game starts sideways, then turns with the device. Landscape: it always stays sideways."); return;
    case IT_LAYOUT: snprintf(msg, n, "%s%s to arrange the stick and buttons on the touch screen: move them, change their size, remove or add any. Landscape and portrait each keep their own.", who, ok); return;
    case IT_REPORT:
#ifdef __ANDROID__
        snprintf(msg, n, "%s%s to put the game's last logs in one file and pick where to send it. Player names, room addresses and private settings are left out. Nothing is sent until you choose.", who, ok);
#else
        if (!cvs2_report_text(msg, n))
            snprintf(msg, n, "%s%s to put the game's last logs in one file. Its folder opens, and the project's page to write on and drag the file into. Player names, room addresses and private settings are left out, and nothing is sent until you send it.", who, ok);
#endif
        return;
    case IT_BORDERDIR: snprintf(msg, n, "%s%s to open the borders folder in Android's Files app: put your own pictures there (png, jpg), then pick one at Border.", who, ok); return;
    case IT_RUMBLE: snprintf(msg, n, "Hits are felt more: both motors of the controller at the stronger level. The game's own Vibration option must be on."); return;
    case IT_BOT: snprintf(msg, n, "%s", net ? "The bot does not play in an online session."
                 : "The port's own bot plays instead of the game's CPU; in Versus and Training it plays player 2. {k:F10} does the same."); return;
    case IT_BOTLEVEL: snprintf(msg, n, "How good the bot is: how soon it reacts, how often it guards, punishes and combos."); return;
    case IT_UNLOCK: snprintf(msg, n, "%s", net ? "Both players start a session with the same setting: it cannot change during one."
                 : "Shin Akuma, God Rugal, Groove Edit, Extra Option and the boss battle, without earning them. Your save keeps what you earned. "
                   "The game's menus show it when you next open them. {k:F9} does the same."); return;
    case IT_EO: snprintf(msg, n, "%s", net ? "Both players start a session with the same fight rules: they cannot change during one."
                 : "Off: fights play like the Dreamcast version, the one tournaments use. On: like this game on the Xbox (EO), with its changes to rolls, "
                   "grooves and characters. From the next match. Xbox Live always plays the Xbox rules."); return;
    case IT_FS: snprintf(msg, n, "The whole screen, or a window. {k:F11} or {k:Alt+Enter} does the same."); return;
    case IT_STRETCH: snprintf(msg, n, "Off: the picture keeps the game's 4:3 shape, with a border beside it on a wide screen. On: it fills the window, wider than it was drawn."); return;
    case IT_RES: snprintf(msg, n, "How finely the picture is drawn: at the console's size, or at two or three times it. Stages and effects get sharper; a slow graphics card gets more to do. "
                                  "It changes when this menu closes."); return;
    case IT_SPRITE: snprintf(msg, n, "Smooths the edges of the hand-drawn fighters. xBR keeps them round, OmniScale keeps them crisp, ScaleFX is the finest and the slowest. "
                                     "It changes when this menu closes."); return;
    case IT_SMOOTH: snprintf(msg, n, "Softens what the sprite filter leaves rough."); return;
    case IT_SHARPEN: snprintf(msg, n, "Makes the fighters' lines clearer after the sprite filter."); return;
    case IT_HIRES: {
        char line[220]; int st = tj_state();
        if (pack_ok()) { snprintf(msg, n, "Uses the high-resolution pictures that are installed."); return; }
        tj_text(line, sizeof line);
        if (st == TJ_IDLE) snprintf(msg, n, "The hi-res textures are not installed. %s%s downloads them (%d MB) and installs them while you play.", who, ok, tj_mb());
        else if (st == TJ_RUNNING) snprintf(msg, n, "Hi-res textures: %s. It carries on while you play; %s%s stops it, and what has come so far is kept.", line, who, ok);
        else snprintf(msg, n, "Hi-res textures: %s", line);
        return; }
    case IT_TEXDEL: snprintf(msg, n, "%s%s twice to delete the downloaded hi-res textures and free their space. Your own pictures in the texture_pack folder stay. You can download them again any time.", who, ok); return;
#ifdef __ANDROID__
    case IT_STORAGE: snprintf(msg, n, "%s%s twice to move the game files and the hi-res textures to %s. The game starts again and moves them: a few minutes. Your saves and settings stay in built-in storage.",
                              who, ok, port_storage_big()[0] ? "built-in storage" : "the SD card"); return;
#endif
    case IT_CLOSE: snprintf(msg, n, "Back to the game. Everything here is saved at once."); return;
    case IT_QUIT: snprintf(msg, n, "Ends the game; press it twice."); return;
    case IT_WINSIZE: snprintf(msg, n, "The size of the game's window. You can also pull its edges, or play in fullscreen ({k:F11})."); return;
    case IT_BORDER:
        snprintf(msg, n, "A picture beside the game on a wide screen. Your own png or jpg files can go in the borders folder beside the game: open this menu again and they are here.");
        return;
    case IT_VSYNC: snprintf(msg, n, "On: no tearing. Off: the picture is shown a little sooner, and can tear."); return;
    case IT_UP: snprintf(msg, n, "Sharper scaling when the picture is shown larger than it is drawn, at Render Scale Original or Medium."); return;
    case IT_AUTO:
        if (s_auto && s_auto_on && s_auto_level) {
            Vid v;
            vid_at(s_auto_level, &v);
            snprintf(msg, n, "This PC could not hold 60 frames a second in this session, so the picture is turned down: render scale %dx, "
                     "upscaling %s, sprite filter %s, VSync %s. Your own settings come back offline.", v.scale, SET_OFFON[v.up], v.sprite ? "on" : "off", SET_OFFON[v.vsync]);
        } else
            snprintf(msg, n, "Online, a PC that cannot hold 60 frames a second slows both players down. With this on, the game turns the "
                     "picture down a step at a time until it does, online only. Your own settings are kept.");
        return;
    case IT_CPAGE:
        snprintf(msg, n, "Which controls to set. AC-ISM and EO-ISM are the two kinds of control you choose for a fight, each with its own buttons. The sticks, the D-pad and {START} are the same everywhere.");
        return;
    case IT_ICONS:
        snprintf(msg, n, "The buttons shown in the game and in this menu. Auto follows the controller or the keyboard you are using. Or choose one to keep.");
        return;
    case IT_SWAP:
        snprintf(msg, n, "For a controller whose buttons are the other way round: A and B (bottom and right) trade places, and/or X and Y (left "
                 "and top), everywhere: in the game and in this menu.");
        return;
    case IT_BDEF:
        if (s_cpage) { snprintf(msg, n, s_cpage == 1 ? "Puts EO-ISM's own buttons back." : "Puts {START}, the D-pad and the sticks back to what they were."); return; }
        snprintf(msg, n, "Puts the game's own buttons back: {X} {Y} and {RB} or {RT} the punches, {A} {B} and {LB} or {LT} the kicks, {BACK} the taunt."); return;
    case IT_KDEF: snprintf(msg, n, "Puts every key back to the one the game came with."); return;
    case IT_DELAY:
        snprintf(msg, n, "Frames between pressing a button and the move, in an online match. Auto picks it from the ping and keeps adjusting. "
                 "More delay: fewer jumps in the picture.");
        return;
    case IT_NMODE: case IT_NADDR: case IT_NSTART:
        if (here) snprintf(msg, n, "%sA room plays its matches through its server. Leave it (ROOM tab) to play straight against another PC.", who);
        else if (net) snprintf(msg, n, "The game goes on while this menu is open, and your player stands still. End the session, pressed twice, starts the game again on its own.");
        else if (s_sel == IT_NADDR) snprintf(msg, n, "The host's IP address, with :port if it is not %d. %s", cvs2_ini_int("netplay", "port", 7100),
                                             kb ? "Type it ({k:Backspace} deletes)." : "{A}: the on-screen keyboard.");
        else snprintf(msg, n, "Straight to another PC with the same version of this game. The host lets UDP port %d in on their router and firewall; the other "
                      "types the host's address. Start, pressed twice, starts the game again for it.", cvs2_ini_int("netplay", "port", 7100));
        return;
    }
    if (net) snprintf(msg, n, "Online, the game goes on while this menu is open, and your player stands still. %s closes.", kb ? "{k:F1} or {k:Esc}" : "{B}");
    else snprintf(msg, n, "%s Saved at once. The picture changes when you close this. %s the other tabs. %s closes.",
                  kb ? "Up/Down choose, Left/Right change, {k:Enter} confirms; the mouse works too." : "{DPAD} choose and change, {A} confirms.",
                  tabs, kb ? "{k:F1} or {k:Esc}" : "{B}");
}

static RECT *vol_bar_r(int it) { return &s_vol_bar[it == IT_SFX]; }

/* A volume line: a bar between the arrows, filled to the level, the level on it. */
static void music_bar(Canvas *c, const UiFonts *f, const Hit *h, int hot)
{
    RECT t, n;
    int v = cvs2_volume(h->it == IT_SFX), in = ui_px(f, 6);
    char pct[16];
    SetRect(&t, h->l.right, h->l.top + in, h->rr.left - ui_px(f, 44), h->l.bottom - in);
    SetRect(&n, t.right, h->l.top, h->rr.left, h->l.bottom);
    *vol_bar_r(h->it) = t;
    ui_gauge(c->mdc, f, &t, v, hot);
    if (v) snprintf(pct, sizeof pct, "%d%%", v); else snprintf(pct, sizeof pct, "Off");
    ui_text(c->mdc, f->key, hot ? UI_FLAME_HI : UI_WHITE, &n, pct, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

/* A volume from a point on its bar. */
static int music_from_x(int it, int x)
{
    const RECT *b = vol_bar_r(it);
    int w = b->right - b->left, v;
    if (w <= 0) return cvs2_volume(it == IT_SFX);
    v = (x - b->left) * 100 / w;
    v = (v + 2) / 5 * 5;
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static void draw_settings(void)
{
    Canvas c;
    UiFonts f;
    RECT dr, band, row, hint, b0, b1;
    int dw, dh, dx, dy, x0, x1, ry0, rp, nrows = 0;
    float s;

    fix_sel();
    if (!canvas_begin(&c))
        return;
    s = fit_scale(&c, SET_BASE_W, SET_BASE_H);
    ui_fonts_make(&f, s);
    dw = ui_px(&f, SET_BASE_W); dh = ui_px(&f, SET_BASE_H);
    dx = (c.cw - dw) / 2; dy = (c.ch - dh) / 2;
    SetRect(&dr, dx, dy, dx + dw, dy + dh);
    IntersectClipRect(c.mdc, dr.left, dr.top, dr.right, dr.bottom);
    ui_background(c.mdc, &dr);
    x0 = dx + ui_px(&f, SET_MARGIN); x1 = x0 + ui_px(&f, SET_ROWS_W);
    SetRect(&band, x0, dy + ui_px(&f, 12), dx + dw - ui_px(&f, SET_MARGIN), dy + ui_px(&f, 88));
    ui_header(c.mdc, &f, &band, STRIP_TEXT, "SETTINGS");
    SetRect(&band, x0, dy + ui_px(&f, 94), dx + dw - ui_px(&f, SET_MARGIN), dy + ui_px(&f, 126));
    ui_tabs(c.mdc, &f, &band, TABS, NTABS, s_tab, s_hover_tab, s_tab_r);
    ry0 = dy + ui_px(&f, 138); rp = ui_px(&f, ROW_PITCH);
    s_nhit = 0;
    {
        int rows[SET_ITEMS], n = tab_rows(rows), k, y = ry0, nbtn = 0, lines = 0;
        for (k = 0; k < n - 2; k++) {              /* the last two are the buttons */
            Hit *h;
            int it = rows[k];
            if (is_section_row(it)) {               /* a heading over the settings under it */
                if (k > 0 && n - 2 < LAYOUT_ROWS) y += rp / 4;
                SetRect(&row, x0, y, x1, y + ui_px(&f, ROW_PITCH - 4));
                ui_section(c.mdc, &f, &row, SET_LABEL[it]);
                y += rp; lines++;
                continue;
            }
            h = &s_hit[s_nhit++];
            if (is_button_row(it)) {                /* buttons, not settings: two to a line, the first set apart */
                int bi = 0, j, gap = ui_px(&f, 12), half = (x1 - x0 - gap) / 2, top = y + ui_px(&f, 2), bot;
                char lab[96];
                for (j = k; j > 0 && is_button_row(rows[j - 1]); j--) bi++;            /* its place among those beside it */
                for (nbtn = bi + 1, j = k + 1; j < n - 2 && is_button_row(rows[j]); j++) nbtn++;
                if (bi == 0 && lines + (nbtn + 1) / 2 + 1 <= LAYOUT_ROWS) { y += rp / 2; top = y + ui_px(&f, 2); }
                bot = y + ui_px(&f, ROW_PITCH - 2);
                if (bi % 2 == 1) SetRect(&row, x1 - half, top, x1, bot);             /* the second of a pair */
                else if (bi + 1 < nbtn) SetRect(&row, x0, top, x0 + half, bot);       /* the first of a pair */
                else SetRect(&row, x0 + (x1 - x0 - half) / 2, top, x0 + (x1 - x0 - half) / 2 + half, bot);   /* alone */
                snprintf(lab, sizeof lab, "%s", it == IT_BDEF || it == IT_KDEF || it == IT_LAYOUT || it == IT_REPORT || it == IT_BORDERDIR || it == IT_LIVESET ? SET_LABEL[it] : set_text(it));
                CharUpperA(lab);
                ui_button(c.mdc, &f, &row, lab, 0, it == s_sel, it == s_hover && it != s_sel && !row_disabled(it));
                if (row_disabled(it)) {             /* nothing to do yet: dimmed */
                    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 150, 0 };
                    HDC dc2 = CreateCompatibleDC(c.mdc);
                    HBITMAP bm = CreateCompatibleBitmap(c.mdc, 1, 1);
                    HGDIOBJ ob = SelectObject(dc2, bm);
                    SetPixel(dc2, 0, 0, UI_INK);
                    GdiAlphaBlend(c.mdc, row.left, row.top, row.right - row.left, row.bottom - row.top, dc2, 0, 0, 1, 1, bf);
                    SelectObject(dc2, ob); DeleteObject(bm); DeleteDC(dc2);
                }
                h->r = row; h->it = it;
                SetRectEmpty(&h->l); SetRectEmpty(&h->rr);
                if (bi % 2 == 1 || bi + 1 == nbtn) { y += rp; lines++; }
                continue;
            }
            if (is_srv_row(it)) {                   /* a server found: its whole name, the players at the right */
                int idx = s_srv_top + it - IT_SRV0, cnt = cvs2_find_count(), sel = it == s_sel, hov = it == s_hover && !sel, pk = idx == s_found_pick;
                char a[64], name[112], pl[48] = "", *open; RECT nr, pr;
                SetRect(&row, x0 + ui_px(&f, 18), y, x1, y + ui_px(&f, ROW_PITCH - 4)); y += rp; lines++;
                if (!cvs2_find_get(idx, a, sizeof a, name, sizeof name)) name[0] = 0;      /* "Name (n/max)" */
                if ((open = strrchr(name, '(')) != NULL && open > name) {
                    snprintf(pl, sizeof pl - 8, "%s", open + 1); pl[strcspn(pl, ")")] = 0; open[-1] = 0;
                    if (strchr(pl, '/')) strcat(pl, " players");
                }
                ui_round(c.mdc, &row, ui_px(&f, 4), sel ? UI_BOX_HOT : hov ? UI_STRIPE : UI_BOX, sel ? UI_YELLOW : pk || hov ? UI_EDGE : UI_BOX_EDGE, sel || pk ? ui_px(&f, 2) : 1);
                if (pk) {                           /* the one in the address line: an ember at its left */
                    int r0 = ui_px(&f, 5), cy = (row.top + row.bottom) / 2, cx = row.left + ui_px(&f, 14); RECT m;
                    SetRect(&m, cx - r0, cy - r0, cx + r0, cy + r0); ui_round(c.mdc, &m, r0, UI_FLAME, UI_FLAME, 1);
                }
                SetRect(&pr, row.right - ui_px(&f, 116), row.top, row.right - ui_px(&f, 12), row.bottom);
                SetRect(&nr, row.left + ui_px(&f, 28), row.top, pr.left - ui_px(&f, 6), row.bottom);
                ui_text(c.mdc, ui_text_w(c.mdc, f.body, name) > nr.right - nr.left ? f.fine : f.body, sel ? UI_WHITE : UI_TEXT, &nr, name, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                ui_text(c.mdc, f.fine, UI_DIM, &pr, pl, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                if (cnt > SRV_ROWS && (it == IT_SRV_LAST || idx + 1 >= cnt)) {      /* more than fit: which page */
                    char pg[48]; RECT t2;
                    snprintf(pg, sizeof pg, "%d-%d of %d  (Left/Right: more)", s_srv_top + 1, idx + 1, cnt);
                    SetRect(&t2, x0, row.bottom, x1, row.bottom + ui_px(&f, 16)); ui_text(c.mdc, f.fine, UI_DIM, &t2, pg, DT_RIGHT | DT_TOP | DT_SINGLELINE);
                }
                h->r = row; h->it = it; SetRectEmpty(&h->l); SetRectEmpty(&h->rr);
                continue;
            }
            SetRect(&row, x0, y, x1, y + ui_px(&f, ROW_PITCH - 4));
            y += rp; lines++;
            { char lab[96]; const char *label = SET_LABEL[it][0] == '{' ? "" : SET_LABEL[it];
            if (is_rep_row(it)) { rep_label(lab, sizeof lab, rep_at(it)); label = lab; ui_value_pct = it == s_sel ? 34 : 4; }
            ui_option_row(c.mdc, &f, &row, label, it == IT_MUSIC || it == IT_SFX ? "" : set_text(it), it == s_sel,
                          it == s_hover && it != s_sel, row_disabled(it), !is_text_row(it) && !is_key_row(it) && (!is_rep_row(it) || it == s_sel), &h->l, &h->rr); ui_value_pct = 48; }
            h->r = row; h->it = it;
            if (SET_LABEL[it][0] == '{') {             /* the button as the pad shows it */
                RECT v;
                SetRect(&v, row.left + ui_px(&f, 20), row.top, h->l.left, row.bottom);
                ui_prompt_text(c.mdc, &f, f.body, UI_WHITE, &v, SET_LABEL[it], DT_LEFT | DT_VCENTER, cvs2_prompt_pad_style());
            }
            if (it == IT_MUSIC || it == IT_SFX) music_bar(&c, &f, h, it == s_sel || it == s_hover);
        }
        nrows = (y - ry0 + rp - 1) / rp;
    }
    if (s_osk) draw_osk(&c, &f, x0, x1, ry0 + nrows * rp + ui_px(&f, 6), ry0 + LAYOUT_ROWS * rp - ui_px(&f, 4));
    {
        int y = ry0 + LAYOUT_ROWS * rp + ui_px(&f, 6), gap = ui_px(&f, 8), bw = (x1 - x0 - gap) / 2;
        SetRect(&b0, x0, y, x0 + bw, y + ui_px(&f, 38));
        SetRect(&b1, x1 - bw, y, x1, y + ui_px(&f, 38));
        ui_button(c.mdc, &f, &b0, "CLOSE MENU", 0, s_sel == IT_CLOSE, s_hover_btn == 0);
        ui_button(c.mdc, &f, &b1, s_armed ? "PRESS AGAIN TO QUIT" : "QUIT GAME", 1, s_sel == IT_QUIT, s_hover_btn == 1);
        s_btn_r[0] = b0; s_btn_r[1] = b1;
    }
    {   /* what the chosen line does; then the buttons for the menu itself */
        RECT p, t;
        char msg[640], name[64];
        int in = ui_px(&f, 14), kb = cvs2_prompt_style() == PR_KEYS, rad = ui_px(&f, 56);
        SetRect(&p, x1 + ui_px(&f, 16), ry0, dx + dw - ui_px(&f, SET_MARGIN), ry0 + LAYOUT_ROWS * rp - ui_px(&f, 4));
        ui_panel(c.mdc, &f, &p);
        if (s_tab == TAB_CONTROLS) {                 /* the controller, the chosen button lit */
            char b[16] = "";
            static const char *const MORE[6] = { "UP", "DOWN", "LEFT", "RIGHT", "LS", "RS" };
            if (s_sel >= IT_MAP0 + MAP_NAV + 1 && s_sel <= IT_MAP_LAST) snprintf(b, sizeof b, "%s", MORE[s_sel - IT_MAP0 - MAP_NAV - 1]);
            else if (SET_LABEL[s_sel][0] == '{') { snprintf(b, sizeof b, "%s", SET_LABEL[s_sel] + 1); b[strcspn(b, "}")] = 0; }
            ui_pad_art(c.mdc, (p.left + p.right) / 2, p.bottom - (p.right - p.left) * 37 / 100, (p.right - p.left) * 47 / 100, cvs2_prompt_pad_style(), cvs2_prompt_model(), b);
        } else if (s_tab == TAB_KEYS) ui_keys_art(c.mdc, (p.left + p.right) / 2, p.bottom - (p.right - p.left) * 25 / 100, (p.right - p.left) * 47 / 100, is_key_row(s_sel) ? cvs2_key(KEY_ROW[s_sel - IT_KEY0]) : 0);
        else ui_emblem(c.mdc, (p.left + p.right) / 2, p.bottom - rad * 3 / 2, rad);
        SetRect(&t, p.left + in, p.top + ui_px(&f, 14), p.right - in, p.top + ui_px(&f, 48));
        snprintf(name, sizeof name, "%s", is_btn_row(s_sel) || is_map_row(s_sel) ? "Button Config" : is_key_row(s_sel) ? "Keyboard" : is_rep_row(s_sel) ? "Replay" : is_srv_row(s_sel) ? "Server" : SET_LABEL[s_sel]);
        CharUpperA(name);
        ui_title_text(c.mdc, ui_text_w(c.mdc, f.art, name) <= t.right - t.left ? f.art : f.head, &t, name, DT_CENTER, max(1, ui_px(&f, 1)));
        t.top = t.bottom + ui_px(&f, 8); t.bottom = p.bottom - ui_px(&f, 8);
        settings_hint(msg, sizeof msg);
        ui_prompt_text(c.mdc, &f, f.fine, UI_TEXT, &t, msg, DT_LEFT | DT_WORDBREAK, cvs2_prompt_style());
        SetRect(&hint, p.left, b0.top, p.right, b0.bottom);
        ui_prompt_text(c.mdc, &f, f.fine, UI_WHITE, &hint, kb ? "{k:Tab} Tabs   {k:Esc} Close" : "{LB} {RB} Tabs   {B} Close", DT_CENTER | DT_VCENTER, cvs2_prompt_style());
    }
    ui_frame(c.mdc, &f, &dr);
    SelectClipRgn(c.mdc, NULL);
    ui_fonts_free(&f);
    canvas_end(&c, dx, dy, dw, dh);
}

static void draw_quit(void)
{
    Canvas c;
    UiFonts f;
    RECT dr, band, t, btn[2];
    int dw, dh, dx, dy, bw, bh, by, i;
    float s;

    if (!canvas_begin(&c))
        return;
    s = fit_scale(&c, QUIT_BASE_W, QUIT_BASE_H) * 0.8f;   /* a smaller box than the settings */
    if (s * QUIT_BASE_W < 300) s = fit_scale(&c, QUIT_BASE_W, QUIT_BASE_H);
    ui_fonts_make(&f, s);
    dw = ui_px(&f, QUIT_BASE_W); dh = ui_px(&f, QUIT_BASE_H);
    dx = (c.cw - dw) / 2; dy = (c.ch - dh) / 2;
    SetRect(&dr, dx, dy, dx + dw, dy + dh);
    IntersectClipRect(c.mdc, dr.left, dr.top, dr.right, dr.bottom);
    ui_background(c.mdc, &dr);
    SetRect(&band, dx + ui_px(&f, 30), dy + ui_px(&f, 14), dx + dw - ui_px(&f, 28), dy + ui_px(&f, 94));
    ui_header(c.mdc, &f, &band, STRIP_TEXT, "QUIT GAME?");
    SetRect(&t, dx + ui_px(&f, 30), dy + ui_px(&f, 100), dx + dw - ui_px(&f, 30), dy + ui_px(&f, 134));
    ui_text(c.mdc, f.body, UI_WHITE, &t, "Do you want to quit the game?", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    bw = (dw - ui_px(&f, 72)) / 2; bh = ui_px(&f, 46); by = dy + dh - bh - ui_px(&f, 28);
    SetRect(&btn[0], dx + ui_px(&f, 30), by, dx + ui_px(&f, 30) + bw, by + bh);
    SetRect(&btn[1], dx + dw - ui_px(&f, 30) - bw, by, dx + dw - ui_px(&f, 30), by + bh);
    for (i = 0; i < 2; i++) {
        ui_button(c.mdc, &f, &btn[i], i ? "YES" : "NO", i == 1, s_quit_yes == i, s_hover_btn == i);
        s_quit_r[i] = btn[i];
    }
    ui_frame(c.mdc, &f, &dr);
    SelectClipRgn(c.mdc, NULL);
    ui_fonts_free(&f);
    canvas_end(&c, dx, dy, dw, dh);
}

static void draw(void)
{
    if (s_settings) draw_settings();
    else draw_quit();
}

/* ---- open and close ---------------------------------------------------------- */

static void mouse_move(int x, int y);
static void mouse_click(int x, int y);

static LRESULT CALLBACK win_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_NCHITTEST: return s_active ? HTCLIENT : HTTRANSPARENT;   /* clicks while a menu is up, never the focus */
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_SETCURSOR: SetCursor(LoadCursorA(NULL, IDC_ARROW)); return TRUE;   /* the game window hides the pointer */
    case WM_MOUSEMOVE:
        if (!s_mouse_in) {
            TRACKMOUSEEVENT t;
            t.cbSize = sizeof t; t.dwFlags = TME_LEAVE; t.hwndTrack = h; t.dwHoverTime = 0;
            TrackMouseEvent(&t);
            s_mouse_in = 1;
        }
        mouse_move(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        return 0;
    case WM_MOUSELEAVE:
        s_mouse_in = 0;
        mouse_move(-1, -1);
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        cvs2_prompt_click();
        mouse_click(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static int overlay_window(void)
{
    if (!s_win) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = win_proc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = "Cvs2Overlay";
        RegisterClassA(&wc);
        s_win = CreateWindowExA(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, "",
                                WS_POPUP, 0, 0, 1, 1, xbox_fb_window(), NULL, wc.hInstance, NULL);
    }
    return s_win != NULL;
}

static void open_overlay(int settings)
{
    if (!overlay_window())
        return;
    xbox_InputKeysClear();                          /* nothing the game saw as held stays held */
    xbox_input_block = 1;
    s_unblock_wait = 0; s_pad_valid = 0;
    s_settings = settings; s_sel = -1; s_armed = 0; s_quit_yes = 0; s_start_armed = 0; s_osk = 0; s_capture = -1; s_rep_armed = s_rep_act = 0; s_rep_serial = -1;
    s_hover = s_hover_tab = s_hover_btn = s_hover_key = -1;
    if (settings) {
        char role[8];
        cvs2_ini_str("netplay", "address", "", s_naddr_txt, sizeof s_naddr_txt);
        cvs2_ini_str("netplay", "role", "host", role, sizeof role);
        s_nmode = !_stricmp(role, "join");
        cvs2_ini_str("lobby", "name", "", s_name_txt, sizeof s_name_txt);
        if (room_now()) snprintf(s_addr_txt, sizeof s_addr_txt, "%s", room_now());
        else cvs2_ini_str("lobby", "server", "", s_addr_txt, sizeof s_addr_txt);
        if (!s_addr_txt[0] || !_stricmp(s_addr_txt, "public")) snprintf(s_addr_txt, sizeof s_addr_txt, "%s", cvs2_public_server());
        s_find_seen = cvs2_find_state();
        if (s_tab == TAB_ROOM) cvs2_fw_check();
        cvs2_border_rescan();                       /* pictures added to the folder since */
    }
    { extern int cvs2_live_busy(void); s_paused = !cvs2_net_session() && !cvs2_live_busy(); }        /* on Xbox Live the others do not wait */
    if (s_paused) {
        xbox_apu_hold = 1;
        xa2_set_muted(1);
    }
    s_active = 1;                                   /* the next flip waits (unless online) */
    draw();
    ShowWindow(s_win, SW_SHOWNOACTIVATE);
}

static void close_overlay(void)
{
    s_capture = -1;
    if (s_active) {
        s_active = 0;
        if (s_paused) {
            xbox_apu_hold = 0;
            xa2_set_muted(0);
        }
        s_paused = 0;
        s_unblock_wait = 1;                         /* pads stay neutral until the buttons are let go */
        s_unblock_t = GetTickCount();
    }
    if (s_settings) log_video("settings changed");
    s_settings = 0; s_armed = 0; s_osk = 0;
    if (s_win) ShowWindow(s_win, SW_HIDE);
}

static void quit_game(void)
{
    cvs2_diag_flush();                              /* the log gets the last lines first */
    TerminateProcess(GetCurrentProcess(), 0);
}

/* DIRECT's Start: this program again as the host (mode 1), joined to the typed address (2), or without a session (0), then
 * this one ends. The new game's log goes where this one's did; nothing else of this game is handed on (its UDP port would
 * stay taken). */
static void net_restart(int mode)
{
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 4];
    char a[64], net[96];
    int port = cvs2_ini_int("netplay", "port", 7100);
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    extern HANDLE cvs2_diag_output(void);
    HANDLE out = cvs2_diag_output();
    SIZE_T n = 0;
    BOOL ok;

    trimmed(s_naddr_txt, a, sizeof a);
    if (mode == 1) snprintf(net, sizeof net, "host:%d", port);
    else if (strchr(a, ':')) snprintf(net, sizeof net, "join:%s", a);
    else snprintf(net, sizeof net, "join:%s:%d", a, port);
    cvs2_net_env(mode ? net : NULL);
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    _snwprintf(cmd, MAX_PATH + 4, L"\"%ls\"", exe);
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    if (out && SetHandleInformation(out, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
        InitializeProcThreadAttributeList(NULL, 1, 0, &n);
        si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(n);
        InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n);
        UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &out, sizeof out, NULL, NULL);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out;
    }
    fprintf(stderr, "[NET] starting the game again %s\n", mode ? "for a session" : "without one");
    ok = CreateProcessW(exe, cmd, NULL, NULL, si.lpAttributeList != NULL, si.lpAttributeList ? EXTENDED_STARTUPINFO_PRESENT : 0, NULL, NULL, &si.StartupInfo, &pi);
    if (!ok) { fprintf(stderr, "[NET] could not start the game again (error %lu)\n", GetLastError()); return; }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    quit_game();
}

/* ---- keys -------------------------------------------------------------------- */

/* ROOM: join the server in the address line, or leave this room; pressed twice, and the game starts again (cvs2_room.c). */
static void net_join(int i)
{
    char a[64] = "";
    if (i == IT_JOIN) { trimmed(s_addr_txt, a, sizeof a); if (!a[0] || addr_is_here()) return; }
    if (!s_start_armed) { s_start_armed = 1; return; }
    if (a[0]) cvs2_ini_put_str("lobby", "server", a);
    fprintf(stderr, "[ROOM] %s from the F1 menu%s%s\n", a[0] ? "joining a room" : "leaving the room", a[0] ? ": " : "", a);
    close_overlay();
    cvs2_room_switch(a);                            /* ends this game (now, or once the room's window has left) */
}
static void found_fill(int k)                       /* a server found goes into the address line */
{
    char a[64];
    if (!cvs2_find_get(k, a, sizeof a, NULL, 0)) return;
    s_found_pick = k; s_start_armed = 0;
    snprintf(s_addr_txt, sizeof s_addr_txt, "%s", a);
    cvs2_ini_put_str("lobby", "server", s_addr_txt);
}
static void search_start(int asked) { s_search_user = asked; s_found_pick = 0; s_start_armed = 0; cvs2_find_start(LOBBY_PORT); }

static void set_tab(int t)
{
    s_capture = -1;
    s_tab = (t + NTABS) % NTABS;
    s_sel = -1;                                     /* fix_sel: the tab's first line */
    s_armed = 0; s_start_armed = 0; s_osk = 0;
    if (s_tab == TAB_ROOM) { if (cvs2_find_state() == 0) search_start(0); cvs2_fw_check(); }     /* the first look: search at once */
    draw();
}

/* The character a key types, else 0. A name takes any letter (0x80 on), an address only plain ones. */
static int typed_char(unsigned vk, long l)
{
    BYTE ks[256];
    WCHAR b[4];
    if (!GetKeyboardState(ks)) return 0;
    if ((ks[VK_CONTROL] & 0x80 || ks[VK_MENU] & 0x80) && !(ks[VK_RMENU] & 0x80)) return 0;       /* AltGr types too */
    if (ToUnicode(vk, (UINT)(l >> 16) & 0xFF, ks, b, 4, 0) != 1) return 0;
    return b[0] >= 0x20 && b[0] != 0x7F && !(b[0] >= 0x80 && b[0] < 0xA0) && !(b[0] >= 0xD800 && b[0] < 0xE000) ? b[0] : 0;
}

static void text_saved(void)                        /* the line was changed: saved as it is typed */
{
    s_start_armed = 0;
    if (s_sel == IT_NAME) cvs2_ini_put_str("lobby", "name", s_name_txt);
    else if (s_sel == IT_ADDR) cvs2_ini_put_str("lobby", "server", s_addr_txt);
    else cvs2_ini_put_str("netplay", "address", s_naddr_txt);
}

static void text_insert(int ch)
{
    size_t cap, n; char *x, u[8]; int k = 0;
    if (!is_text_row(s_sel)) return;
    x = text_of(s_sel, &cap); n = strlen(x);
    if (s_sel != IT_NAME && !(ch < 0x80 && (isalnum(ch) || ch == '.' || ch == ':' || ch == '-' || ch == '_' || ch == '[' || ch == ']'))) return;
    if (ch < 0x80) u[k++] = (char)ch;
    else if (ch < 0x800) { u[k++] = (char)(0xC0 | ch >> 6); u[k++] = (char)(0x80 | (ch & 63)); }
    else { u[k++] = (char)(0xE0 | ch >> 12); u[k++] = (char)(0x80 | (ch >> 6 & 63)); u[k++] = (char)(0x80 | (ch & 63)); }
    if (n + k >= cap) return;
    memcpy(x + n, u, k); x[n + k] = 0;
    text_saved();
}

static void text_backspace(void)
{
    size_t cap, n; char *x;
    if (!is_text_row(s_sel)) return;
    x = text_of(s_sel, &cap); n = strlen(x);
    if (!n) return;
    while (--n && ((uint8_t)x[n] & 0xC0) == 0x80) { }          /* a whole letter, however many bytes */
    x[n] = 0;
    text_saved();
}

static void text_key(unsigned w, long l)
{
    int ch;
    if (w == VK_BACK) text_backspace();
    else if ((ch = typed_char(w, l)) != 0) text_insert(ch);
    else return;
    draw();
}

static void osk_press(void)
{
    int k = osk_key(s_osk_r, s_osk_c);
    if (k == OSK_SHIFT) s_osk_shift = !s_osk_shift;
    else if (k == OSK_SPACE) text_insert(' ');
    else if (k == OSK_DEL) text_backspace();
    else if (k == OSK_DONE) s_osk = 0;
    else {
        text_insert(s_osk_shift && k >= 'a' && k <= 'z' ? k - 32 : k);
        s_osk_shift = 0;                            /* one capital, like a phone's */
    }
}

static void select_row(int it)
{
    if (it != s_capture) s_capture = -1;
    if (it == s_sel) return;
    s_sel = it;
    s_armed = 0; s_start_armed = 0; s_rep_armed = s_rep_act = 0;
    s_osk = 0;
}

/* The hi-res pack's download from this menu. A player who stops it is not given it again at the next start. */
static void tex_toggle(void)
{
    int run = tj_state() == TJ_RUNNING;
    if (run) tj_stop(); else tj_start();
    cvs2_ini_put_str("display", "textures_auto", run ? "0" : "1");
    fprintf(stderr, "[TEXTURES] download %s from the F1 menu\n", run ? "stopping" : "started");
}

static DWORD WINAPI tex_remove_job(LPVOID u) { int r = tj_remove(); (void)u; fprintf(stderr, "[TEXTURES] removed: %d files\n", r); InterlockedExchange(&s_tex_removing, r < 0 ? 3 : 2); return 0; }
static void tex_remove(void)
{
    HANDLE t;
    s_tex_removing = 1; cvs2_ini_put_str("display", "textures_auto", "0");
    if ((t = CreateThread(NULL, 0, tex_remove_job, NULL, 0, NULL)) != NULL) CloseHandle(t); else s_tex_removing = 0;
}

/* Enter, A or a click on the value: a setting moves on, a button-like line acts. */
static int enter_dir(int i) { return set_count(i) && !is_rep_row(i) ? +1 : 0; }

static void settings_change(int i, int dir)
{
    int n = set_count(i);
    if (row_disabled(i)) return;
    if (is_srv_row(i)) {                            /* A, Enter or a click: into the address line; Left/Right: the page before or after */
        int c = cvs2_find_count(), pages = (c + SRV_ROWS - 1) / SRV_ROWS;
        if (dir == 0) { if (s_srv_top + i - IT_SRV0 < c) found_fill(s_srv_top + i - IT_SRV0); }
        else if (pages > 1) s_srv_top = (s_srv_top / SRV_ROWS + (dir > 0 ? 1 : pages - 1)) % pages * SRV_ROWS;
    } else if (i == IT_SEARCH || i == IT_FIND) {
        if (dir == 0) search_start(1);
#ifdef __ANDROID__
    } else if (i == IT_BORDERDIR) {
        if (dir == 0) { port_android_folder("borders"); s_folder = 1; }
    } else if (i == IT_LAYOUT) {
        if (dir == 0) port_touch_edit();
    } else if (i == IT_STORAGE) {
        if (dir == 0) { if (!s_start_armed) s_start_armed = 1; else { port_storage_ask_move(); net_restart(0); } }
#endif
    } else if (i == IT_REPORT) {
#ifdef __ANDROID__
        if (dir == 0) port_android_report();
#else
        if (dir == 0) cvs2_report_make();
#endif
    } else if (i == IT_TEXDEL) {
        if (dir == 0 && !s_tex_removing) { if (!s_start_armed) s_start_armed = 1; else { s_start_armed = 0; tex_remove(); } }
    } else if (i == IT_HIRES && !n) {               /* no pack: its download starts or stops */
        if (dir == 0) tex_toggle();
    } else if (i == IT_LIVESET) {
#ifdef _WIN32
        if (dir == 0) {
            char p[MAX_PATH], *sl;
            GetModuleFileNameA(NULL, p, sizeof p - 24);
            if ((sl = strrchr(p, '\\')) != NULL) strcpy(sl + 1, "Setup Insignia.exe");
            if ((INT_PTR)ShellExecuteA(NULL, "open", p, NULL, NULL, SW_SHOWNORMAL) <= 32) fprintf(stderr, "[LIVE] Setup Insignia.exe is not beside the game\n");
        }
#endif
    } else if (i == IT_FW) {
        if (dir == 0) cvs2_fw_open();               /* Windows asks; tick redraws when it is done */
    } else if (i == IT_JOIN || i == IT_LEAVE) {
        if (dir == 0) { net_join(i); if (!s_active) return; }
    } else if (is_rep_row(i)) {
        const ReplayInfo *q = rep_at(i);
        if (!q) return;
        if (dir) { s_rep_act = !s_rep_act; s_rep_armed = 0; }
        else if (!s_rep_armed) s_rep_armed = 1;
        else if (s_rep_act) { s_rep_armed = s_rep_act = 0; cvs2_replay_delete(q->path); }
        else { s_rep_armed = 0; if (cvs2_replay_play(q->path)) { close_overlay(); return; } }
    } else if (is_key_row(i)) {                            /* Enter or a click: wait for the key */
        if (dir == 0) { s_capture = s_capture == i ? -1 : i; s_capture_t = GetTickCount(); }
    } else if (i == IT_BDEF) {
        uint8_t c[CVS2_PAD];
        cvs2_pad_default(c);
        if (dir) return;
        if (!s_cpage) cvs2_pad_set(c); else if (s_cpage == 1) cvs2_map_default(MAP_EO, CVS2_PAD); else { cvs2_map_default(MAP_NAV, 7); cvs2_face_swap_set(0); }
    } else if (i == IT_KDEF) {
        if (dir == 0) cvs2_keys_default();
    } else if (i == IT_NSTART) {
        if (dir == 0) { if (!s_start_armed) s_start_armed = 1; else net_restart(cvs2_net_session() ? 0 : s_nmode ? 2 : 1); }
    } else if (is_text_row(i)) {                    /* typed: A opens the on-screen keyboard */
        if (dir == 0 && s_from_pad) { s_osk = 1; s_osk_r = 0; s_osk_c = 0; s_osk_shift = 0; }
    } else if (i == IT_MUSIC || i == IT_SFX || i == IT_BOTLEVEL || i == IT_MICVOL || i == IT_VOICEVOL) {   /* it stops at the ends */
        int v = set_get(i) + dir;
        if (v >= 0 && v < n && dir) set_put(i, v);
    } else if (n) {
        set_put(i, (set_get(i) + dir + n) % n);
        s_armed = 0;
    } else if (dir == 0) {
        if (i == IT_CLOSE) { close_overlay(); return; }
        if (i == IT_QUIT) {
            if (s_armed) quit_game();
            s_armed = 1;
        }
    }
    draw();
}

/* ---- the mouse ------------------------------------------------------------------ */

static void mouse_move(int x, int y)
{
    POINT p = { x, y };
    int hov = -1, tab = -1, btn = -1, key = -1, k, r, c;
    if (!s_active) return;
    if (s_settings) {
        for (k = 0; k < NTABS; k++) if (PtInRect(&s_tab_r[k], p)) tab = k;
        for (k = 0; k < s_nhit; k++) if (PtInRect(&s_hit[k].r, p) && !row_disabled(s_hit[k].it)) hov = s_hit[k].it;
        for (k = 0; k < 2; k++) if (PtInRect(&s_btn_r[k], p)) btn = k;
        if (s_osk)
            for (r = 0; r < OSK_ROWS; r++)
                for (c = 0; c < OSK_COLS; c++)
                    if (PtInRect(&s_osk_rc[r][c], p)) key = r * OSK_COLS + (r == 4 ? osk_group(c) : c);
    } else
        for (k = 0; k < 2; k++) if (PtInRect(&s_quit_r[k], p)) btn = k;
    if (s_settings && (s_sel == IT_MUSIC || s_sel == IT_SFX) && (GetKeyState(VK_LBUTTON) & 0x8000)
        && PtInRect(vol_bar_r(s_sel), p) && music_from_x(s_sel, x) != cvs2_volume(s_sel == IT_SFX)) {   /* dragged along the bar */
        cvs2_volume_set(s_sel == IT_SFX, music_from_x(s_sel, x));
        draw();
    }
    if (hov != s_hover || tab != s_hover_tab || btn != s_hover_btn || key != s_hover_key) {
        s_hover = hov; s_hover_tab = tab; s_hover_btn = btn; s_hover_key = key;
        draw();
    }
}

static void mouse_click(int x, int y)
{
    POINT p = { x, y };
    int k, r, c;
    if (!s_active) return;
    if (!s_settings) {                              /* the quit prompt */
        if (PtInRect(&s_quit_r[0], p)) close_overlay();
        else if (PtInRect(&s_quit_r[1], p)) quit_game();
        return;
    }
    for (k = 0; k < NTABS; k++)
        if (PtInRect(&s_tab_r[k], p)) { if (k != s_tab) set_tab(k); return; }
    if (s_osk)
        for (r = 0; r < OSK_ROWS; r++)
            for (c = 0; c < OSK_COLS; c++)
                if (PtInRect(&s_osk_rc[r][c], p)) {
                    s_osk_r = r; s_osk_c = r == 4 ? osk_group(c) : c;
                    osk_press();
                    draw();
                    return;
                }
    for (k = 0; k < s_nhit; k++) {
        Hit *h = &s_hit[k];
        if (!PtInRect(&h->r, p)) continue;
        if (row_disabled(h->it)) return;
        if (h->it != s_sel) { select_row(h->it); if (is_text_row(h->it)) { draw(); return; } }
        else if (is_text_row(h->it)) {              /* clicked again: the on-screen keyboard, for a mouse alone */
            s_osk = !s_osk; s_osk_r = 0; s_osk_c = 0; s_osk_shift = 0;
            draw();
            return;
        }
        if ((h->it == IT_MUSIC || h->it == IT_SFX) && PtInRect(vol_bar_r(h->it), p)) { cvs2_volume_set(h->it == IT_SFX, music_from_x(h->it, x)); draw(); return; }
        if (PtInRect(&h->l, p)) settings_change(h->it, -1);
        else if (PtInRect(&h->rr, p)) settings_change(h->it, +1);
        else settings_change(h->it, enter_dir(h->it));
        return;
    }
    if (PtInRect(&s_btn_r[0], p)) { close_overlay(); return; }
    if (PtInRect(&s_btn_r[1], p)) { select_row(IT_QUIT); settings_change(IT_QUIT, 0); }
}

static int (*s_next_key)(unsigned, long, int);        /* the unlock switch's and the bot's keys */
static int key_hook(unsigned w, long l, int down)
{
    int repeat = (l & (1L << 30)) != 0;

    if (down && !s_from_pad) cvs2_prompt_vk(w);     /* a key: the keyboard's prompts */

    if ((w == VK_F9 || w == VK_F10) && s_next_key) {
        int r = s_next_key(w, l, down);
        if (s_active && s_settings && down && !repeat) draw();
        return r;
    }
    if (w == VK_F1) {
        if (down && !repeat) {
            if (!s_active) open_overlay(1);
            else if (s_settings) close_overlay();
        }
        return 1;
    }
    if (cvs2_room_active() && !s_active) {          /* the room's panel (cvs2_panel.c): F2 hides or shows it, T types into its chat */
        extern void cvs2_panel_toggle(void); extern int cvs2_panel_chat_key(void);
        if (w == VK_F2) { if (down && !repeat) cvs2_panel_toggle(); return 1; }
        if (w == 'T') { if (down && !repeat) cvs2_panel_chat_key(); return 1; }
    }
    if (w == VK_F11 || (w == VK_RETURN && (l & (1L << 29))))
        return 0;                                   /* the window's own fullscreen keys; tick redraws */
    if (s_active && s_settings && s_capture >= 0 && !s_from_pad) {   /* KEYBOARD: the key for a control */
        if (!down || repeat) return 1;
        if (w != VK_ESCAPE) {
            if (w == VK_LWIN || w == VK_RWIN || w == VK_MENU || w == VK_APPS) return 1;
            if (w == VK_SHIFT || w == VK_CONTROL) {   /* each side is a key of its own */
                extern int xbox_InputWin32SideVk(int vk, uint32_t lparam);
                int side = xbox_InputWin32SideVk((int)w, (uint32_t)l);
                if (side) w = (unsigned)side;
            }
            cvs2_key_set(KEY_ROW[s_capture - IT_KEY0], (int)w);
        }
        s_capture = -1;
        draw();
        return 1;
    }
    if (s_active && s_settings) {
        if (!down) return 1;
        if (s_osk) {                                /* the on-screen keyboard: arrows and Enter on its keys */
            if (w == VK_ESCAPE) { if (!repeat) s_osk = 0; }
            else if (w == VK_UP || w == VK_DOWN) osk_move(0, w == VK_UP ? -1 : 1);
            else if (w == VK_LEFT || w == VK_RIGHT) osk_move(w == VK_LEFT ? -1 : 1, 0);
            else if (w == VK_RETURN) osk_press();
            else { text_key(w, l); return 1; }
            draw();
            return 1;
        }
        if (w == VK_ESCAPE) { if (!repeat) close_overlay(); }
        else if (w == VK_TAB) { if (!repeat) set_tab(s_tab + ((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1)); }
        else if (w == VK_PRIOR || w == VK_NEXT) { if (!repeat) set_tab(s_tab + (w == VK_PRIOR ? -1 : 1)); }
        else if (w == VK_UP || w == VK_DOWN) {
            int rows[SET_ITEMS], n = tab_rows(rows), k, pos = 0, tries = 0;
            for (k = 0; k < n; k++) if (rows[k] == s_sel) pos = k;
            do pos = (pos + (w == VK_UP ? n - 1 : 1)) % n;
            while (row_disabled(rows[pos]) && ++tries < n);   /* rows with nothing to change are skipped */
            select_row(rows[pos]);
            draw();
        } else if (is_text_row(s_sel) && w == VK_RETURN) {
            if (s_from_pad) settings_change(s_sel, 0);          /* A: the on-screen keyboard */
            else key_hook(VK_DOWN, 0, 1);                        /* Enter: on to the next line */
        } else if (is_text_row(s_sel) && w != VK_LEFT && w != VK_RIGHT) text_key(w, l);
        else if (w == VK_LEFT) settings_change(s_sel, -1);
        else if (w == VK_RIGHT) settings_change(s_sel, +1);
        else if ((w == VK_RETURN || w == VK_SPACE) && !repeat)
            settings_change(s_sel, enter_dir(s_sel));
        return 1;
    }
    if (w == VK_ESCAPE) {
        if (down && !repeat) {
            if (s_active) close_overlay();
            else open_overlay(0);
        }
        return 1;
    }
    if (!s_active)
        return s_next_key ? s_next_key(w, l, down) : 0;
    if (down && (w == VK_LEFT || w == VK_RIGHT || w == VK_TAB || w == 'A' || w == 'D')) {
        s_quit_yes = (w == VK_LEFT || w == 'A') ? 0 : (w == VK_RIGHT || w == 'D') ? 1 : !s_quit_yes;
        draw();
    } else if (down && !repeat && (w == VK_RETURN || w == VK_SPACE)) {
        if (s_quit_yes) quit_game();
        close_overlay();
    } else if (down && !repeat && w == 'Y') {
        quit_game();
    } else if (down && !repeat && w == 'N') {
        close_overlay();
    }
    return 1;
}

/* ---- controller 1 and the per-pass work ------------------------------------- */

static void pad_key(unsigned vk)
{
    s_from_pad = 1;
    key_hook(vk, 0, 1);
    s_from_pad = 0;
}

#ifdef __ANDROID__
/* Back from the Files app with the menu still open: the pictures put there, once a second. */
static void folder_tick(void)
{
    static DWORD at; int n;
    if (!s_folder || GetTickCount() - at < 1000) return;
    at = GetTickCount(); n = cvs2_border_count(); cvs2_border_rescan();
    if (cvs2_border_count() != n) draw();
}
#endif

static void pad_overlay_poll(void)
{
    static WORD prev;
    static DWORD rep;
    XINPUT_STATE st;
    WORD b, press, dirs, fire = 0;
    DWORD now = GetTickCount();

    if (xbox_InputHostState(0, &st) != ERROR_SUCCESS) { prev = 0; s_pad_valid = 1; return; }
    b = st.Gamepad.wButtons;
#ifdef __ANDROID__
    if (port_touch_editing()) {                     /* the menu is hidden behind the controls' editor: B ends that */
        if (s_pad_valid && (b & XINPUT_GAMEPAD_B)) port_touch_edit_done();
        s_pad_valid = 0;
        return;
    }
#endif
    if (st.Gamepad.sThumbLX < -16000) b |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (st.Gamepad.sThumbLX > 16000)  b |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (st.Gamepad.sThumbLY > 16000)  b |= XINPUT_GAMEPAD_DPAD_UP;
    if (st.Gamepad.sThumbLY < -16000) b |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (!s_pad_valid) { prev = b; s_pad_valid = 1; return; }   /* what was held when it opened is not a press */
    if (s_capture >= 0 && ((b & ~prev) || now - s_capture_t > 10000)) { s_capture = -1; prev = b; draw(); return; }   /* a key is asked for, not a button */
    press = (WORD)(b & ~prev);
    dirs = (WORD)(b & 0x000F);
    prev = b;
    if (press & 0x000F) { fire = (WORD)(press & 0x000F); rep = now + 350; }
    else if (dirs && now >= rep) { fire = dirs; rep = now + 110; }   /* held: repeat */
    if (s_active && s_settings && s_osk) {          /* the on-screen keyboard */
        if (fire & XINPUT_GAMEPAD_DPAD_UP) osk_move(0, -1);
        else if (fire & XINPUT_GAMEPAD_DPAD_DOWN) osk_move(0, 1);
        else if (fire & XINPUT_GAMEPAD_DPAD_LEFT) osk_move(-1, 0);
        else if (fire & XINPUT_GAMEPAD_DPAD_RIGHT) osk_move(1, 0);
        if (press & XINPUT_GAMEPAD_A) osk_press();
        if (press & XINPUT_GAMEPAD_B) text_backspace();
        if (press & XINPUT_GAMEPAD_X) text_insert(' ');
        if (press & XINPUT_GAMEPAD_Y) s_osk_shift = !s_osk_shift;
        if (press & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)) s_osk = 0;
        if (fire || press) draw();
        return;
    }
    if (press & XINPUT_GAMEPAD_A) pad_key(VK_RETURN);
    if (press & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START)) pad_key(VK_ESCAPE);
    if (s_active && s_settings && (press & XINPUT_GAMEPAD_LEFT_SHOULDER)) pad_key(VK_PRIOR);
    if (s_active && s_settings && (press & XINPUT_GAMEPAD_RIGHT_SHOULDER)) pad_key(VK_NEXT);
    if (s_active) {
        if (fire & XINPUT_GAMEPAD_DPAD_UP) pad_key(VK_UP);
        else if (fire & XINPUT_GAMEPAD_DPAD_DOWN) pad_key(VK_DOWN);
        else if (fire & XINPUT_GAMEPAD_DPAD_LEFT) pad_key(VK_LEFT);
        else if (fire & XINPUT_GAMEPAD_DPAD_RIGHT) pad_key(VK_RIGHT);
    }
}

/* The waiting card: a session waits for the other player before the game's first frame, so there is nothing on the screen but
 * this. The whole window is covered. */
#define WAIT_BASE_W 640
#define WAIT_BASE_H 270
static int s_wait_on;
static void draw_wait(int mode, const char *status)
{
    Canvas c;
    UiFonts f;
    RECT dr, band, t;
    int dw, dh, dx, dy;
    float s;

    if (!canvas_begin(&c))
        return;
    s = fit_scale(&c, WAIT_BASE_W, WAIT_BASE_H) * 0.8f;
    if (s * WAIT_BASE_W < 300) s = fit_scale(&c, WAIT_BASE_W, WAIT_BASE_H);
    ui_fonts_make(&f, s);
    dw = ui_px(&f, WAIT_BASE_W); dh = ui_px(&f, WAIT_BASE_H);
    dx = (c.cw - dw) / 2; dy = (c.ch - dh) / 2;
    SetRect(&dr, dx, dy, dx + dw, dy + dh);
    IntersectClipRect(c.mdc, dr.left, dr.top, dr.right, dr.bottom);
    ui_background(c.mdc, &dr);
    SetRect(&band, dx + ui_px(&f, 30), dy + ui_px(&f, 14), dx + dw - ui_px(&f, 28), dy + ui_px(&f, 94));
    ui_header(c.mdc, &f, &band, STRIP_TEXT, mode == 1 ? "HOSTING" : "JOINING");
    SetRect(&t, dx + ui_px(&f, 30), dy + ui_px(&f, 104), dx + dw - ui_px(&f, 30), dy + ui_px(&f, 140));
    ui_text(c.mdc, f.body, UI_FLAME_HI, &t, status, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SetRect(&t, dx + ui_px(&f, 30), dy + ui_px(&f, 146), dx + dw - ui_px(&f, 30), dy + dh - ui_px(&f, 34));
    ui_panel(c.mdc, &f, &t);
    InflateRect(&t, -ui_px(&f, 14), -ui_px(&f, 12));
    ui_text(c.mdc, f.body, UI_TEXT, &t, mode == 1
        ? "The match starts when the other player joins this PC's address. To stop waiting: F1, then End the session on the DIRECT tab."
        : "The match starts when the host answers. To stop trying: F1, then End the session on the DIRECT tab.", DT_LEFT | DT_WORDBREAK);
    ui_frame(c.mdc, &f, &dr);
    SelectClipRgn(c.mdc, NULL);
    ui_fonts_free(&f);
    canvas_end(&c, 0, 0, c.cw, c.ch);               /* all of it opaque: the game has drawn nothing yet */
}

static void wait_tick(void)
{
    static char last[200];
    static DWORD t;
    int mode = cvs2_room_active() ? 0 : cvs2_net_waiting();            /* in a room its window shows how things are */
    HWND game = xbox_fb_window();
    char st[128], key[200];
    RECT cr;
    POINT o = { 0, 0 };

    if (!mode || !game || IsIconic(game)) {
        if (s_wait_on) {
            s_wait_on = 0;
            last[0] = 0;
            if (s_win && !s_active) ShowWindow(s_win, SW_HIDE);
        }
        return;
    }
    if (GetTickCount() - t < 200) return;
    t = GetTickCount();
    if (!overlay_window()) return;
    cvs2_net_status(st, sizeof st);
    if (st[0] >= 'a' && st[0] <= 'z') st[0] = (char)(st[0] - 'a' + 'A');
    GetClientRect(game, &cr);
    game_origin(game, &o);
    snprintf(key, sizeof key, "%d|%s|%ld|%ld|%ld|%ld", mode, st, o.x, o.y, cr.right, cr.bottom);
    if (!s_wait_on || strcmp(key, last) || !IsWindowVisible(s_win)) {
        snprintf(last, sizeof last, "%s", key);
        s_wait_on = 1;
        draw_wait(mode, st);
        ShowWindow(s_win, SW_SHOWNOACTIVATE);
    }
}

/* The room's or session's pause: a strip along the bottom of the picture that says who paused and for how long yet, then the count
 * back to the fight in the middle. */
static HWND s_pzw;
static void pause_draw(int x, int y, int w, int h, int phase, int by, int secs, int mine)
{
    HDC sdc = GetDC(NULL), dc = CreateCompatibleDC(sdc);
    BITMAPINFO bi; void *bits = NULL; HBITMAP bm; HGDIOBJ ob; UiFonts f, big; RECT r; char t[80], who[40]; uint32_t *px;
    int i, hot = phase == 2 || secs <= 5;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm || !bits) { if (bm) DeleteObject(bm); DeleteDC(dc); ReleaseDC(NULL, sdc); return; }
    ob = SelectObject(dc, bm); px = (uint32_t *)bits; SetBkMode(dc, TRANSPARENT);
    if (!cvs2_room_player_name(by, who, sizeof who)) snprintf(who, sizeof who, "Player %d", by + 1);
    ui_fonts_make(&f, phase == 1 ? (float)h / 52.0f : (float)h / 290.0f);
    ui_fonts_make(&big, phase == 1 ? (float)h / 62.0f : (float)h / 130.0f);
    SetRect(&r, 0, 0, w, h);
    ui_plate(dc, &r, UI_PLATE, UI_INK, 0, 1.0f, phase == 1 ? h / 26.0f : h / 60.0f);
    if (phase == 2) {
        SetRect(&r, 0, h * 5 / 100, w, h * 23 / 100); ui_title_text(dc, f.title, &r, "GET READY", DT_CENTER, ui_px(&f, 2));
        SetRect(&r, w / 20, h * 23 / 100, w - w / 20, h * 33 / 100); ui_text(dc, f.head, UI_WHITE, &r, "Play goes on in", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SetRect(&r, 0, h * 34 / 100, w, h * 92 / 100); snprintf(t, sizeof t, "%d", secs); ui_title_text(dc, big.title, &r, t, DT_CENTER, ui_px(&big, 2));
    } else {
        SetRect(&r, h / 3, 0, w * 27 / 100, h); ui_title_text(dc, big.title, &r, "PAUSED", DT_LEFT, ui_px(&f, 2));
        SetRect(&r, w * 30 / 100, h * 8 / 100, w * 84 / 100, h * 52 / 100); snprintf(t, sizeof t, "by %s", mine ? "you" : who);
        ui_text(dc, f.head, UI_WHITE, &r, t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SetRect(&r, w * 30 / 100, h * 50 / 100, w * 84 / 100, h * 94 / 100);
        if (mine) ui_prompt_text(dc, &f, f.key, UI_TEXT, &r, cvs2_prompt_style() == PR_KEYS ? "Your Start key goes on with the fight" : "{START} goes on with the fight", DT_LEFT | DT_VCENTER, cvs2_prompt_style());
        else ui_text(dc, f.key, UI_TEXT, &r, "The fight goes on at 0", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SetRect(&r, w * 84 / 100, 0, w - h / 6, h);
        snprintf(t, sizeof t, secs >= 60 ? "%d:%02d" : "%d", secs >= 60 ? secs / 60 : secs, secs % 60);
        if (hot) ui_edge_text(dc, big.title, UI_RED_HOT, &r, t, DT_CENTER, ui_px(&big, 2)); else ui_title_text(dc, big.title, &r, t, DT_CENTER, ui_px(&big, 2));
    }
    ui_fonts_free(&f); ui_fonts_free(&big);
    GdiFlush();
    for (i = 0; i < w * h; i++) px[i] |= 0xFF000000u;
    {
        POINT pt = { x, y }, src = { 0, 0 }; SIZE sz = { w, h }; BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(s_pzw, sdc, &pt, &sz, dc, &src, 0, &bf, ULW_ALPHA);
    }
    SelectObject(dc, ob); DeleteObject(bm); DeleteDC(dc); ReleaseDC(NULL, sdc);
}
static void pause_tick(void)
{
    extern int cvs2_net_pause(int *by, int *secs), cvs2_net_seat(void);
    static char last[96]; char key[96]; HWND game = xbox_fb_window(); RECT cr; POINT o = { 0, 0 };
    int by = 0, secs = 0, phase = cvs2_net_pause(&by, &secs), gw, gh, x, y, w, h;
    if (!phase || !game || IsIconic(game)) { if (last[0]) { last[0] = 0; if (s_pzw) ShowWindow(s_pzw, SW_HIDE); } return; }
    GetClientRect(game, &cr); game_origin(game, &o);
    gh = cr.bottom; gw = gh * 4 / 3 > cr.right ? cr.right : gh * 4 / 3;      /* the 4:3 picture */
    if (gw < 100) return;
    w = phase == 1 ? gw : gw * 38 / 100; h = phase == 1 ? gh * 11 / 100 : gh * 50 / 100;
    x = o.x + (cr.right - w) / 2; y = o.y + (phase == 1 ? gh - h : gh * 25 / 100);
    snprintf(key, sizeof key, "%d|%d|%d|%d|%d|%d|%d|%d", phase, by, secs, x, y, w, h, cvs2_prompt_style());
    if (!strcmp(key, last)) return;
    if (!s_pzw) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "Cvs2Pause"; RegisterClassA(&wc);
        s_pzw = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "Cvs2Pause", "", WS_POPUP, x, y, w, h, game, NULL, wc.hInstance, NULL);
        if (!s_pzw) return;
    }
    pause_draw(x, y, w, h, phase, by, secs, by == cvs2_net_seat());
    if (!last[0]) ShowWindow(s_pzw, SW_SHOWNOACTIVATE);
    strcpy(last, key);
}

/* A line at the foot of the picture for a few seconds: the hi-res textures are on their way, or in. */
static HWND s_ntw;
static char s_note[160];
static DWORD s_note_t;
static void note(const char *t) { snprintf(s_note, sizeof s_note, "%s", t); s_note_t = GetTickCount(); }
static void note_tick(void)
{
    static char last[220]; char key[220]; HWND game = xbox_fb_window(); RECT cr, r; POINT o = { 0, 0 };
    int w, h, x, y, i;
    if (!s_note[0]) return;
    if (GetTickCount() - s_note_t > 7000 || !game || IsIconic(game) || s_active) { if (last[0]) { last[0] = 0; if (s_ntw) ShowWindow(s_ntw, SW_HIDE); } if (GetTickCount() - s_note_t > 7000) s_note[0] = 0; return; }
    GetClientRect(game, &cr); game_origin(game, &o);
    w = cr.bottom * 4 / 3 > cr.right ? cr.right : cr.bottom * 4 / 3; h = cr.bottom * 7 / 100;
    if (w < 100 || h < 8) return;
    x = o.x + (cr.right - w) / 2; y = o.y + cr.bottom - h;
    snprintf(key, sizeof key, "%s|%d|%d|%d|%d", s_note, x, y, w, h);
    if (!strcmp(key, last)) return;
    if (!s_ntw) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "Cvs2Note"; RegisterClassA(&wc);
        s_ntw = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "Cvs2Note", "", WS_POPUP, x, y, w, h, game, NULL, wc.hInstance, NULL);
        if (!s_ntw) { s_note[0] = 0; return; }
    }
    {
        HDC sdc = GetDC(NULL), dc = CreateCompatibleDC(sdc); BITMAPINFO bi; void *bits = NULL; HBITMAP bm; HGDIOBJ ob; UiFonts f;
        POINT pt = { x, y }, src = { 0, 0 }; SIZE sz = { w, h }; BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (bm && bits) {
            ob = SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT); ui_fonts_make(&f, (float)h / 34.0f);
            SetRect(&r, 0, 0, w, h); ui_plate(dc, &r, UI_PLATE, UI_INK, 0, 1.0f, h / 26.0f);
            SetRect(&r, h / 2, 0, w - h / 2, h); ui_text(dc, f.key, UI_TEXT, &r, s_note, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            ui_fonts_free(&f); GdiFlush();
            for (i = 0; i < w * h; i++) ((uint32_t *)bits)[i] |= 0xFF000000u;
            UpdateLayeredWindow(s_ntw, sdc, &pt, &sz, dc, &src, 0, &bf, ULW_ALPHA);
            SelectObject(dc, ob);
        }
        if (bm) DeleteObject(bm);
        DeleteDC(dc); ReleaseDC(NULL, sdc);
    }
    ShowWindow(s_ntw, SW_SHOWNOACTIVATE);
    strcpy(last, key);
}

/* The hi-res textures' download (installer/texture_job.c, port/src/texture_job_posix.c). Only the player starts it, here or in Windows'
 * Setup. On Linux and Android one that was started and not finished goes on at the next start. It waits while a match is on. */
static void tex_tick(void)
{
    static int last = TJ_IDLE, held, looked, own;
    static DWORD drawn, t0;
    int st = tj_state();
    if (s_tex_removing > 1) {
        note(s_tex_removing == 2 ? "The hi-res textures are removed. The game's own pictures show from the next screen on." : "Some of the hi-res textures could not be removed. Try again after a restart.");
        cvs2_pack_rescan(); last = TJ_IDLE; s_tex_removing = 0; s_tex_at = 0;
        if (s_active && s_settings) draw();
        return;
    }
    if (s_tex_removing) return;
    if (st != last) {
        char line[220]; tj_text(line, sizeof line);
        fprintf(stderr, "[TEXTURES] %s\n", line);
        last = st; s_tex_at = 0;
        if (st == TJ_DONE) { cvs2_pack_rescan(); cvs2_ini_put_str("display", "textures_auto", "0"); note("The hi-res textures are installed. They show from the next screen on."); }
        else if (st == TJ_FAILED && !own) note("The hi-res textures could not be downloaded. The settings menu, VIDEO, says why.");
        if (s_active && s_settings) draw();
    } else if (st == TJ_RUNNING && s_active && s_settings && s_tab == TAB_VIDEO && GetTickCount() - drawn >= 250) { drawn = GetTickCount(); draw(); }
    if (st == TJ_RUNNING) { if (online() && !held) { held = 1; tj_stop(); } return; }
    if (online()) return;
    if (held) { held = 0; tj_start(); return; }
    if (looked) return;
    if (!t0) t0 = GetTickCount();
    if (GetTickCount() - t0 < 8000) return;
    looked = 1;
    {
        const char *e = getenv("CVS2_TEXTURE_AUTO");          /* tests: 0 never, 1 on Windows too */
        int want = e && *e ? *e != '0' : -1;
#ifdef _WIN32
        if (want < 0) want = 0;
#else
        extern int port_pack_ours(void);
        if (want < 0) want = !getenv("RECOMP_HEADLESS") && cvs2_ini_int("display", "textures_auto", 0);
        if (!port_pack_ours()) want = 0;
#endif
        if (want <= 0 || !s_hires || cvs2_pack_count()) return;
#ifdef __ANDROID__
        if (!port_android_unmetered()) { note("Hi-res textures: MENU, then VIDEO, goes on with the download. Best on Wi-Fi."); return; }
#endif
        own = 1;
        tj_start();
        if (tj_state() == TJ_RUNNING) {
            char t[160];
#ifdef __ANDROID__
            snprintf(t, sizeof t, "Going on with the hi-res textures (%d MB) while you play. MENU, then VIDEO, stops it.", tj_mb());
#else
            snprintf(t, sizeof t, "Going on with the hi-res textures (%d MB) while you play. F1, then VIDEO, stops it.", tj_mb());
#endif
            note(t);
        }
    }
}

/* The run before this one crashed or hung: say once where its log can go. */
static void trouble_tick(void)
{
    extern uint32_t cvs2_gpu_flips(void);
    static int done;
    if (done || s_active || s_note[0] || cvs2_gpu_flips() < 240) return;
    done = 1;
    if (!getenv("RECOMP_HEADLESS") && cvs2_report_trouble())
#ifdef __ANDROID__
        note("The game stopped last time. To send its log: MENU, GAME, Report a problem.");
#else
        note("The game stopped last time. To send its log: F1, GAME, Report a problem.");
#endif
}

/* The pads are the game's only while its window (or the room's it is in) is in front: other programs use them too. */
extern volatile int cvs2_pad_behind;
static void front_tick(void)
{
#ifdef _WIN32                                       /* elsewhere port/src/window.c says it */
    static int any = -1; HWND g = xbox_fb_window(), f = GetForegroundWindow(); DWORD pid = 0;
    if (any < 0) any = getenv("CVS2_PAD_ALWAYS") != NULL || getenv("RECOMP_HEADLESS") != NULL;       /* tests: several games on one screen */
    if (any || !g || !f) { cvs2_pad_behind = 0; return; }
    GetWindowThreadProcessId(f, &pid);
    cvs2_pad_behind = !(pid == GetCurrentProcessId() || f == GetAncestor(g, GA_ROOT));
#endif
}

static int in_front(void) { return !cvs2_pad_behind; }
static volatile int s_want_live;
void cvs2_overlay_open_live(void) { s_want_live = 1; }          /* any thread: DIRECT, at the Xbox Live line (cvs2_live.c) */
static void tick(void)
{
    front_tick(); pause_tick(); tex_tick(); trouble_tick(); note_tick();
    if (s_want_live && !s_active) { s_want_live = 0; s_tab = TAB_DIRECT; open_overlay(1); s_sel = IT_LIVE; draw(); }
    cvs2_prompt_poll();                             /* the pad in use, for the prompts (cvs2_prompt.c) */
    if (s_active) {
        HWND game = xbox_fb_window();
        RECT cr;
        POINT o = { 0, 0 };
        static int drawn_style = -1;
        pad_overlay_poll();
#ifdef __ANDROID__
        folder_tick();
#endif
        if (s_active && (cvs2_prompt_style() * 16 + cvs2_prompt_pad_style() * 2 + cvs2_prompt_model()) * 4 + cvs2_report_state() != drawn_style) {   /* another device: redraw */
            drawn_style = (cvs2_prompt_style() * 16 + cvs2_prompt_pad_style() * 2 + cvs2_prompt_model()) * 4 + cvs2_report_state();
            draw();
        }
        if (!s_active || !game || IsIconic(game))
            return;
        if (s_win && !IsWindowVisible(s_win)) {     /* hidden behind our back: show it again, on top */
            ShowWindow(s_win, SW_SHOWNOACTIVATE);
            SetWindowPos(s_win, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            s_cw = 0;
        }
        if (s_settings && s_tab == TAB_ROOM) {      /* the search's progress, and the firewall's */
            static int last_n = -1, fw_seen = -1;
            int st = cvs2_find_state(), n = cvs2_find_count(), fw = cvs2_fw_state() * 2 + cvs2_fw_busy();
            if (st != s_find_seen || n != last_n || fw != fw_seen) {
                if (s_find_seen == 1 && st == 2 && n && (s_search_user || !s_addr_txt[0]) && !room_now()) found_fill(0);
                if (st == 2) s_search_user = 0;
                s_find_seen = st; last_n = n; fw_seen = fw;
                draw();
                return;
            }
        }
        if (s_settings && cvs2_net_session()) {     /* the session's ping, state and delay */
            static DWORD drawn;
            if (GetTickCount() - drawn >= 500) { drawn = GetTickCount(); draw(); return; }
        }
        GetClientRect(game, &cr);
        game_origin(game, &o);
        if (cr.right != s_cw || cr.bottom != s_ch || o.x != s_ox || o.y != s_oy)
            draw();
        return;
    }
    wait_tick();
    if (s_unblock_wait) {                           /* the press that closed it is not also a press in the game */
        XINPUT_STATE st;
        if (xbox_InputHostState(0, &st) != ERROR_SUCCESS
            || (st.Gamepad.wButtons == 0 && st.Gamepad.sThumbLX > -16000 && st.Gamepad.sThumbLX < 16000
                && st.Gamepad.sThumbLY > -16000 && st.Gamepad.sThumbLY < 16000)
            || GetTickCount() - s_unblock_t > 2000) {
            xbox_input_block = 0;
            s_unblock_wait = 0;
            s_chord_held = 1;                       /* buttons still down from closing it do not open it again */
        }
    } else {                                        /* Back + Start, either one first: settings */
        XINPUT_STATE st;
        int chord = xbox_InputHostState(0, &st) == ERROR_SUCCESS
                    && (st.Gamepad.wButtons & XINPUT_GAMEPAD_BACK) && (st.Gamepad.wButtons & XINPUT_GAMEPAD_START);
        if (chord && !s_chord_held)
            open_overlay(1);
        s_chord_held = chord;
    }
}

/* The game is paused while a menu is up, so no new frame then is not a freeze (cvs2_diag.c). */
int cvs2_overlay_shown(void) { return s_active; }          /* also online, where the game goes on behind it */
int cvs2_overlay_active(void) { return (s_active && s_paused) || cvs2_net_waiting(); }

/* Every video setting in effect and the window it is shown in, for the log's [VIDEO] lines (cvs2_diag.c): at the first
 * frame, when the settings menu closes, when the window changes, and in every freeze or crash report. */
void cvs2_overlay_video_line(char *out, size_t n)
{
    HWND game = xbox_fb_window();
    RECT r = {0, 0, 0, 0};
    HMONITOR mon = game ? MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST) : NULL;
    MONITORINFOEXA mi;
    DEVMODEA dm;
    int hz = 0;

    if (game) GetClientRect(game, &r);
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (mon && GetMonitorInfoA(mon, (MONITORINFO *)&mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm))
        hz = (int)dm.dmDisplayFrequency;
    snprintf(out, n, "render scale %s, upscaling %s, sprite filter %s (smoothing %s, sharpen %s), %s %ldx%ld at %d Hz, stretch %s, "
             "border %s, vsync %s, hi-res textures %s%s",
             SET_RES[s_scale - 1], SET_OFFON[s_upscaling], SET_SPRITE[s_sprite], SET_LEVEL[s_smooth], SET_LEVEL[s_sharpen],
             xbox_fb_is_fullscreen() ? "fullscreen" : "window", (long)r.right, (long)r.bottom, hz, SET_OFFON[s_stretch],
             SET_OFFON[cvs2_border_current() >= 0], SET_OFFON[s_vsync], SET_OFFON[s_hires], cvs2_pack_count() ? "" : " (no pack installed)");
}

/* Written only when something differs from the last [VIDEO] line. */
static void log_video(const char *why)
{
    static char last[512];
    char line[512];
    SYSTEMTIME st;
    cvs2_overlay_video_line(line, sizeof line);
    if (!strcmp(line, last))
        return;
    strcpy(last, line);
    GetLocalTime(&st);
    fprintf(stderr, "[VIDEO] %02d:%02d:%02d %s: %s\n", st.wHour, st.wMinute, st.wSecond, why, line);
}

void cvs2_overlay_log_video(const char *why) { log_video(why); }

/* F11, Alt+Enter and the menu's Fullscreen line all end here: kept for the next start. */
static void fullscreen_changed(int fullscreen)
{
    cfg_put("fullscreen", fullscreen != 0);
    if (!fullscreen && s_win_due) window_apply();   /* else it is the size it was, which the player may have pulled */
    log_video(fullscreen ? "fullscreen on" : "fullscreen off");
}

/* The drawing thread, at the end of every flip. */
void cvs2_overlay_flip_wait(void)
{
    if (!s_active || !s_paused) return;
    while (s_active && s_paused) Sleep(5);
    cvs2_frame_held = 1;                            /* the time in the menu is not caught up on (cvs2_frame.c) */
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void cvs2_overlay_init(void)                        /* after the bot's and the unlock switch's */
{
    s_scale = clamp(cfg_get("resolution_scale", 1), 1, 3);
    s_winsize = clamp(cfg_get("window_scale", 2), 1, 4);
    s_stretch = cfg_get("stretch", 0) != 0;
    s_vsync = cfg_get("vsync", 1) != 0;
    if (getenv("RECOMP_PRESENT_VSYNC"))             /* a developer's explicit choice */
        s_vsync = getenv("RECOMP_PRESENT_VSYNC")[0] != '0';
    s_upscaling = cfg_get("upscaling", 0) != 0;
    s_hires = cfg_get("hires_textures", 1) != 0;
    s_sprite = clamp(cfg_get("sprite_filter", 0), 0, 3);
    s_smooth = clamp(cfg_get("sprite_smoothing", 0), 0, 2);
    s_sharpen = clamp(cfg_get("sprite_sharpen", 0), 0, 2);
    s_auto = cfg_get("online_auto", 1) != 0;
    gpu_present_set_stretch(s_stretch);
    video_send();
    cvs2_border_init();
    xbox_input_back_start = 1;
    xbox_fb_fullscreen_changed = fullscreen_changed;
    s_next_key = xbox_fb_key_hook;
    xbox_fb_key_hook = key_hook;
    { extern void sdl3pad_set_focus_check(int (*)(void)); sdl3pad_set_focus_check(in_front); }
    xbox_fb_tick_hook = tick;
}
