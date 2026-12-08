#include <stdlib.h>
#include <string.h>
#include "p8_hw.h"
#include "p8_gfx.h"

static uint16_t fill_pat = 0;
void p8_fillp(uint32_t pat) { fill_pat = (uint16_t)(pat & 0xFFFF); }
static int16_t get_cam_x(void) { return (int16_t)p8_peek2(ADDR_DRAW + 0x28); }
static int16_t get_cam_y(void) { return (int16_t)p8_peek2(ADDR_DRAW + 0x2A); }

void p8_gfx_reset(void) {
    for (int i = 0; i < 16; i++) {
        p8_mem[ADDR_DRAW + i] = (uint8_t)(i | (i == 0 ? 0x10 : 0x00));
        p8_mem[ADDR_DRAW + 0x10 + i] = (uint8_t)i;
    }
    p8_mem[ADDR_DRAW + 0x20] = 0;
    p8_mem[ADDR_DRAW + 0x21] = 0;
    p8_mem[ADDR_DRAW + 0x22] = 128;
    p8_mem[ADDR_DRAW + 0x23] = 128;
    p8_mem[ADDR_DRAW + 0x25] = 6; // color por defecto (gris claro)
    p8_mem[ADDR_DRAW + 0x26] = 0;
    p8_mem[ADDR_DRAW + 0x27] = 0;
    p8_poke2(ADDR_DRAW + 0x28, 0);
    p8_poke2(ADDR_DRAW + 0x2A, 0);
}

void p8_color(int col) {
    if (col >= 0) p8_mem[ADDR_DRAW + 0x25] = (uint8_t)(col & 0x0F);
}

void p8_cursor(int x, int y) {
    p8_mem[ADDR_DRAW + 0x26] = (uint8_t)x;
    p8_mem[ADDR_DRAW + 0x27] = (uint8_t)y;
}

void p8_camera(int x, int y) {
    p8_poke2(ADDR_DRAW + 0x28, (uint16_t)(int16_t)x);
    p8_poke2(ADDR_DRAW + 0x2A, (uint16_t)(int16_t)y);
}

void p8_clip(int x, int y, int w, int h, int reset) {
    if (reset) {
        p8_mem[ADDR_DRAW + 0x20] = 0;
        p8_mem[ADDR_DRAW + 0x21] = 0;
        p8_mem[ADDR_DRAW + 0x22] = 128;
        p8_mem[ADDR_DRAW + 0x23] = 128;
        return;
    }
    int x0 = x < 0 ? 0 : (x > 128 ? 128 : x);
    int y0 = y < 0 ? 0 : (y > 128 ? 128 : y);
    int x1 = (x + w) < 0 ? 0 : ((x + w) > 128 ? 128 : (x + w));
    int y1 = (y + h) < 0 ? 0 : ((y + h) > 128 ? 128 : (y + h));
    p8_mem[ADDR_DRAW + 0x20] = (uint8_t)x0;
    p8_mem[ADDR_DRAW + 0x21] = (uint8_t)y0;
    p8_mem[ADDR_DRAW + 0x22] = (uint8_t)x1;
    p8_mem[ADDR_DRAW + 0x23] = (uint8_t)y1;
}

void p8_pal(int c0, int c1, int p) {
    if (c0 < 0 || c1 < 0) {
        for (int i = 0; i < 16; i++) {
            uint8_t tr = p8_mem[ADDR_DRAW + i] & 0x10;
            p8_mem[ADDR_DRAW + i] = (uint8_t)(i | tr);
            p8_mem[ADDR_DRAW + 0x10 + i] = (uint8_t)i;
        }
        return;
    }
    c0 &= 0x0F;
    if (p == 1) {
        p8_mem[ADDR_DRAW + 0x10 + c0] = (uint8_t)(c1 & 0x8F);
    } else {
        uint8_t tr = p8_mem[ADDR_DRAW + c0] & 0x10;
        p8_mem[ADDR_DRAW + c0] = (uint8_t)((c1 & 0x0F) | tr);
    }
}

void p8_palt(int c, int t) {
    if (c < 0) {
        for (int i = 0; i < 16; i++) {
            uint8_t v = p8_mem[ADDR_DRAW + i] & 0x0F;
            p8_mem[ADDR_DRAW + i] = (uint8_t)(v | (i == 0 ? 0x10 : 0x00));
        }
        return;
    }
    c &= 0x0F;
    uint8_t v = p8_mem[ADDR_DRAW + c] & 0x0F;
    p8_mem[ADDR_DRAW + c] = (uint8_t)(v | (t ? 0x10 : 0x00));
}

static inline void raw_pset(int sx, int sy, uint8_t mapped_col) {
    int cx0 = p8_mem[ADDR_DRAW + 0x20];
    int cy0 = p8_mem[ADDR_DRAW + 0x21];
    int cx1 = p8_mem[ADDR_DRAW + 0x22];
    int cy1 = p8_mem[ADDR_DRAW + 0x23];
    if (sx < cx0 || sx >= cx1 || sy < cy0 || sy >= cy1) return;
    if (fill_pat != 0) {
        int bit = (3 - (sx & 3)) + (3 - (sy & 3)) * 4;
        if (fill_pat & (1 << bit)) return;
    }
    int idx = ADDR_SCREEN + sy * 64 + (sx >> 1);
    if (sx & 1) p8_mem[idx] = (uint8_t)((p8_mem[idx] & 0x0F) | (mapped_col << 4));
    else        p8_mem[idx] = (uint8_t)((p8_mem[idx] & 0xF0) | (mapped_col & 0x0F));
}

void p8_cls(int col) {
    uint8_t c = (uint8_t)((col >= 0 ? col : 0) & 0x0F);
    uint8_t pair = (uint8_t)((c << 4) | c);
    memset(&p8_mem[ADDR_SCREEN], pair, 8192);
    p8_cursor(0, 0);
}

void p8_pset(int x, int y, int col) {
    if (col >= 0) p8_color(col);
    uint8_t c = p8_mem[ADDR_DRAW + 0x25] & 0x0F;
    uint8_t mc = p8_mem[ADDR_DRAW + c] & 0x0F;
    raw_pset(x - get_cam_x(), y - get_cam_y(), mc);
}

int p8_pget(int x, int y) {
    int sx = x - get_cam_x();
    int sy = y - get_cam_y();
    if (sx < 0 || sx >= 128 || sy < 0 || sy >= 128) return 0;
    uint8_t byte = p8_mem[ADDR_SCREEN + sy * 64 + (sx >> 1)];
    return (sx & 1) ? (byte >> 4) : (byte & 0x0F);
}

void p8_line(int x0, int y0, int x1, int y1, int col) {
    if (col >= 0) p8_color(col);
    uint8_t mc = p8_mem[ADDR_DRAW + (p8_mem[ADDR_DRAW + 0x25] & 0x0F)] & 0x0F;
    x0 -= get_cam_x(); y0 -= get_cam_y();
    x1 -= get_cam_x(); y1 -= get_cam_y();
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (1) {
        raw_pset(x0, y0, mc);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void p8_rect(int x0, int y0, int x1, int y1, int col) {
    if (col >= 0) p8_color(col);
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    p8_line(x0, y0, x1, y0, -1);
    p8_line(x0, y1, x1, y1, -1);
    p8_line(x0, y0, x0, y1, -1);
    p8_line(x1, y0, x1, y1, -1);
}

void p8_rectfill(int x0, int y0, int x1, int y1, int col) {
    if (col >= 0) p8_color(col);
    uint8_t mc = p8_mem[ADDR_DRAW + (p8_mem[ADDR_DRAW + 0x25] & 0x0F)] & 0x0F;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    x0 -= get_cam_x(); x1 -= get_cam_x();
    y0 -= get_cam_y(); y1 -= get_cam_y();
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) raw_pset(x, y, mc);
    }
}

void p8_circ(int x0, int y0, int r, int col) {
    if (col >= 0) p8_color(col);
    uint8_t mc = p8_mem[ADDR_DRAW + (p8_mem[ADDR_DRAW + 0x25] & 0x0F)] & 0x0F;
    x0 -= get_cam_x(); y0 -= get_cam_y();
    int x = r, y = 0, err = 1 - x;
    while (x >= y) {
        raw_pset(x0 + x, y0 + y, mc); raw_pset(x0 + y, y0 + x, mc);
        raw_pset(x0 - y, y0 + x, mc); raw_pset(x0 - x, y0 + y, mc);
        raw_pset(x0 - x, y0 - y, mc); raw_pset(x0 - y, y0 - x, mc);
        raw_pset(x0 + y, y0 - x, mc); raw_pset(x0 + x, y0 - y, mc);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x + 1); }
    }
}

void p8_circfill(int x0, int y0, int r, int col) {
    if (col >= 0) p8_color(col);
    uint8_t mc = p8_mem[ADDR_DRAW + (p8_mem[ADDR_DRAW + 0x25] & 0x0F)] & 0x0F;
    x0 -= get_cam_x(); y0 -= get_cam_y();
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy <= r * r + r) raw_pset(x0 + dx, y0 + dy, mc);
        }
    }
}

static uint8_t get_gfx_px(int gx, int gy) {
    if (gx < 0 || gx >= 128 || gy < 0 || gy >= 128) return 0;
    uint8_t byte = p8_mem[ADDR_GFX + gy * 64 + (gx >> 1)];
    return (gx & 1) ? (byte >> 4) : (byte & 0x0F);
}

void p8_spr(int n, int x, int y, int w, int h, int flip_x, int flip_y) {
    if (n < 0 || n >= 256) return;
    int gx0 = (n & 15) * 8;
    int gy0 = (n >> 4) * 8;
    int pw = w * 8;
    int ph = h * 8;
    int dx0 = x - get_cam_x();
    int dy0 = y - get_cam_y();

    for (int py = 0; py < ph; py++) {
        int sy = flip_y ? (ph - 1 - py) : py;
        for (int px = 0; px < pw; px++) {
            int sx = flip_x ? (pw - 1 - px) : px;
            uint8_t c = get_gfx_px(gx0 + sx, gy0 + sy);
            uint8_t pentry = p8_mem[ADDR_DRAW + c];
            if (!(pentry & 0x10)) {
                raw_pset(dx0 + px, dy0 + py, pentry & 0x0F);
            }
        }
    }
}

void p8_sspr(int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip_x, int flip_y) {
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    int dx0 = dx - get_cam_x();
    int dy0 = dy - get_cam_y();
    for (int py = 0; py < dh; py++) {
        int ty = (py * sh) / dh;
        if (flip_y) ty = sh - 1 - ty;
        for (int px = 0; px < dw; px++) {
            int tx = (px * sw) / dw;
            if (flip_x) tx = sw - 1 - tx;
            uint8_t c = get_gfx_px(sx + tx, sy + ty);
            uint8_t pentry = p8_mem[ADDR_DRAW + c];
            if (!(pentry & 0x10)) {
                raw_pset(dx0 + px, dy0 + py, pentry & 0x0F);
            }
        }
    }
}

int p8_mget(int x, int y) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return 0;
    if (y < 32) return p8_mem[ADDR_MAP + y * 128 + x];
    return p8_mem[ADDR_MAP_EXT + (y - 32) * 128 + x];
}

void p8_mset(int x, int y, int v) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
    if (y < 32) p8_mem[ADDR_MAP + y * 128 + x] = (uint8_t)v;
    else p8_mem[ADDR_MAP_EXT + (y - 32) * 128 + x] = (uint8_t)v;
}

int p8_fget(int n, int f) {
    if (n < 0 || n >= 256) return 0;
    uint8_t flags = p8_mem[ADDR_FLAGS + n];
    if (f < 0) return flags;
    return (flags & (1 << f)) ? 1 : 0;
}

void p8_fset(int n, int f, int v) {
    if (n < 0 || n >= 256) return;
    if (f < 0) { p8_mem[ADDR_FLAGS + n] = (uint8_t)v; return; }
    if (v) p8_mem[ADDR_FLAGS + n] |= (uint8_t)(1 << f);
    else   p8_mem[ADDR_FLAGS + n] &= (uint8_t)~(1 << f);
}

void p8_map(int cel_x, int cel_y, int sx, int sy, int cel_w, int cel_h, int layer) {
    for (int cy = 0; cy < cel_h; cy++) {
        for (int cx = 0; cx < cel_w; cx++) {
            int tile = p8_mget(cel_x + cx, cel_y + cy);
            if (tile == 0) continue;
            if (layer > 0 && ((p8_mem[ADDR_FLAGS + tile] & layer) != layer)) continue;
            p8_spr(tile, sx + cx * 8, sy + cy * 8, 1, 1, 0, 0);
        }
    }
}

// Fuente pixel-art compacta 4x6 (ASCII 32..95)
static const uint8_t p8_font4x6[64][5] = {
    {0,0,0,0,0},{2,2,2,0,2},{5,5,0,0,0},{5,7,5,7,5},{2,7,6,3,2},{5,1,2,4,5},{2,5,2,5,3},{2,2,0,0,0},
    {1,2,2,2,1},{4,2,2,2,4},{5,2,7,2,5},{0,2,7,2,0},{0,0,0,2,4},{0,0,7,0,0},{0,0,0,0,2},{1,1,2,4,4},
    {2,5,5,5,2},{2,6,2,2,7},{6,1,2,4,7},{6,1,2,1,6},{5,5,7,1,1},{7,4,6,1,6},{3,4,6,5,2},{7,1,2,2,2},
    {2,5,2,5,2},{2,5,3,1,6},{0,2,0,2,0},{0,2,0,2,4},{1,2,4,2,1},{0,7,0,7,0},{4,2,1,2,4},{6,1,2,0,2},
    {2,5,7,4,3},{2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},{7,4,6,4,4},{3,4,5,5,3},
    {5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},{5,5,6,5,5},{4,4,4,4,7},{5,7,5,5,5},{5,7,7,5,5},{2,5,5,5,2},
    {6,5,6,4,4},{2,5,5,7,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},{5,5,5,5,2},{5,5,5,5,2},{5,5,5,7,5},
    {5,5,2,5,5},{5,5,2,2,2},{7,1,2,4,7},{3,2,2,2,3},{4,4,2,1,1},{6,2,2,2,6},{2,5,0,0,0},{0,0,0,0,7}
};

int p8_print(const char *str, int x, int y, int col, int use_xy) {
    if (!str) return 0;
    if (col >= 0) p8_color(col);
    uint8_t mc = p8_mem[ADDR_DRAW + (p8_mem[ADDR_DRAW + 0x25] & 0x0F)] & 0x0F;
    int cx = use_xy ? x : p8_mem[ADDR_DRAW + 0x26];
    int cy = use_xy ? y : p8_mem[ADDR_DRAW + 0x27];
    int start_x = cx;
    int cam_x = get_cam_x(), cam_y = get_cam_y();

    int wide = 1;
    while (*str) {
        if ((uint8_t)*str == 6 && *(str + 1)) { str += 2; continue; }
        if (*str == '^' && (*(str + 1) == 'w' || *(str + 1) == 't' || *(str + 1) == 'p')) { str += 2; continue; }
        unsigned char uc = (unsigned char)*str++;
        if (uc == '^' && (*str == 'w' || *str == 'W')) { wide = 2; str++; continue; }
        if (uc == '\x0e') { wide = 2; continue; }
        if (uc == '\x0f') { wide = 1; continue; }
        if (uc == '\n') { cx = start_x; cy += 6; continue; }
        char c = (char)uc;
        if (c >= 'a' && c <= 'z') c -= 32;
        int idx = (c >= 32 && c <= 95) ? (c - 32) : 0;
    if (c == 124) {
            for (int r = 0; r < 6; r++) raw_pset(cx + 1 - cam_x, cy + r - cam_y, mc);
            cx += 3;
            continue;
        }
        for (int r = 0; r < 5; r++) {
            uint8_t row = p8_font4x6[idx][r];
            for (int b = 0; b < 3; b++) {
                if (row & (1 << (2 - b))) {
                    for (int wx = 0; wx < wide; wx++)
                        raw_pset(cx + b * wide + wx - cam_x, cy + r - cam_y, mc);
                }
            }
        }
        cx += 4 * wide;
    }
    p8_cursor(start_x, cy + 6);
    return cx;
}
