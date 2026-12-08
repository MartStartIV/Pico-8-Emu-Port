#ifndef P8_AUDIO_H
#define P8_AUDIO_H

extern int p8_audio_ok;
extern int p8_audio_calls;
extern int p8_audio_bytes;
void p8_audio_init(void);
void p8_audio_close(void);
void p8_audio_step(int frames_60hz);
void p8_sfx_play(int n, int ch, int offset, int length);
void p8_music_play(int n, int fade_ms, int ch_mask);

#endif
