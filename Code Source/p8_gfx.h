#ifndef P8_GFX_H
#define P8_GFX_H

#include <stdint.h>

void p8_gfx_reset(void);
void p8_cls(int col);
void p8_color(int col);
void p8_cursor(int x, int y);
void p8_camera(int x, int y);
void p8_clip(int x, int y, int w, int h, int reset);
void p8_pal(int c0, int c1, int p);
void p8_palt(int c, int t);
void p8_fillp(uint32_t pat);

void p8_pset(int x, int y, int col);
int  p8_pget(int x, int y);
void p8_line(int x0, int y0, int x1, int y1, int col);
void p8_rect(int x0, int y0, int x1, int y1, int col);
void p8_rectfill(int x0, int y0, int x1, int y1, int col);
void p8_circ(int x0, int y0, int r, int col);
void p8_circfill(int x0, int y0, int r, int col);

void p8_spr(int n, int x, int y, int w, int h, int flip_x, int flip_y);
void p8_sspr(int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip_x, int flip_y);
int  p8_mget(int x, int y);
void p8_mset(int x, int y, int v);
void p8_map(int cel_x, int cel_y, int sx, int sy, int cel_w, int cel_h, int layer);
int  p8_fget(int n, int f);
void p8_fset(int n, int f, int v);

int  p8_print(const char *str, int x, int y, int col, int use_xy);

#endif
