#ifndef DISC_H
#define DISC_H
#include <stdint.h>
/* a disc image: CUE + BIN */
typedef struct { char file[108]; uint32_t lba, pre, end, off; uint8_t audio, wave; } Track;    /* lba = where the track proper starts; pre = its pregap; off = bytes into the file at lba */
extern Track trk[100]; extern int ntrk;         /* 1..ntrk */
int disc_cue(const char *name);                 /* 1 = image ready */
int disc_raw(uint32_t lba, uint8_t *raw);       /* a data sector from the image, all 2352 bytes */
int disc_find(const char *name, uint32_t *lba, uint32_t *size);     /* a file in the image's root folder */
extern char disc_err[160];
/* the host's files */
void disc_close(void); void *hf_open(const char *name); long hf_read(void *f, uint32_t pos, void *buf, long n); uint32_t hf_size(void *f); void hf_close(void *f); int hf_save(const char *name, const void *b, long n);

/* --- CD sound: the game's side */
void music_init(void); void music_play(uint32_t lba); void music_stop(void);
void xa_sector(const uint8_t *raw); void xa_stop(void);
extern volatile uint16_t cd_mix[4]; extern volatile int cd_quiet;     /* controller's own volume: LL LR RL RR, 0x80 = 1 */
/* the reader's side: may block on the disk. 1 = did something, call again */
int music_step(void); void music_close(void);
/* the player's side: 1 = buf filled, 0 = silence */
int cd_audio(int16_t *buf, int frames);
extern uint32_t music_under;
#endif
