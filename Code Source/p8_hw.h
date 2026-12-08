#ifndef P8_HW_H
#define P8_HW_H

#include <stdint.h>

#define P8_W 128
#define P8_H 128
#define P8_MEM_SIZE 0x8000
#define CDATA_SLOTS 262144
#define CDATA_DIR   "/mnt/sdcard/picoarch/Pico_emu"
#define CARTS_DIR   "/mnt/sdcard/roms/pico8"

#define ADDR_GFX      0x0000
#define ADDR_MAP_EXT  0x1000
#define ADDR_MAP      0x2000
#define ADDR_FLAGS    0x3000
#define ADDR_MUSIC    0x3100
#define ADDR_SFX      0x3200
#define ADDR_USER     0x4300
#define ADDR_PERSIST  0x5E00
#define ADDR_DRAW     0x5F00
#define ADDR_HW       0x5F40
#define ADDR_GPIO     0x5F80
#define ADDR_SCREEN   0x6000

#define P8_LEFT   0
#define P8_RIGHT  1
#define P8_UP     2
#define P8_DOWN   3
#define P8_O      4
#define P8_X      5
#define P8_PAUSE  6

extern uint8_t p8_mem[P8_MEM_SIZE];
extern int32_t p8_cdata[CDATA_SLOTS];
extern int p8_cdata_loaded;
extern char p8_cdata_path[256];
extern int p8_smooth_filter;

int  p8_hw_init(void);
void p8_hw_close(void);
void p8_hw_flip(void);
void p8_hw_poll_input(void);
void p8_hw_set_input_mask(uint8_t mask);
void p8_hw_render_rgb565(uint16_t *out128x128);
int  p8_btn(int b);
int  p8_btnp(int b);

void    p8_set_default_cart_id(const char *id);
void    p8_cartdata_open(const char *id);
int32_t p8_dget(int idx);
void    p8_dset(int idx, int32_t val);
void    p8_cdata_flush(void);

uint8_t p8_peek(uint16_t addr);
void    p8_poke(uint16_t addr, uint8_t val);
uint16_t p8_peek2(uint16_t addr);
void    p8_poke2(uint16_t addr, uint16_t val);
uint32_t p8_peek4(uint16_t addr);
void    p8_poke4(uint16_t addr, uint32_t val);

#endif
