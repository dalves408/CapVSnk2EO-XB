/* cvs2_replay.h - matches kept as files and played back (src/cvs2_replay.c). */
#ifndef CVS2_REPLAY_H
#define CVS2_REPLAY_H
#include <stdint.h>
#include <windows.h>

typedef struct {
    char       path[MAX_PATH];
    SYSTEMTIME when;
    uint32_t   frames;                       /* of the fights themselves, 60 a second */
    int8_t     team[2][3], n[2], groove[2];  /* fighters as cvs2_bot.c numbers them; groove 0 C to 5 K, 6 and 7 the players' own */
    int8_t     winner;                       /* 0, 1, -1 a draw */
    uint8_t    online, seat, bots;           /* seat: the side this PC played online; bots: 1 and 2, the sides the bot played */
} ReplayInfo;

int  cvs2_replay_can(void);                          /* this build records and plays (USA) */
int  cvs2_replay_saving(void);                       /* matches are saved by themselves */
void cvs2_replay_saving_set(int on);
int  cvs2_replay_list(ReplayInfo *out, int max);     /* newest first; the count */
int  cvs2_replay_play(const char *path);             /* 0: not a replay of this game. Begins within a second or two */
int  cvs2_replay_delete(const char *path);           /* to the recycle bin */
int  cvs2_replay_on(void);                           /* one is playing, or about to */
int  cvs2_replay_serial(void);                       /* changes when a file is added or goes */
void cvs2_replay_init(void);

/* the hooks */
void cvs2_replay_top(void);                          /* between two frames, on the game's thread; never in a frame run again */
#define CVS2_REPLAY_STATE 16
void cvs2_replay_state(uint8_t *b, int load);        /* goes back and forth with the game's own state */
int  cvs2_replay_fighter(uint32_t w, int side, uint16_t *in);    /* 1: the bot's keys of the recorded match */
void cvs2_replay_bot(uint32_t w, int side, uint16_t in);         /* the bot plays this frame with these */
void cvs2_replay_keys(uint32_t w, int side);                    /* tests */
#endif
