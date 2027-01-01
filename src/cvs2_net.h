/* cvs2_net.h - what netplay (src/cvs2_netplay.c) tells the room, the menus and the reports. */
#ifndef CVS2_NET_H
#define CVS2_NET_H
#include <stddef.h>
#include <stdint.h>

/* Versus' match as the frames so far have it. It goes back and forth with the game's state in a rollback, so a result counts only
 * when no frame up to it can change any more (cvs2_net_confirmed). */
typedef struct {
    uint32_t start, end;             /* the frames, + 1, it began and was decided in; 0: not yet */
    uint32_t dmg[2];                 /* health taken from the other side */
    int16_t  hp[2], top[2];          /* of the fighter on now, and of a full one */
    int8_t   winner;                 /* 0, 1, -1 a draw */
    uint8_t  n[2], lost[2];          /* fighters in the team; rounds lost, a fighter each but in Single */
    uint8_t  ko, phase;              /* the last round ended by a K.O.; the round's phase a frame ago */
    int8_t   team[2][3], groove[2];
    uint8_t  pad[1];
    uint32_t since; uint8_t pz, by, shut, pad2;     /* the pause: since when, 0 none 1 paused 2 going on again, whose + 1 */
} CvS2Match;
#define CVS2_MATCH_STATE 64
void cvs2_net_match(CvS2Match *m);
int  cvs2_match_on(void);                            /* from the first round until it is decided */
void cvs2_net_match_start(void);                     /* the hooks, from cvs2_replay.c */
void cvs2_net_match_end(void);

int  cvs2_net_session(void);                         /* two PCs; not a spectator */
int  cvs2_net_watching(void);
int  cvs2_net_shared(void);                          /* either: the game follows inputs from elsewhere */
int  cvs2_net_seat(void);                            /* 0, 1; -1 */
int  cvs2_net_walking(void);                         /* on its way to the team select */
void cvs2_net_versus(int type, int stage);           /* go there: 0 Ratio, 1 3 on 3, 2 Single; stage 0-11, -1 left to the players */
uint32_t cvs2_net_frame_now(void), cvs2_net_confirmed(void), cvs2_net_frame_seen(void), cvs2_net_turns(void), cvs2_net_build_id(void);
void cvs2_net_watch_feed(uint32_t first, uint32_t count, const uint8_t *d);      /* 16 bytes a frame */
void cvs2_net_watch_info(uint32_t *frame, uint32_t *have);
void cvs2_net_upload_now(void);
int  cvs2_net_link(int *addr, int *refused, int *relay);        /* 1 connected; refused: 1 another version, 2 other settings, 3 another match */
void cvs2_net_pause_limit(int secs);
int  cvs2_net_pause(int *by, int *secs);             /* 0, 1 paused, 2 about to go on */
void cvs2_net_title(const char *s);                  /* in the window's title */
int  cvs2_net_waiting(void);
#endif
