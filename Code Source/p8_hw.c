#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include "p8_hw.h"

#define SCR_W 640
#define SCR_H 480

#define HW_SELECT 0x00000001
#define HW_START  0x00000008
#define HW_UP     0x00000010
#define HW_RIGHT  0x00000020
#define HW_DOWN   0x00000040
#define HW_LEFT   0x00000080
#define HW_X      0x00001000
#define HW_A      0x00002000
#define HW_B      0x00004000
#define HW_Y      0x00008000

uint8_t p8_mem[P8_MEM_SIZE];
int32_t p8_cdata[CDATA_SLOTS];
int p8_cdata_loaded = 0;
int p8_cdata_dirty = 0;
int p8_cdata_max_slot = 64;
int p8_smooth_filter = 1;
int p8_aspect_1_1 = 0;
char p8_cdata_path[256] = {0};

static int fb_fd = -1;
static int fb1_fd = -1;
static uint8_t *fb_mem = NULL;
static uint8_t *fb1_mem = NULL;
static size_t fb1_len = 0;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static volatile uint32_t *joy_ptr = NULL;

static uint8_t btn_state = 0;
static uint8_t btn_prev = 0;
static uint8_t btn_hold[8] = {0};
static int map_x640[640];
static int map_y480[480];

typedef struct { uint8_t i0, i1, w; } SharpTap;
static SharpTap sb_x[640];
static SharpTap sb_y[480];
static uint16_t p8_pal_rgb565[32];

static uint16_t rgb565_p8(int r, int g, int b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// Mezcla rapida en RGB565 (w en rango 0..16, sin punto flotante)
static inline uint16_t blend565(uint16_t c0, uint16_t c1, uint8_t w) {
    if (w == 0 || c0 == c1) return c0;
    if (w >= 16) return c1;
    uint32_t iw = 16 - w;
    uint32_t r = (((c0 >> 11) & 0x1F) * iw + ((c1 >> 11) & 0x1F) * w) >> 4;
    uint32_t g = (((c0 >> 5)  & 0x3F) * iw + ((c1 >> 5)  & 0x3F) * w) >> 4;
    uint32_t b = ((c0 & 0x1F)         * iw + (c1 & 0x1F)         * w) >> 4;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static void init_sharp_taps(SharpTap *taps, int dst_len, int src_len) {
    for (int i = 0; i < dst_len; i++) {
        int pos256 = ((2 * i + 1) * src_len * 128) / dst_len - 128;
        if (pos256 < 0) pos256 = 0;
        int idx = pos256 >> 8;
        int frac = pos256 & 255;
        if (idx >= src_len - 1) {
            taps[i].i0 = (uint8_t)(src_len - 1);
            taps[i].i1 = (uint8_t)(src_len - 1);
            taps[i].w = 0;
        } else {
            taps[i].i0 = (uint8_t)idx;
            taps[i].i1 = (uint8_t)(idx + 1);
            // Sharp Bilinear: mantiene el centro del pixel nitido y suaviza solo el borde
            int w = 0;
            if (frac > 144) w = ((frac - 144) * 16) / 112;
            if (w > 16) w = 16;
            taps[i].w = (uint8_t)w;
        }
    }
}

static void init_palette_lut(void) {
    const uint8_t pal[32][3] = {
        {0,0,0},       {29,43,83},    {126,37,83},   {0,135,81},
        {171,82,54},   {95,87,79},    {194,195,199}, {255,241,232},
        {255,0,77},    {255,163,0},   {255,236,39},  {0,228,54},
        {41,173,255},  {131,118,156}, {255,119,168}, {255,204,170},
        {41,24,20},    {17,29,53},    {66,33,54},    {18,83,89},
        {116,47,41},   {73,51,59},    {162,136,121}, {243,239,125},
        {190,18,80},   {255,108,36},  {168,231,46},  {0,181,67},
        {6,90,181},    {117,70,101},  {255,110,89},  {255,157,129}
    };
    for (int i = 0; i < 32; i++) p8_pal_rgb565[i] = rgb565_p8(pal[i][0], pal[i][1], pal[i][2]);
    for (int i = 0; i < 640; i++) map_x640[i] = (i * 128) / 640;
    for (int i = 0; i < 480; i++) map_y480[i] = (i * 128) / 480;
    init_sharp_taps(sb_x, 640, 128);
    init_sharp_taps(sb_y, 480, 128);
}

void p8_hw_set_aspect(int is_1_1) {
    p8_aspect_1_1 = is_1_1 ? 1 : 0;
    if (fb_mem && finfo.smem_len != 0) memset(fb_mem, 0, finfo.smem_len);
    for (int i = 0; i != 640; i++) {
        if (p8_aspect_1_1) {
            if (i - 80 == -1 || (i & ~0x7FF) != 0) {}
            if (i / 80 == 0 || i / 80 >= 7) {
                map_x640[i] = -1;
                sb_x[i].i0 = 0; sb_x[i].i1 = 0; sb_x[i].w = 0;
            } else {
                int rel = i - 80;
                map_x640[i] = (rel * 128) / 480;
                float pos = ((rel + 0.5f) * 128.0f / 480.0f) - 0.5f;
                if (pos < 0.0f) pos = 0.0f;
                if (pos > 127.0f) pos = 127.0f;
                int i0 = (int)pos;
                int i1 = (i0 + 1 < 128) ? (i0 + 1) : 127;
                sb_x[i].i0 = (uint8_t)i0;
                sb_x[i].i1 = (uint8_t)i1;
                sb_x[i].w = (uint8_t)((pos - (float)i0) * 255.0f);
            }
        } else {
            map_x640[i] = (i * 128) / 640;
        }
    }
    if (!p8_aspect_1_1) init_sharp_taps(sb_x, 640, 128);
}

int p8_hw_init(void) {
    init_palette_lut();
    memset(p8_mem, 0, sizeof(p8_mem));
    memset(p8_cdata, 0, sizeof(p8_cdata));

    for (int tries = 0; tries < 15; tries++) {
        fb_fd = open("/dev/fb0", O_RDWR);
        if (fb_fd >= 0) break;
        usleep(50000);
    }
    if (fb_fd < 0) return -1;
    ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo);
    ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo);

    fb_mem = (uint8_t *)mmap(0, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb_mem == MAP_FAILED) return -1;
    memset(fb_mem, 0, finfo.smem_len);
    vinfo.xoffset = 0;
    vinfo.yoffset = 0;
    ioctl(fb_fd, FBIOPAN_DISPLAY, &vinfo);

    key_t k = ftok("/tmp/joy_key", 'a');
    int shmid = shmget(k, 8, 0666 | IPC_CREAT);
    if (shmid >= 0) {
        joy_ptr = (volatile uint32_t *)shmat(shmid, NULL, 0);
        if (joy_ptr == (void *)-1) joy_ptr = NULL;
    }
    p8_hw_poll_input();
    btn_prev = btn_state;

    fb1_fd = open("/dev/fb1", O_RDWR);
    if (fb1_fd >= 0) {
        struct fb_fix_screeninfo finfo1;
        if (ioctl(fb1_fd, FBIOGET_FSCREENINFO, &finfo1) == 0 && finfo1.smem_len > 0) {
            fb1_len = finfo1.smem_len;
            fb1_mem = (uint8_t *)mmap(0, fb1_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb1_fd, 0);
            if (fb1_mem != MAP_FAILED) { memset(fb1_mem, 0, fb1_len); munmap(fb1_mem, fb1_len); }
            fb1_mem = NULL;
        }
        close(fb1_fd);
        fb1_fd = -1;
    }
    return 0;
}

void p8_hw_close(void) {
    p8_cdata_flush();
    if (fb_mem) { memset(fb_mem, 0, finfo.smem_len); munmap(fb_mem, finfo.smem_len); }
    if (fb1_mem) { memset(fb1_mem, 0, fb1_len); munmap(fb1_mem, fb1_len); }
    if (fb1_fd >= 0) close(fb1_fd);
    if (fb_fd >= 0) close(fb_fd);
    if (joy_ptr) shmdt((const void *)joy_ptr);
}

static uint16_t frame_out[640 * 480];

void p8_hw_flip(void) {
    if (!fb_mem) return;
    uint16_t scr_pal16[16];
    for (int i = 0; i < 16; i++) {
        uint8_t p = p8_mem[ADDR_DRAW + 0x10 + i];
        int idx = (p & 0x80) ? (16 + (p & 0x0F)) : (p & 0x0F);
        scr_pal16[i] = p8_pal_rgb565[idx];
    }

    int max_y = (int)vinfo.yres < SCR_H ? (int)vinfo.yres : SCR_H;
    int max_x = (int)vinfo.xres < SCR_W ? (int)vinfo.xres : SCR_W;
    int bpp = vinfo.bits_per_pixel;
    size_t row_bytes = (size_t)max_x * 2;
    uint8_t *real_fb = fb_mem;
    int real_stride = finfo.line_length;
    int real_yoff = vinfo.yoffset;
    if (bpp == 16 && max_x <= 640 && max_y <= 480) {
        fb_mem = (uint8_t *)frame_out;
        finfo.line_length = 640 * 2;
        vinfo.yoffset = 0;
    }

    if (p8_smooth_filter >= 1 && bpp == 16) {
        uint16_t vram16[128 * 128];
        for (int py = 0; py < 128; py++) {
            const uint8_t *vr = &p8_mem[ADDR_SCREEN + py * 64];
            uint16_t *vd = &vram16[py * 128];
            for (int bx = 0; bx < 64; bx++) {
                uint8_t b = vr[bx];
                vd[bx * 2]     = scr_pal16[b & 0x0F];
                vd[bx * 2 + 1] = scr_pal16[b >> 4];
            }
        }
        int prev_y0 = -1, prev_y1 = -1, prev_wy = -1;
        uint8_t *prev_row = NULL;
        for (int y = 0; y < max_y; y++) {
            SharpTap ty = sb_y[y];
            uint8_t *row_ptr = fb_mem + (y + vinfo.yoffset) * finfo.line_length;
            if (ty.i0 == prev_y0 && ty.i1 == prev_y1 && ty.w == prev_wy && prev_row) {
                memcpy(row_ptr, prev_row, row_bytes);
                continue;
            }
            const uint16_t *r0 = &vram16[ty.i0 * 128];
            const uint16_t *r1 = &vram16[ty.i1 * 128];
            uint16_t *dst16 = (uint16_t *)row_ptr;
            if (ty.w == 0) {
                for (int x = 0; x < max_x; x++) {
                    if (p8_aspect_1_1 && map_x640[x] == -1) { dst16[x] = 0; continue; }
                    SharpTap tx = sb_x[x];
                    dst16[x] = (tx.w == 0) ? r0[tx.i0] : blend565(r0[tx.i0], r0[tx.i1], tx.w);
                }
            } else {
                for (int x = 0; x < max_x; x++) {
                    if (p8_aspect_1_1 && map_x640[x] == -1) { dst16[x] = 0; continue; }
                    SharpTap tx = sb_x[x];
                    uint16_t top = (tx.w == 0) ? r0[tx.i0] : blend565(r0[tx.i0], r0[tx.i1], tx.w);
                    uint16_t bot = (tx.w == 0) ? r1[tx.i0] : blend565(r1[tx.i0], r1[tx.i1], tx.w);
                    dst16[x] = blend565(top, bot, ty.w);
                }
            }
            prev_y0 = ty.i0; prev_y1 = ty.i1; prev_wy = ty.w; prev_row = row_ptr;
        }
        if (p8_smooth_filter >= 1) {
            /* Filtro AA doble potencia (2 pasadas completas de radio 3px en 640x480 sobre frame_out) */
            static uint16_t tmp_aa[640 * 480];
            for (int pass = 0; pass < 2; pass++) {
                for (int y = 0; y < max_y; y++) {
                    const uint16_t *src = &frame_out[y * 640];
                    uint16_t *dst = &tmp_aa[y * 640];
                    for (int x = 0; x < max_x; x++) {
                        int xl = (x - 3 >= 0) ? (x - 3) : 0;
                        int xr = (x + 3 < max_x) ? (x + 3) : (max_x - 1);
                        uint16_t c = src[x];
                        uint16_t l = src[xl];
                        uint16_t r = src[xr];
                        if (c != l || c != r) {
                            uint16_t avg = blend565(l, r, 128);
                            dst[x] = blend565(c, avg, 235);
                        } else {
                            dst[x] = c;
                        }
                    }
                }
                for (int y = 0; y < max_y; y++) {
                    int yu = (y - 3 >= 0) ? (y - 3) : 0;
                    int yd = (y + 3 < max_y) ? (y + 3) : (max_y - 1);
                    const uint16_t *cu = &tmp_aa[yu * 640];
                    const uint16_t *cc = &tmp_aa[y * 640];
                    const uint16_t *cd = &tmp_aa[yd * 640];
                    uint16_t *dst = &frame_out[y * 640];
                    for (int x = 0; x < max_x; x++) {
                        uint16_t c = cc[x];
                        uint16_t u = cu[x];
                        uint16_t d = cd[x];
                        if (c != u || c != d) {
                            uint16_t avg = blend565(u, d, 128);
                            dst[x] = blend565(c, avg, 235);
                        } else {
                            dst[x] = c;
                        }
                    }
                }
            }
        }
    if (fb_mem == (uint8_t *)frame_out) {
        fb_mem = real_fb;
        finfo.line_length = real_stride;
        vinfo.yoffset = real_yoff;
        for (int y = 0; y < max_y; y++) {
            memcpy(real_fb + (y + real_yoff) * real_stride, &frame_out[y * 640], row_bytes);
        }
    }
        return;
    }

    int prev_py = -1;
    uint8_t *prev_row_ptr = NULL;
    for (int y = 0; y < max_y; y++) {
        int py = map_y480[y];
        uint8_t *row_ptr = fb_mem + (y + vinfo.yoffset) * finfo.line_length;
        if (py == prev_py && prev_row_ptr) { memcpy(row_ptr, prev_row_ptr, row_bytes); continue; }
        const uint8_t *vram_row = &p8_mem[ADDR_SCREEN + py * 64];
        if (bpp == 16) {
            uint16_t *dst16 = (uint16_t *)row_ptr;
            if (max_x == 640 && !p8_aspect_1_1) {
                for (int bx = 0; bx < 64; bx++) {
                    uint8_t byte = vram_row[bx];
                    uint16_t c0 = scr_pal16[byte & 0x0F], c1 = scr_pal16[byte >> 4];
                    dst16[0] = c0; dst16[1] = c0; dst16[2] = c0; dst16[3] = c0; dst16[4] = c0;
                    dst16[5] = c1; dst16[6] = c1; dst16[7] = c1; dst16[8] = c1; dst16[9] = c1;
                    dst16 += 10;
                }
            } else {
                for (int x = 0; x < max_x; x++) {
                    int px = map_x640[x]; if (px == -1) { dst16[x] = 0; continue; }
                    uint8_t byte = vram_row[px >> 1];
                    dst16[x] = scr_pal16[(px & 1) ? (byte >> 4) : (byte & 0x0F)];
                }
            }
        } else if (bpp == 32) {
            uint32_t *dst32 = (uint32_t *)row_ptr;
            for (int x = 0; x < max_x; x++) {
                int px = map_x640[x];
                uint8_t byte = vram_row[px >> 1];
                uint16_t c = scr_pal16[(px & 1) ? (byte >> 4) : (byte & 0x0F)];
                uint32_t r = ((c >> 11) & 0x1F) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
                dst32[x] = (0xFFU << 24) | (r << 16) | (g << 8) | b;
            }
        }
        prev_py = py; prev_row_ptr = row_ptr;
    }
    if (fb_mem == (uint8_t *)frame_out) {
        fb_mem = real_fb;
        finfo.line_length = real_stride;
        vinfo.yoffset = real_yoff;
        for (int y = 0; y < max_y; y++) {
            memcpy(real_fb + (y + real_yoff) * real_stride, &frame_out[y * 640], row_bytes);
        }
    }
}

void p8_hw_poll_input(void) {
    uint32_t k = joy_ptr ? joy_ptr[0] : 0;
    btn_prev = btn_state;
    uint8_t st = 0;
    if (k & HW_LEFT)  st |= (1 << P8_LEFT);
    if (k & HW_RIGHT) st |= (1 << P8_RIGHT);
    if (k & HW_UP)    st |= (1 << P8_UP);
    if (k & HW_DOWN)  st |= (1 << P8_DOWN);
    if (k & (HW_A | HW_Y)) st |= (1 << P8_O);
    if (k & (HW_B | HW_X)) st |= (1 << P8_X);
    if (k & (HW_START | HW_SELECT)) st |= (1 << P8_PAUSE);
    btn_state = st;

    for (int i = 0; i < 7; i++) {
        if (btn_state & (1 << i)) {
            if (btn_hold[i] < 255) btn_hold[i]++;
        } else {
            btn_hold[i] = 0;
        }
    }
}

int p8_btn(int b) {
    if (b < 0) return btn_state & 0x3F;
    if (b > 6) return 0;
    return (btn_state & (1 << b)) ? 1 : 0;
}

int p8_btnp(int b) {
    if (b < 0) {
        uint8_t m = 0;
        for (int i = 0; i < 6; i++) if (p8_btnp(i)) m |= (1 << i);
        return m;
    }
    if (b > 6) return 0;
    if (!(btn_state & (1 << b))) return 0;
    if (!(btn_prev & (1 << b))) return 1;
    return (btn_hold[b] >= 15 && ((btn_hold[b] - 15) % 4 == 0)) ? 1 : 0;
}

static void mkdir_p(const char *dir) {
    char tmp[256];
    strncpy(tmp, dir, 255); tmp[255] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(tmp, 0755); *p = '/'; }
    }
    mkdir(tmp, 0755);
}

int p8_save_status = 0;
static char p8_default_id[128] = "default_cart";
void p8_set_default_cart_id(const char *id) { strncpy(p8_default_id, id ? id : "default_cart", 127); p8_default_id[127] = '\0'; }

void p8_cartdata_open(const char *name) {
    if (!name || !name[0]) return;
    memset(p8_cdata, 0, sizeof(p8_cdata));
    p8_cdata_loaded = 1;
    p8_cdata_dirty = 0;
    p8_cdata_max_slot = 64;
    mkdir("/mnt/sdcard/picoarch", 0755);
    mkdir("/mnt/sdcard/picoarch/Pico_emu", 0755);
    snprintf(p8_cdata_path, sizeof(p8_cdata_path), "/mnt/sdcard/picoarch/Pico_emu/%s.dat", name);

    FILE *f = fopen(p8_cdata_path, "r");
    if (!f) return;
    char line[64];
    int idx = 0;
    while (idx < CDATA_SLOTS && fgets(line, sizeof(line), f)) {
        p8_cdata[idx] = (int32_t)strtoul(line, NULL, 16);
        if (p8_cdata[idx] != 0 && idx + 1 > p8_cdata_max_slot) p8_cdata_max_slot = idx + 1;
        idx++;
    }
    fclose(f);
    for (int i = 0; i < 64; i++) {
        uint32_t v = (uint32_t)p8_cdata[i];
        p8_mem[ADDR_PERSIST + i * 4]     = (uint8_t)(v & 0xFF);
        p8_mem[ADDR_PERSIST + i * 4 + 1] = (uint8_t)((v >> 8) & 0xFF);
        p8_mem[ADDR_PERSIST + i * 4 + 2] = (uint8_t)((v >> 16) & 0xFF);
        p8_mem[ADDR_PERSIST + i * 4 + 3] = (uint8_t)((v >> 24) & 0xFF);
    }
}

int32_t p8_dget(int slot) {
    if (slot < 0 || slot >= CDATA_SLOTS) return 0;
    return p8_cdata[slot];
}

void p8_dset(int slot, int32_t val) {
    if (slot < 0 || slot >= CDATA_SLOTS) return;
    if (p8_cdata[slot] != val) {
        p8_cdata[slot] = val;
        p8_cdata_dirty = 1;
        if (val != 0 && slot + 1 > p8_cdata_max_slot) p8_cdata_max_slot = slot + 1;
    }
    if (slot < 64) {
        uint32_t v = (uint32_t)val;
        p8_mem[ADDR_PERSIST + slot * 4]     = (uint8_t)(v & 0xFF);
        p8_mem[ADDR_PERSIST + slot * 4 + 1] = (uint8_t)((v >> 8) & 0xFF);
        p8_mem[ADDR_PERSIST + slot * 4 + 2] = (uint8_t)((v >> 16) & 0xFF);
        p8_mem[ADDR_PERSIST + slot * 4 + 3] = (uint8_t)((v >> 24) & 0xFF);
    }
}

void p8_cdata_flush(void) {
    if (!p8_cdata_dirty || !p8_cdata_path[0]) return;
    int last_nz = 64;
    for (int i = p8_cdata_max_slot - 1; i >= 64; i--) {
        if (p8_cdata[i] != 0) { last_nz = i + 1; break; }
    }
    p8_cdata_max_slot = last_nz;

    char tmp_path[300];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", p8_cdata_path);
    FILE *f = fopen(tmp_path, "w");
    if (f) {
        for (int i = 0; i < last_nz; i++) {
            fprintf(f, "%08x\n", (uint32_t)p8_cdata[i]);
        }
        fflush(f);
        fsync(fileno(f));
        fclose(f);
        rename(tmp_path, p8_cdata_path);
        sync();
    }
    p8_cdata_dirty = 0;
}

uint8_t p8_peek(uint16_t addr) {
    if (addr >= P8_MEM_SIZE) return 0;
    return p8_mem[addr];
}

void p8_poke(uint16_t addr, uint8_t val) {
    if (addr >= P8_MEM_SIZE) return;
    p8_mem[addr] = val;
    if (addr >= ADDR_PERSIST && addr < ADDR_PERSIST + 256) {
        int slot = (addr - ADDR_PERSIST) / 4;
        uint32_t v = (uint32_t)p8_mem[ADDR_PERSIST + slot * 4] |
                     ((uint32_t)p8_mem[ADDR_PERSIST + slot * 4 + 1] << 8) |
                     ((uint32_t)p8_mem[ADDR_PERSIST + slot * 4 + 2] << 16) |
                     ((uint32_t)p8_mem[ADDR_PERSIST + slot * 4 + 3] << 24);
        p8_cdata[slot] = (int32_t)v;
        p8_cdata_dirty = 1;
    }
}

uint16_t p8_peek2(uint16_t addr) { return (uint16_t)p8_peek(addr) | ((uint16_t)p8_peek(addr + 1) << 8); }
void p8_poke2(uint16_t addr, uint16_t val) { p8_poke(addr, (uint8_t)(val & 0xFF)); p8_poke(addr + 1, (uint8_t)(val >> 8)); }
uint32_t p8_peek4(uint16_t addr) { return (uint32_t)p8_peek2(addr) | ((uint32_t)p8_peek2(addr + 2) << 16); }
void p8_poke4(uint16_t addr, uint32_t val) { p8_poke2(addr, (uint16_t)(val & 0xFFFF)); p8_poke2(addr + 2, (uint16_t)(val >> 16)); }

void p8_hw_set_input_mask(uint8_t st) {
    btn_prev = btn_state;
    btn_state = st & 0x7F;
    for (int i = 0; i < 7; i++) {
        if (btn_state & (1 << i)) { if (btn_hold[i] < 255) btn_hold[i]++; }
        else btn_hold[i] = 0;
    }
}

void p8_hw_render_rgb565(uint16_t *out128x128) {
    if (!out128x128) return;
    if (p8_pal_rgb565[1] == 0) init_palette_lut();
    uint16_t scr_pal[16];
    for (int i = 0; i < 16; i++) {
        uint8_t p = p8_mem[ADDR_DRAW + 0x10 + i];
        int idx = (p & 0x80) ? (16 + (p & 0x0F)) : (p & 0x0F);
        scr_pal[i] = p8_pal_rgb565[idx];
    }
    for (int y = 0; y < 128; y++) {
        const uint8_t *vram_row = &p8_mem[ADDR_SCREEN + y * 64];
        uint16_t *dst = out128x128 + y * 128;
        for (int x = 0; x < 128; x++) {
            uint8_t byte = vram_row[x >> 1];
            uint8_t col = (x & 1) ? (byte >> 4) : (byte & 0x0F);
            dst[x] = scr_pal[col];
        }
    }
}
