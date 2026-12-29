#ifndef SMOOTH_H
#define SMOOTH_H
#include <stdint.h>
extern int pace_rate;                          /* pictures a second in a race: 25 (the game's own), 30, or 0 for as many as it can draw */
extern int pace_chosen;                        /* it was changed in the game's menu */
extern uint32_t pace_frames, pace_skipped, pace_extra;      /* race steps, steps with no picture, pictures between steps */
extern uint32_t pace_moment;                   /* the moment of the race that the last picture showed, on the clock's scale */
int pace_racing(void);
void host_show(void);                          /* the game has just flipped: put it on the screen now */
#endif
