#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "p8_hw.h"
#include "p8_audio.h"

#define SAMPLE_RATE 22050
#define TMP_PLAYER  "/tmp/p8_snd"
#define TMP_SFX_WAV "/tmp/p8_play.wav"
#define TMP_MUS_WAV "/tmp/p8_mus.wav"

int p8_audio_ok = 0;
int p8_audio_calls = 0;
int p8_audio_bytes = 0;
static pid_t sfx_pid = -1;
static pid_t mus_pid = -1;
static int sfx_cooldown = 0;
static double freq_lut[64];

static float osc_sample(int wave, double phase) {
    double p = phase - floor(phase);
    switch (wave & 7) {
        case 0: return (float)(1.0 - 4.0 * fabs(p - 0.5));
        case 1: return (float)(p < 0.875 ? (p / 0.875) * 2.0 - 1.0 : ((1.0 - p) / 0.125) * 2.0 - 1.0);
        case 2: return (float)(2.0 * p - 1.0);
        case 3: return (p < 0.5) ? 0.75f : -0.75f;
        case 4: return (p < 0.3125) ? 0.75f : -0.75f;
        case 5: return (float)(0.5 * (1.0 - 4.0 * fabs(p - 0.5)) + 0.5 * (1.0 - 4.0 * fabs(fmod(p * 2.0, 1.0) - 0.5)));
        case 6: return ((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f;
        default: return (float)sin(p * 6.28318530718);
    }
}

static int prepare_headless_player(void) {
    FILE *src = fopen("/mnt/sdcard/cubegm/video_player", "rb");
    if (!src) return 0;
    fseek(src, 0, SEEK_END);
    long sz = ftell(src);
    fseek(src, 0, SEEK_SET);
    if (sz <= 0 || sz > 1024 * 1024) { fclose(src); return 0; }

    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) { fclose(src); return 0; }
    fread(buf, 1, sz, src);
    fclose(src);

    for (long i = 0; i < sz - 8; i++) {
        if (memcmp(buf + i, "/dev/fb1", 8) == 0 || memcmp(buf + i, "/dev/dis", 8) == 0) {
            memcpy(buf + i, "/dev/nul", 8);
        }
    }

    unlink(TMP_PLAYER);
    FILE *dst = fopen(TMP_PLAYER, "wb");
    if (!dst) { free(buf); return 0; }
    fwrite(buf, 1, sz, dst);
    fclose(dst);
    free(buf);
    chmod(TMP_PLAYER, 0755);
    return 1;
}

static void write_wav_header(FILE *f, uint32_t data_bytes) {
    uint32_t riff_sz = 36 + data_bytes;
    uint32_t fmt_sz = 16;
    uint16_t pcm = 1, ch = 2, block_align = 4, bps = 16;
    uint32_t sr = SAMPLE_RATE, byte_rate = SAMPLE_RATE * 4;
    fwrite("RIFF", 1, 4, f); fwrite(&riff_sz, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt_sz, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&byte_rate, 4, 1, f);
    fwrite(&block_align, 2, 1, f); fwrite(&bps, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data_bytes, 4, 1, f);
}

static int render_sfx_wav(const char *path, int n, int offset, int length) {
    int sfx_id = n & 0x3F;
    int saddr = ADDR_SFX + sfx_id * 68;
    int speed = p8_mem[saddr + 65];
    if (speed <= 0) speed = 16;
    int start_n = offset > 0 ? (offset & 31) : 0;
    int end_n = (length > 0 && start_n + length <= 32) ? (start_n + length) : 32;
    if (end_n <= start_n) return 0;

    int spn = (SAMPLE_RATE * speed) / 120;
    if (spn < 32) spn = 32;
    int active_samples = (end_n - start_n) * spn;
    if (active_samples > SAMPLE_RATE * 6) active_samples = SAMPLE_RATE * 6;
    int total_samples = active_samples < 4800 ? 4800 : active_samples;

    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    write_wav_header(f, (uint32_t)(total_samples * 4));

    double phase = 0.0;
    int has_audio = 0;
    for (int i = 0; i < total_samples; i++) {
        if (i >= active_samples) {
            int16_t z = 0;
            fwrite(&z, 2, 1, f); fwrite(&z, 2, 1, f);
            continue;
        }
        int nidx = start_n + (i / spn);
        if (nidx >= end_n) nidx = end_n - 1;
        uint8_t lo = p8_mem[saddr + nidx * 2];
        uint8_t hi = p8_mem[saddr + nidx * 2 + 1];
        int pitch = lo & 0x3F;
        int wave = ((hi & 0x01) << 2) | (lo >> 6);
        int vol = (hi >> 1) & 0x07;

        int16_t smp = 0;
        if (vol > 0) {
            has_audio = 1;
            phase += freq_lut[pitch] / (double)SAMPLE_RATE;
            float v = osc_sample(wave, phase) * (vol / 7.0f) * 0.45f;
            smp = (int16_t)(v * 32000.0f);
        }
        fwrite(&smp, 2, 1, f);
        fwrite(&smp, 2, 1, f);
    }
    p8_audio_bytes = total_samples * 4;
    fclose(f);
    return has_audio;
}

static int render_music_wav(const char *path, int pat_start, int ch_mask) {
    int mask = (ch_mask > 0) ? (ch_mask & 0x0F) : 0x0F;
    int max_samples = SAMPLE_RATE * 3;
    int16_t *mix_buf = (int16_t *)calloc((size_t)max_samples * 2, sizeof(int16_t));
    if (!mix_buf) return 0;

    int pat = pat_start & 63;
    int cursor = 0;
    int steps = 0;
    while (pat >= 0 && pat < 64 && cursor < max_samples && steps++ < 16) {
        int maddr = ADDR_MUSIC + pat * 4;
        uint8_t b[4] = { p8_mem[maddr], p8_mem[maddr+1], p8_mem[maddr+2], p8_mem[maddr+3] };
        int pat_samples = 0;
        for (int c = 0; c < 4; c++) {
            if (!(mask & (1 << c)) || (b[c] & 0x40)) continue;
            int sfx_id = b[c] & 0x3F;
            int saddr = ADDR_SFX + sfx_id * 68;
            int speed = p8_mem[saddr + 65];
            if (speed <= 0) speed = 16;
            int spn = (SAMPLE_RATE * speed) / 120;
            int len_s = 32 * spn;
            if (len_s > pat_samples) pat_samples = len_s;
            double phase = 0.0;
            for (int i = 0; i < len_s && (cursor + i) < max_samples; i++) {
                int nidx = i / spn;
                uint8_t lo = p8_mem[saddr + nidx * 2];
                uint8_t hi = p8_mem[saddr + nidx * 2 + 1];
                int pitch = lo & 0x3F;
                int wave = ((hi & 0x01) << 2) | (lo >> 6);
                int vol = (hi >> 1) & 0x07;
                if (vol > 0) {
                    phase += freq_lut[pitch] / (double)SAMPLE_RATE;
                    int32_t acc = mix_buf[(cursor + i) * 2] + (int32_t)(osc_sample(wave, phase) * (vol / 7.0f) * 9500.0f);
                    if (acc > 32000) acc = 32000;
                    if (acc < -32000) acc = -32000;
                    mix_buf[(cursor + i) * 2] = (int16_t)acc;
                    mix_buf[(cursor + i) * 2 + 1] = (int16_t)acc;
                }
            }
        }
        if (pat_samples <= 0) break;
        cursor += pat_samples;
        if (b[2] & 0x80) break;
        if (b[1] & 0x80) {
            while (pat > 0 && !(p8_mem[ADDR_MUSIC + pat * 4] & 0x80)) pat--;
        } else {
            pat++;
        }
    }

    if (cursor <= 0) { free(mix_buf); return 0; }
    FILE *f = fopen(path, "wb");
    if (!f) { free(mix_buf); return 0; }
    write_wav_header(f, (uint32_t)(cursor * 4));
    fwrite(mix_buf, 4, (size_t)cursor, f);
    fclose(f);
    free(mix_buf);
    return 1;
}

static pid_t spawn_wav(const char *wav_path) {
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, 1);
            dup2(devnull, 2);
            close(devnull);
        }
        execl(TMP_PLAYER, "tc_snd", wav_path, (char *)NULL);
        _exit(1);
    }
    return pid;
}

void p8_audio_init(void) {
    for (int i = 0; i < 64; i++) freq_lut[i] = 440.0 * pow(2.0, (i - 33) / 12.0);
    p8_audio_ok = prepare_headless_player();
}

void p8_audio_close(void) {
    if (sfx_pid > 0) { kill(sfx_pid, SIGKILL); waitpid(sfx_pid, NULL, 0); sfx_pid = -1; }
    if (mus_pid > 0) { kill(mus_pid, SIGKILL); waitpid(mus_pid, NULL, 0); mus_pid = -1; }
}

void p8_sfx_play(int n, int ch, int offset, int length) {
    (void)ch;
    p8_audio_calls++;
    if (!p8_audio_ok) return;
    if (n < 0) {
        if (sfx_pid > 0) { kill(sfx_pid, SIGKILL); waitpid(sfx_pid, NULL, 0); sfx_pid = -1; }
        return;
    }
    if (sfx_pid > 0) {
        if (sfx_cooldown > 0 && waitpid(sfx_pid, NULL, WNOHANG) == 0) return;
        kill(sfx_pid, SIGKILL); waitpid(sfx_pid, NULL, 0); sfx_pid = -1;
    }
    if (mus_pid > 0) {
        kill(mus_pid, SIGKILL); waitpid(mus_pid, NULL, 0); mus_pid = -1;
    }
    unlink(TMP_SFX_WAV);
    if (render_sfx_wav(TMP_SFX_WAV, n, offset, length)) {
        sfx_pid = spawn_wav(TMP_SFX_WAV);
        sfx_cooldown = 8;
    }
}

void p8_music_play(int n, int fade_ms, int ch_mask) {
    (void)fade_ms;
    p8_audio_calls++;
    if (!p8_audio_ok) return;
    if (sfx_pid > 0) { kill(sfx_pid, SIGKILL); waitpid(sfx_pid, NULL, 0); sfx_pid = -1; }
    if (mus_pid > 0) { kill(mus_pid, SIGKILL); waitpid(mus_pid, NULL, 0); mus_pid = -1; }
    if (n < 0) return;
    if (render_music_wav(TMP_MUS_WAV, n, ch_mask)) {
        mus_pid = spawn_wav(TMP_MUS_WAV);
    }
}

void p8_audio_step(int frames_60hz) {
    (void)frames_60hz;
    if (sfx_cooldown > 0) sfx_cooldown--;
    if (sfx_pid > 0 && waitpid(sfx_pid, NULL, WNOHANG) > 0) sfx_pid = -1;
    if (mus_pid > 0 && waitpid(mus_pid, NULL, WNOHANG) > 0) mus_pid = -1;
}
