#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include "lua52/lua.h"
#include "lua52/lauxlib.h"
#include "lua52/lualib.h"
#include "p8_hw.h"
#include "p8_gfx.h"
#include "p8_audio.h"
#include "p8_lua.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static lua_State *L = NULL;
static char last_err[256] = {0};
static char current_cart_path[512] = {0};
char p8_pending_cart[256] = {0};
static uint32_t rng_state = 0x12345678u;

const char *p8_get_error(void) { return last_err; }

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void parse_gfx_section(const char *p, const char *end) {
    int y = 0;
    while (p < end && y < 128) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;
        int x = 0;
        while (p < end && *p != '\r' && *p != '\n' && x < 128) {
            int hv = hex_val(*p++);
            if (hv >= 0) {
                uint16_t addr = ADDR_GFX + y * 64 + (x >> 1);
                if ((x & 1) == 0) p8_mem[addr] = (p8_mem[addr] & 0xF0) | (uint8_t)hv;
                else              p8_mem[addr] = (p8_mem[addr] & 0x0F) | (uint8_t)(hv << 4);
                x++;
            }
        }
        while (p < end && *p != '\n') p++;
        y++;
    }
}

static void parse_gff_section(const char *p, const char *end) {
    int idx = 0;
    while (p < end && idx < 256) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p + 1 >= end) break;
        int h1 = hex_val(p[0]), h2 = hex_val(p[1]);
        if (h1 >= 0 && h2 >= 0) { p8_mem[ADDR_FLAGS + idx++] = (uint8_t)((h1 << 4) | h2); p += 2; }
        else p++;
    }
}

static void parse_map_section(const char *p, const char *end) {
    int y = 0;
    while (p < end && y < 32) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;
        int x = 0;
        while (p + 1 < end && *p != '\r' && *p != '\n' && x < 128) {
            int h1 = hex_val(p[0]), h2 = hex_val(p[1]);
            if (h1 >= 0 && h2 >= 0) { p8_mem[ADDR_MAP + y * 128 + x] = (uint8_t)((h1 << 4) | h2); x++; p += 2; }
            else p++;
        }
        while (p < end && *p != '\n') p++;
        y++;
    }
}

static void parse_sfx_section(const char *p, const char *end) {
    int id = 0;
    while (p < end && id < 64) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;
        const char *eol = p;
        while (eol < end && *eol != '\r' && *eol != '\n') eol++;
        int len = (int)(eol - p);
        if (len >= 168) {
            uint16_t base = ADDR_SFX + id * 68;
            int ed = hex_val(p[0]) * 16 + hex_val(p[1]);
            int spd = hex_val(p[2]) * 16 + hex_val(p[3]);
            int ls = hex_val(p[4]) * 16 + hex_val(p[5]);
            int le = hex_val(p[6]) * 16 + hex_val(p[7]);
            p8_mem[base + 64] = (uint8_t)(ed < 0 ? 0 : ed);
            p8_mem[base + 65] = (uint8_t)(spd <= 0 ? 16 : spd);
            p8_mem[base + 66] = (uint8_t)(ls < 0 ? 0 : ls);
            p8_mem[base + 67] = (uint8_t)(le < 0 ? 0 : le);
            for (int n = 0; n < 32; n++) {
                const char *np = p + 8 + n * 5;
                int pitch = hex_val(np[0]) * 16 + hex_val(np[1]);
                int wave  = hex_val(np[2]);
                int vol   = hex_val(np[3]);
                int eff   = hex_val(np[4]);
                if (pitch < 0) pitch = 0;
                if (wave < 0) wave = 0;
                if (vol < 0) vol = 0;
                if (eff < 0) eff = 0;
                uint16_t w = (uint16_t)((pitch & 0x3F) | ((wave & 0x07) << 6) | ((vol & 0x07) << 9) | ((eff & 0x07) << 12));
                if (wave >= 8) w |= 0x8000;
                p8_mem[base + n * 2]     = (uint8_t)(w & 0xFF);
                p8_mem[base + n * 2 + 1] = (uint8_t)(w >> 8);
            }
            id++;
        }
        p = eol;
    }
}

static void parse_music_section(const char *p, const char *end) {
    int id = 0;
    while (p < end && id < 64) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;
        const char *eol = p;
        while (eol < end && *eol != '\r' && *eol != '\n') eol++;
        if ((int)(eol - p) >= 11) {
            int flg = hex_val(p[0]) * 16 + hex_val(p[1]);
            uint16_t base = ADDR_MUSIC + id * 4;
            for (int c = 0; c < 4; c++) {
                int ch = hex_val(p[3 + c * 2]) * 16 + hex_val(p[4 + c * 2]);
                if (ch < 0) ch = 0x41;
                if (flg & (1 << c)) ch |= 0x80;
                p8_mem[base + c] = (uint8_t)ch;
            }
            id++;
        }
        p = eol;
    }
}

static const char *find_top_kw(const char *p, const char *eol, const char *kw) {
    size_t klen = strlen(kw);
    int in_s = 0; char qc = 0; int depth = 0;
    while (p < eol) {
        if (in_s) {
            if (*p == '\\' && p + 1 < eol) p += 2;
            else if (*p == qc) { in_s = 0; p++; }
            else p++;
        } else {
            if (*p == '"' || *p == '\'') { in_s = 1; qc = *p++; }
            else if (*p == '-' && p + 1 < eol && p[1] == '-') break;
            else if (*p == '/' && p + 1 < eol && p[1] == '/') break;
            else if (*p == '(' || *p == '[' || *p == '{') { depth++; p++; }
            else if (*p == ')' || *p == ']' || *p == '}') { if (depth > 0) depth--; p++; }
            else if (depth == 0 && p + klen <= eol && strncmp(p, kw, klen) == 0 &&
                     (p + klen == eol || (!isalnum((unsigned char)p[klen]) && p[klen] != '_'))) {
                return p;
            } else p++;
        }
    }
    return NULL;
}

static const char *find_top_else(const char *p, const char *eol) {
    int in_s = 0; char qc = 0; int depth = 0;
    while (p < eol) {
        if (in_s) {
            if (*p == '\\' && p + 1 < eol) p += 2;
            else if (*p == qc) { in_s = 0; p++; }
            else p++;
        } else {
            if (*p == '"' || *p == '\'') { in_s = 1; qc = *p++; }
            else if (*p == '-' && p + 1 < eol && p[1] == '-') break;
            else if (*p == '/' && p + 1 < eol && p[1] == '/') break;
            else if (*p == '(' || *p == '[' || *p == '{') { depth++; p++; }
            else if (*p == ')' || *p == ']' || *p == '}') { if (depth > 0) depth--; p++; }
            else if (depth == 0 && p + 4 <= eol && strncmp(p, "else", 4) == 0 &&
                     (p + 4 == eol || (!isalnum((unsigned char)p[4]) && p[4] != '_'))) {
                return p;
            } else p++;
        }
    }
    return NULL;
}

static void emit_clean_segment(char **out, size_t *o, size_t *cap, const char *p, const char *end) {
    #define EM(c) do { if (*o + 16 >= *cap) { *cap *= 2; *out = (char *)realloc(*out, *cap); } (*out)[(*o)++] = (c); } while (0)
    #define EMS(str) do { const char *_s = (str); while (*_s) EM(*_s++); } while (0)

    int in_str = 0;
    char qchar = 0;
    const char *seg_start = p;
    while (p < end && *p != '\r') {
        if (in_str) {
            if (*p == '\\' && p + 1 < end) {
                char nx = p[1];
                if ((nx == '^' || nx == 'f') && p + 2 < end) { p += 3; }
                else if (nx == 'n' || nx == 'r' || nx == 't' || nx == '\\' || nx == '"' || nx == '\'' || nx == '0' || (nx >= '1' && nx <= '9') || nx == 'x') {
                    EM(*p++); EM(*p++);
                } else {
                    p += 2;
                }
            } else if (*p == qchar) {
                in_str = 0;
                EM(*p++);
            } else {
                EM(*p++);
            }
        } else {
            if (*p == '"' || *p == '\'') {
                in_str = 1; qchar = *p; EM(*p++);
            } else if (*p == '-' && p + 1 < end && p[1] == '-') {
                while (p < end && *p != '\r') EM(*p++);
            } else if (*p == '/' && p + 1 < end && p[1] == '/') {
                EMS("--"); p += 2;
                while (p < end && *p != '\r') EM(*p++);
            } else if (*p == '!' && p + 1 < end && p[1] == '=') {
                EMS("~="); p += 2;
            } else if (*p == '0' && p + 1 < end && (p[1] == 'b' || p[1] == 'B')) {
                p += 2;
                uint32_t bv = 0;
                while (p < end && (*p == '0' || *p == '1')) { bv = (bv << 1) | (uint32_t)(*p - '0'); p++; }
                char nb[32]; snprintf(nb, sizeof(nb), "%u", bv); EMS(nb);
            } else if ((isalpha((unsigned char)*p) || *p == '_') && (p == seg_start || (!isalnum((unsigned char)p[-1]) && p[-1] != '_'))) {
                const char *id_s = p;
                while (p < end && (isalnum((unsigned char)*p) || *p == '_' || *p == '.' || *p == '[' || *p == ']')) p++;
                const char *sp = p;
                while (sp < end && (*sp == ' ' || *sp == '\t')) sp++;
                const char *op = NULL;
                if (sp + 1 < end && sp[1] == '=') {
                    if (sp[0] == '+') op = "+";
                    else if (sp[0] == '-') op = "-";
                    else if (sp[0] == '*') op = "*";
                    else if (sp[0] == '/') op = "/";
                    else if (sp[0] == '%') op = "%";
                } else if (sp + 2 < end && sp[0] == '.' && sp[1] == '.' && sp[2] == '=') {
                    op = "..";
                }
                if (op) {
                    for (const char *k = id_s; k < p; k++) EM(*k);
                    EMS(" = ");
                    for (const char *k = id_s; k < p; k++) EM(*k);
                    EM(' '); EMS(op); EM(' ');
                    p = sp + (strlen(op) + 1);
                } else {
                    for (const char *k = id_s; k < p; k++) EM(*k);
                }
            } else {
                EM(*p++);
            }
        }
    }
    #undef EM
    #undef EMS
}

static char *preprocess_pico8(const char *src, size_t len) {
    size_t cap = len * 2 + 4096;
    char *out = (char *)malloc(cap);
    if (!out) return NULL;
    size_t o = 0;

    #define EMIT(c) do { if (o + 16 >= cap) { cap *= 2; out = (char *)realloc(out, cap); } out[o++] = (c); } while (0)
    #define EMITS(s) do { const char *_s = (s); while (*_s) EMIT(*_s++); } while (0)

    const char *p = src;
    const char *end = src + len;

    while (p < end) {
        const char *line_start = p;
        const char *eol = p;
        while (eol < end && *eol != '\n') eol++;
        const char *next_line = (eol < end) ? eol + 1 : end;

        const char *lp = line_start;
        while (lp < eol && (*lp == ' ' || *lp == '\t')) { EMIT(*lp++); }

        if (lp < eol && *lp == '?') {
            lp++;
            EMITS("print(");
            emit_clean_segment(&out, &o, &cap, lp, eol);
            EMITS(")\n");
            p = next_line;
            continue;
        }

        int is_short_if = (eol - lp > 3 && strncmp(lp, "if", 2) == 0 && !isalnum((unsigned char)lp[2]) && lp[2] != '_');
        int is_short_wh = (eol - lp > 6 && strncmp(lp, "while", 5) == 0 && !isalnum((unsigned char)lp[5]) && lp[5] != '_');
        if (is_short_if || is_short_wh) {
            const char *kw_end = lp + (is_short_if ? 2 : 5);
            const char *sp = kw_end;
            while (sp < eol && (*sp == ' ' || *sp == '\t')) sp++;
            if (sp < eol && *sp == '(') {
                int depth = 0;
                const char *cp = sp;
                int in_s = 0; char qc = 0;
                while (cp < eol) {
                    if (in_s) {
                        if (*cp == '\\' && cp + 1 < eol) cp += 2;
                        else if (*cp == qc) { in_s = 0; cp++; }
                        else cp++;
                    } else {
                        if (*cp == '"' || *cp == '\'') { in_s = 1; qc = *cp++; }
                        else if (*cp == '(') { depth++; cp++; }
                        else if (*cp == ')') { depth--; cp++; if (depth == 0) break; }
                        else cp++;
                    }
                }
                if (depth == 0 && cp < eol) {
                    const char *after = cp;
                    while (after < eol && (*after == ' ' || *after == '\t')) after++;
                    int has_then_do = (is_short_if && find_top_kw(after, eol, "then") != NULL) ||
                                      (is_short_wh && find_top_kw(after, eol, "do") != NULL);
                    int is_empty = (after >= eol || *after == '\r' || (after[0] == '-' && after[1] == '-') || (after[0] == '/' && after[1] == '/'));
                    if (!has_then_do && !is_empty) {
                        emit_clean_segment(&out, &o, &cap, lp, cp);
                        EMITS(is_short_if ? " then " : " do ");
                        const char *else_pos = is_short_if ? find_top_else(after, eol) : NULL;
                        if (else_pos) {
                            emit_clean_segment(&out, &o, &cap, after, else_pos);
                            EMITS(" else ");
                            emit_clean_segment(&out, &o, &cap, else_pos + 4, eol);
                        } else {
                            emit_clean_segment(&out, &o, &cap, after, eol);
                        }
                        EMITS(" end\n");
                        p = next_line;
                        continue;
                    }
                }
            }
        }

        emit_clean_segment(&out, &o, &cap, lp, eol);
        EMIT('\n');
        p = next_line;
    }
    out[o] = '\0';
    return out;
}

static int l_cls(lua_State *L) {
    p8_cls(lua_gettop(L) >= 1 ? (int)luaL_checknumber(L, 1) : 0);
    return 0;
}
static int l_color(lua_State *L) {
    if (lua_gettop(L) >= 1) p8_color((int)luaL_checknumber(L, 1));
    return 0;
}
static int l_cursor(lua_State *L) {
    int x = lua_gettop(L) >= 1 ? (int)luaL_checknumber(L, 1) : 0;
    int y = lua_gettop(L) >= 2 ? (int)luaL_checknumber(L, 2) : 0;
    p8_cursor(x, y);
    if (lua_gettop(L) >= 3) p8_color((int)luaL_checknumber(L, 3));
    return 0;
}
static int l_camera(lua_State *L) {
    int x = lua_gettop(L) >= 1 ? (int)luaL_checknumber(L, 1) : 0;
    int y = lua_gettop(L) >= 2 ? (int)luaL_checknumber(L, 2) : 0;
    p8_camera(x, y);
    return 0;
}
static int l_clip(lua_State *L) {
    if (lua_gettop(L) < 4) p8_clip(0, 0, 128, 128, 1);
    else p8_clip((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                 (int)luaL_checknumber(L, 3), (int)luaL_checknumber(L, 4), 0);
    return 0;
}
static int l_pal(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 2) p8_pal(-1, -1, 0);
    else p8_pal((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                ac >= 3 ? (int)luaL_checknumber(L, 3) : 0);
    return 0;
}
static int l_palt(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) p8_palt(-1, 0);
    else if (ac == 1) {
        uint16_t mask = (uint16_t)luaL_checknumber(L, 1);
        for (int i = 0; i < 16; i++) p8_palt(i, (mask & (1 << (15 - i))) ? 1 : 0);
    } else p8_palt((int)luaL_checknumber(L, 1), lua_toboolean(L, 2));
    return 0;
}
static int l_fillp(lua_State *L) {
    p8_fillp(lua_gettop(L) >= 1 ? (uint32_t)luaL_checknumber(L, 1) : 0);
    return 0;
}
static int l_pset(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 2) p8_pset((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                         ac >= 3 ? (int)luaL_checknumber(L, 3) : -1);
    return 0;
}
static int l_pget(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 2 ? p8_pget((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2)) : 0);
    return 1;
}
static int l_line(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 4) p8_line((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                         (int)luaL_checknumber(L, 3), (int)luaL_checknumber(L, 4),
                         ac >= 5 ? (int)luaL_checknumber(L, 5) : -1);
    return 0;
}
static int l_rect(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 4) p8_rect((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                         (int)luaL_checknumber(L, 3), (int)luaL_checknumber(L, 4),
                         ac >= 5 ? (int)luaL_checknumber(L, 5) : -1);
    return 0;
}
static int l_rectfill(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 4) p8_rectfill((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                             (int)luaL_checknumber(L, 3), (int)luaL_checknumber(L, 4),
                             ac >= 5 ? (int)luaL_checknumber(L, 5) : -1);
    return 0;
}
static int l_circ(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 3) p8_circ((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                         (int)luaL_checknumber(L, 3), ac >= 4 ? (int)luaL_checknumber(L, 4) : -1);
    return 0;
}
static int l_circfill(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 3) p8_circfill((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                             (int)luaL_checknumber(L, 3), ac >= 4 ? (int)luaL_checknumber(L, 4) : -1);
    return 0;
}
static int l_spr(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 3) p8_spr((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2), (int)luaL_checknumber(L, 3),
                        ac >= 4 ? luaL_checknumber(L, 4) : 1.0, ac >= 5 ? luaL_checknumber(L, 5) : 1.0,
                        ac >= 6 ? lua_toboolean(L, 6) : 0, ac >= 7 ? lua_toboolean(L, 7) : 0);
    return 0;
}
static int l_sspr(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 6) p8_sspr((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2),
                         (int)luaL_checknumber(L, 3), (int)luaL_checknumber(L, 4),
                         (int)luaL_checknumber(L, 5), (int)luaL_checknumber(L, 6),
                         ac >= 7 ? (int)luaL_checknumber(L, 7) : (int)luaL_checknumber(L, 3),
                         ac >= 8 ? (int)luaL_checknumber(L, 8) : (int)luaL_checknumber(L, 4),
                         ac >= 9 ? lua_toboolean(L, 9) : 0, ac >= 10 ? lua_toboolean(L, 10) : 0);
    return 0;
}
static int l_map(lua_State *L) {
    int ac = lua_gettop(L);
    p8_map(ac >= 1 ? (int)luaL_checknumber(L, 1) : 0, ac >= 2 ? (int)luaL_checknumber(L, 2) : 0,
           ac >= 3 ? (int)luaL_checknumber(L, 3) : 0, ac >= 4 ? (int)luaL_checknumber(L, 4) : 0,
           ac >= 5 ? (int)luaL_checknumber(L, 5) : 16, ac >= 6 ? (int)luaL_checknumber(L, 6) : 16,
           ac >= 7 ? (uint8_t)luaL_checknumber(L, 7) : 0);
    return 0;
}
static int l_mget(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 2 ? p8_mget((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2)) : 0);
    return 1;
}
static int l_mset(lua_State *L) {
    if (lua_gettop(L) >= 3) p8_mset((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2), (uint8_t)luaL_checknumber(L, 3));
    return 0;
}
static int l_fget(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) { lua_pushnumber(L, 0); return 1; }
    int n = (int)luaL_checknumber(L, 1);
    if (ac >= 2) lua_pushboolean(L, p8_fget(n, (int)luaL_checknumber(L, 2)));
    else lua_pushnumber(L, p8_fget(n, -1));
    return 1;
}
static int l_fset(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 2) return 0;
    int s = (int)luaL_checknumber(L, 1);
    if (ac >= 3) p8_fset(s, (int)luaL_checknumber(L, 2), lua_toboolean(L, 3));
    else p8_fset(s, -1, (int)luaL_checknumber(L, 2));
    return 0;
}
static int l_print(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) return 0;
    luaL_tolstring(L, 1, NULL);
    const char *str = lua_tostring(L, -1);
    int rx = 0;
    if (ac >= 3 && lua_isnumber(L, 2) && lua_isnumber(L, 3)) {
        rx = p8_print(str, (int)lua_tonumber(L, 2), (int)lua_tonumber(L, 3),
                      (ac >= 4 && lua_isnumber(L, 4)) ? (int)lua_tonumber(L, 4) : -1, 1);
    } else {
        rx = p8_print(str, 0, 0, (ac >= 2 && lua_isnumber(L, 2)) ? (int)lua_tonumber(L, 2) : -1, 0);
    }
    lua_pop(L, 1);
    lua_pushnumber(L, rx);
    return 1;
}
static int l_btn(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac == 0) { lua_pushnumber(L, p8_btn(-1)); return 1; }
    lua_pushboolean(L, (ac >= 2 && (int)luaL_checknumber(L, 2) != 0) ? 0 : p8_btn((int)luaL_checknumber(L, 1)));
    return 1;
}
static int l_btnp(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac == 0) { lua_pushnumber(L, p8_btnp(-1)); return 1; }
    lua_pushboolean(L, (ac >= 2 && (int)luaL_checknumber(L, 2) != 0) ? 0 : p8_btnp((int)luaL_checknumber(L, 1)));
    return 1;
}
static int l_cartdata(lua_State *L) {
    if (lua_gettop(L) >= 1 && lua_isstring(L, 1)) p8_cartdata_open(lua_tostring(L, 1));
    lua_pushboolean(L, p8_cdata_loaded);
    return 1;
}
static int l_dget(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 1 ? (double)p8_dget((int)luaL_checknumber(L, 1)) / 65536.0 : 0.0);
    return 1;
}
static int l_dset(lua_State *L) {
    if (lua_gettop(L) >= 2) {
        double sc = luaL_checknumber(L, 2) * 65536.0;
        int32_t fv = (int32_t)(sc >= 0.0 ? (sc + 0.5) : (sc - 0.5));
        p8_dset((int)luaL_checknumber(L, 1), fv);
    }
    return 0;
}
static int l_peek(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 1 ? p8_peek((uint16_t)luaL_checknumber(L, 1)) : 0);
    return 1;
}
static int l_poke(lua_State *L) {
    if (lua_gettop(L) >= 2) p8_poke((uint16_t)luaL_checknumber(L, 1), (uint8_t)luaL_checknumber(L, 2));
    return 0;
}
static int l_peek2(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 1 ? p8_peek2((uint16_t)luaL_checknumber(L, 1)) : 0);
    return 1;
}
static int l_poke2(lua_State *L) {
    if (lua_gettop(L) >= 2) p8_poke2((uint16_t)luaL_checknumber(L, 1), (uint16_t)luaL_checknumber(L, 2));
    return 0;
}
static int l_peek4(lua_State *L) {
    lua_pushnumber(L, lua_gettop(L) >= 1 ? (double)p8_peek4((uint16_t)luaL_checknumber(L, 1)) / 65536.0 : 0);
    return 1;
}
static int l_poke4(lua_State *L) {
    if (lua_gettop(L) >= 2) p8_poke4((uint16_t)luaL_checknumber(L, 1), (uint32_t)(int32_t)(luaL_checknumber(L, 2) * 65536.0));
    return 0;
}
static int l_memcpy(lua_State *L) {
    if (lua_gettop(L) >= 3) {
        uint16_t d = (uint16_t)luaL_checknumber(L, 1), s = (uint16_t)luaL_checknumber(L, 2);
        int len = (int)luaL_checknumber(L, 3);
        if (len > 0 && d + len <= P8_MEM_SIZE && s + len <= P8_MEM_SIZE) memmove(&p8_mem[d], &p8_mem[s], (size_t)len);
    }
    return 0;
}
static int l_memset(lua_State *L) {
    if (lua_gettop(L) >= 3) {
        uint16_t d = (uint16_t)luaL_checknumber(L, 1);
        uint8_t v = (uint8_t)luaL_checknumber(L, 2);
        int len = (int)luaL_checknumber(L, 3);
        if (len > 0 && d + len <= P8_MEM_SIZE) memset(&p8_mem[d], v, (size_t)len);
    }
    return 0;
}

static int l_flr(lua_State *L)  { lua_pushnumber(L, lua_gettop(L) >= 1 ? floor(luaL_checknumber(L, 1)) : 0); return 1; }
static int l_ceil(lua_State *L) { lua_pushnumber(L, lua_gettop(L) >= 1 ? ceil(luaL_checknumber(L, 1)) : 0); return 1; }
static int l_abs(lua_State *L)  { lua_pushnumber(L, lua_gettop(L) >= 1 ? fabs(luaL_checknumber(L, 1)) : 0); return 1; }
static int l_sgn(lua_State *L)  { double v = lua_gettop(L) >= 1 ? luaL_checknumber(L, 1) : 0; lua_pushnumber(L, v < 0 ? -1.0 : 1.0); return 1; }
static int l_sqrt(lua_State *L) { double v = lua_gettop(L) >= 1 ? luaL_checknumber(L, 1) : 0; lua_pushnumber(L, v > 0 ? sqrt(v) : 0); return 1; }
static int l_min(lua_State *L)  {
    int ac = lua_gettop(L);
    double a = ac >= 1 ? luaL_checknumber(L, 1) : 0, b = ac >= 2 ? luaL_checknumber(L, 2) : 0;
    lua_pushnumber(L, a < b ? a : b); return 1;
}
static int l_max(lua_State *L)  {
    int ac = lua_gettop(L);
    double a = ac >= 1 ? luaL_checknumber(L, 1) : 0, b = ac >= 2 ? luaL_checknumber(L, 2) : 0;
    lua_pushnumber(L, a > b ? a : b); return 1;
}
static int l_mid(lua_State *L)  {
    int ac = lua_gettop(L);
    double a = ac >= 1 ? luaL_checknumber(L, 1) : 0, b = ac >= 2 ? luaL_checknumber(L, 2) : 0, c = ac >= 3 ? luaL_checknumber(L, 3) : 0;
    if (a > b) { double t = a; a = b; b = t; }
    if (b > c) { b = c; if (a > b) b = a; }
    lua_pushnumber(L, b); return 1;
}
static int l_sin(lua_State *L)   { double x = lua_gettop(L) >= 1 ? luaL_checknumber(L, 1) : 0; lua_pushnumber(L, -sin(x * 2.0 * M_PI)); return 1; }
static int l_cos(lua_State *L)   { double x = lua_gettop(L) >= 1 ? luaL_checknumber(L, 1) : 0; lua_pushnumber(L, cos(x * 2.0 * M_PI)); return 1; }
static int l_atan2(lua_State *L) {
    int ac = lua_gettop(L);
    double dx = ac >= 1 ? luaL_checknumber(L, 1) : 0, dy = ac >= 2 ? luaL_checknumber(L, 2) : 0;
    double a = atan2(-dy, dx) / (2.0 * M_PI);
    if (a < 0) a += 1.0;
    lua_pushnumber(L, a); return 1;
}
static int l_rnd(lua_State *L) {
    rng_state = rng_state * 1664525u + 1013904223u;
    double u = (double)(rng_state >> 8) / 16777216.0;
    if (lua_gettop(L) >= 1 && lua_istable(L, 1)) {
        int n = (int)lua_rawlen(L, 1);
        if (n <= 0) { lua_pushnil(L); return 1; }
        int idx = 1 + (int)(u * n);
        if (idx > n) idx = n;
        lua_rawgeti(L, 1, idx);
        return 1;
    }
    double m = lua_gettop(L) >= 1 ? luaL_checknumber(L, 1) : 1.0;
    lua_pushnumber(L, u * m); return 1;
}
static int l_srand(lua_State *L) {
    uint32_t s = lua_gettop(L) >= 1 ? (uint32_t)luaL_checknumber(L, 1) : 1u;
    rng_state = s ? s : 0x12345678u;
    return 0;
}
static int32_t to_p8fix(double v) { return (int32_t)(int64_t)(v * 65536.0); }
static double from_p8fix(int32_t f) { return (double)f / 65536.0; }

static int l_band(lua_State *L) { lua_pushnumber(L, lua_gettop(L) >= 2 ? from_p8fix(to_p8fix(luaL_checknumber(L, 1)) & to_p8fix(luaL_checknumber(L, 2))) : 0); return 1; }
static int l_bor(lua_State *L)  { lua_pushnumber(L, lua_gettop(L) >= 2 ? from_p8fix(to_p8fix(luaL_checknumber(L, 1)) | to_p8fix(luaL_checknumber(L, 2))) : 0); return 1; }
static int l_bxor(lua_State *L) { lua_pushnumber(L, lua_gettop(L) >= 2 ? from_p8fix(to_p8fix(luaL_checknumber(L, 1)) ^ to_p8fix(luaL_checknumber(L, 2))) : 0); return 1; }
static int l_bnot(lua_State *L) { lua_pushnumber(L, lua_gettop(L) >= 1 ? from_p8fix(~to_p8fix(luaL_checknumber(L, 1))) : 0); return 1; }
static int l_shl(lua_State *L)  { int n = lua_gettop(L) >= 2 ? (int)luaL_checknumber(L, 2) : 0; lua_pushnumber(L, lua_gettop(L) >= 1 ? from_p8fix((int32_t)((uint32_t)to_p8fix(luaL_checknumber(L, 1)) << (n & 31))) : 0); return 1; }
static int l_shr(lua_State *L)  { int n = lua_gettop(L) >= 2 ? (int)luaL_checknumber(L, 2) : 0; lua_pushnumber(L, lua_gettop(L) >= 1 ? from_p8fix(to_p8fix(luaL_checknumber(L, 1)) >> (n & 31)) : 0); return 1; }

static int l_tostr(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) { lua_pushstring(L, ""); return 1; }
    int t = lua_type(L, 1);
    if (t == LUA_TSTRING) { lua_pushvalue(L, 1); return 1; }
    if (t == LUA_TNUMBER) {
        double v = lua_tonumber(L, 1);
        int flags = ac >= 2 ? (int)lua_tointeger(L, 2) : 0;
        char buf[64];
        if (flags & 1) snprintf(buf, sizeof(buf), "0x%08x", (uint32_t)to_p8fix(v));
        else snprintf(buf, sizeof(buf), "%.14g", v);
        lua_pushstring(L, buf);
        return 1;
    }
    if (t == LUA_TBOOLEAN) { lua_pushstring(L, lua_toboolean(L, 1) ? "true" : "false"); return 1; }
    if (t == LUA_TNIL) { lua_pushstring(L, "[nil]"); return 1; }
    lua_pushstring(L, lua_typename(L, t));
    return 1;
}
static int l_tonum(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) { lua_pushnil(L); return 1; }
    if (lua_type(L, 1) == LUA_TNUMBER) { lua_pushvalue(L, 1); return 1; }
    if (lua_type(L, 1) == LUA_TSTRING) {
        const char *s = lua_tostring(L, 1);
        char *ep = NULL;
        double v = strtod(s, &ep);
        if (ep != s) { lua_pushnumber(L, v); return 1; }
    }
    lua_pushnil(L);
    return 1;
}
static int l_sub(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 2) { lua_pushstring(L, ""); return 1; }
    size_t len = 0;
    const char *str = luaL_tolstring(L, 1, &len);
    int i = (int)luaL_checknumber(L, 2);
    int j = (ac >= 3 && !lua_isnil(L, 3)) ? (int)luaL_checknumber(L, 3) : (int)len;
    if (i < 0) i = (int)len + i + 1;
    if (j < 0) j = (int)len + j + 1;
    if (i < 1) i = 1;
    if (j > (int)len) j = (int)len;
    if (i > j || len == 0) lua_pushstring(L, "");
    else lua_pushlstring(L, str + (i - 1), (size_t)(j - i + 1));
    return 1;
}
static int l_ord(lua_State *L) {
    int ac = lua_gettop(L);
    size_t len = 0;
    const char *s = ac >= 1 ? lua_tolstring(L, 1, &len) : NULL;
    int idx = ac >= 2 ? (int)luaL_checknumber(L, 2) : 1;
    if (!s || idx < 1 || idx > (int)len) { lua_pushnil(L); return 1; }
    lua_pushnumber(L, (unsigned char)s[idx - 1]);
    return 1;
}
static int l_chr(lua_State *L) {
    char c = lua_gettop(L) >= 1 ? (char)(int)luaL_checknumber(L, 1) : 0;
    lua_pushlstring(L, &c, 1);
    return 1;
}

static int l_split(lua_State *L) {
    int ac = lua_gettop(L);
    lua_newtable(L);
    if (ac < 1 || !lua_isstring(L, 1)) return 1;
    const char *str = lua_tostring(L, 1);
    const char *sep = (ac >= 2 && lua_isstring(L, 2)) ? lua_tostring(L, 2) : ",";
    int conv_num = (ac < 3) ? 1 : lua_toboolean(L, 3);
    char sc = sep[0] ? sep[0] : ',';
    const char *p = str;
    int idx = 1;
    while (1) {
        const char *nx = strchr(p, sc);
        size_t sl = nx ? (size_t)(nx - p) : strlen(p);
        char *tmp = (char *)malloc(sl + 1);
        if (tmp) {
            memcpy(tmp, p, sl); tmp[sl] = '\0';
            char *ep = NULL;
            double nv = strtod(tmp, &ep);
            if (conv_num && sl > 0 && ep && *ep == '\0') lua_pushnumber(L, nv);
            else lua_pushstring(L, tmp);
            lua_rawseti(L, -2, idx++);
            free(tmp);
        }
        if (!nx) break;
        p = nx + 1;
    }
    return 1;
}
static int l_time(lua_State *L) {
    static struct timespec t0 = {0, 0};
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (t0.tv_sec == 0 && t0.tv_nsec == 0) t0 = now;
    double dt = (double)(now.tv_sec - t0.tv_sec) + (double)(now.tv_nsec - t0.tv_nsec) / 1e9;
    lua_pushnumber(L, dt);
    return 1;
}
static int l_stat(lua_State *L) {
    int n = lua_gettop(L) >= 1 ? (int)luaL_checknumber(L, 1) : 0;
    if (n == 7) { lua_pushnumber(L, 30); return 1; }
    if (n >= 90 && n <= 95) {
        time_t now = time(NULL);
        struct tm *lt = localtime(&now);
        if (lt) {
            if (n == 90) { lua_pushnumber(L, lt->tm_year + 1900); return 1; }
            if (n == 91) { lua_pushnumber(L, lt->tm_mon + 1); return 1; }
            if (n == 92) { lua_pushnumber(L, lt->tm_mday); return 1; }
            if (n == 93) { lua_pushnumber(L, lt->tm_hour); return 1; }
            if (n == 94) { lua_pushnumber(L, lt->tm_min); return 1; }
            if (n == 95) { lua_pushnumber(L, lt->tm_sec); return 1; }
        }
    }
    lua_pushnumber(L, 0);
    return 1;
}
static int l_sfx(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 1) p8_sfx_play((int)luaL_checknumber(L, 1), ac >= 2 ? (int)luaL_checknumber(L, 2) : -1,
                        ac >= 3 ? (int)luaL_checknumber(L, 3) : 0, ac >= 4 ? (int)luaL_checknumber(L, 4) : 32);
    return 0;
}
static int l_music(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac >= 1) p8_music_play((int)luaL_checknumber(L, 1), ac >= 2 ? (int)luaL_checknumber(L, 2) : 0,
                          ac >= 3 ? (int)luaL_checknumber(L, 3) : 0);
    return 0;
}
static int l_add(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 2 || !lua_istable(L, 1)) return 0;
    int n = (int)lua_rawlen(L, 1);
    int pos = (ac >= 3 && lua_isnumber(L, 3)) ? (int)lua_tonumber(L, 3) : (n + 1);
    if (pos < 1) pos = 1;
    if (pos > n + 1) pos = n + 1;
    for (int i = n; i >= pos; i--) {
        lua_rawgeti(L, 1, i);
        lua_rawseti(L, 1, i + 1);
    }
    lua_pushvalue(L, 2);
    lua_rawseti(L, 1, pos);
    lua_pushvalue(L, 2);
    return 1;
}
static int l_deli(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1 || !lua_istable(L, 1)) return 0;
    int n = (int)lua_rawlen(L, 1);
    if (n <= 0) return 0;
    int pos = (ac >= 2 && lua_isnumber(L, 2)) ? (int)lua_tonumber(L, 2) : n;
    if (pos < 1 || pos > n) return 0;
    lua_rawgeti(L, 1, pos);
    for (int i = pos; i < n; i++) {
        lua_rawgeti(L, 1, i + 1);
        lua_rawseti(L, 1, i);
    }
    lua_pushnil(L);
    lua_rawseti(L, 1, n);
    return 1;
}
static int l_del(lua_State *L) {
    if (lua_gettop(L) < 2 || !lua_istable(L, 1)) return 0;
    int n = (int)lua_rawlen(L, 1);
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        if (lua_rawequal(L, -1, 2)) {
            lua_pop(L, 1);
            for (int j = i; j < n; j++) {
                lua_rawgeti(L, 1, j + 1);
                lua_rawseti(L, 1, j);
            }
            lua_pushnil(L);
            lua_rawseti(L, 1, n);
            lua_pushvalue(L, 2);
            return 1;
        }
        lua_pop(L, 1);
    }
    return 0;
}
static int l_count(lua_State *L) {
    if (lua_gettop(L) < 1 || !lua_istable(L, 1)) { lua_pushnumber(L, 0); return 1; }
    int n = (int)lua_rawlen(L, 1);
    if (lua_gettop(L) < 2) { lua_pushnumber(L, n); return 1; }
    int c = 0;
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(L, 1, i);
        if (lua_rawequal(L, -1, 2)) c++;
        lua_pop(L, 1);
    }
    lua_pushnumber(L, c);
    return 1;
}
static int l_foreach(lua_State *L) {
    if (lua_gettop(L) < 2 || !lua_istable(L, 1) || !lua_isfunction(L, 2)) return 0;
    int n = (int)lua_rawlen(L, 1);
    for (int i = 1; i <= n; i++) {
        lua_pushvalue(L, 2);
        lua_rawgeti(L, 1, i);
        lua_call(L, 1, 0);
    }
    return 0;
}
static int all_iter(lua_State *L) {
    int idx = (int)lua_tointeger(L, lua_upvalueindex(2)) + 1;
    lua_pushinteger(L, idx);
    lua_replace(L, lua_upvalueindex(2));
    lua_rawgeti(L, lua_upvalueindex(1), idx);
    return 1;
}
static int l_all(lua_State *L) {
    if (!lua_istable(L, 1)) lua_newtable(L);
    else lua_pushvalue(L, 1);
    lua_pushinteger(L, 0);
    lua_pushcclosure(L, all_iter, 2);
    return 1;
}
static int l_printh(lua_State *L) {
    int ac = lua_gettop(L);
    if (ac < 1) return 0;
    luaL_tolstring(L, 1, NULL);
    const char *sv = lua_tostring(L, -1);
    if (ac >= 2 && lua_isstring(L, 2)) {
        const char *fn = lua_tostring(L, 2);
        if (fn && fn[0]) {
            mkdir("/mnt/sdcard/picoarch", 0755);
            mkdir("/mnt/sdcard/picoarch/Pico_emu", 0755);
            char path[512];
            if (fn[0] == '/') strncpy(path, fn, sizeof(path) - 1);
            else snprintf(path, sizeof(path), "/mnt/sdcard/picoarch/Pico_emu/%s", fn);
            path[sizeof(path) - 1] = '\0';
            int overwrite = (ac >= 3 && lua_toboolean(L, 3)) ? 1 : 0;
            FILE *f = fopen(path, overwrite ? "wb" : "ab");
            if (f) {
                fprintf(f, "%s\n", sv ? sv : "");
                fflush(f);
                fsync(fileno(f));
                fclose(f);
                sync();
            }
        }
    } else {
        printf("%s\n", sv ? sv : "");
    }
    lua_pop(L, 1);
    return 0;
}

static int l_cstore(lua_State *L) { (void)L; p8_cdata_flush(); return 0; }
static int l_reload(lua_State *L) { (void)L; return 0; }
static int l_run(lua_State *L) {
    (void)L;
    if (current_cart_path[0]) {
        strncpy(p8_pending_cart, current_cart_path, 255);
        p8_pending_cart[255] = '\0';
    }
    return 0;
}
static int l_load_cart(lua_State *L) {
    if (lua_gettop(L) >= 1 && lua_isstring(L, 1)) {
        const char *fn = lua_tostring(L, 1);
        const char *sl = strrchr(current_cart_path, '/');
        if (sl) {
            size_t dlen = (size_t)(sl - current_cart_path + 1);
            if (dlen < sizeof(p8_pending_cart) - 1) {
                memcpy(p8_pending_cart, current_cart_path, dlen);
                strncpy(p8_pending_cart + dlen, fn, sizeof(p8_pending_cart) - dlen - 1);
            }
        } else {
            strncpy(p8_pending_cart, fn, 255);
        }
        p8_pending_cart[255] = '\0';
    }
    return 0;
}

static void register_pico8_api(lua_State *L) {
    luaL_openlibs(L);
    static const luaL_Reg p8_funcs[] = {
        {"cls", l_cls}, {"color", l_color}, {"cursor", l_cursor},
        {"camera", l_camera}, {"clip", l_clip},
        {"pal", l_pal}, {"palt", l_palt}, {"fillp", l_fillp},
        {"pset", l_pset}, {"pget", l_pget},
        {"line", l_line}, {"rect", l_rect}, {"rectfill", l_rectfill},
        {"circ", l_circ}, {"circfill", l_circfill},
        {"spr", l_spr}, {"sspr", l_sspr},
        {"map", l_map}, {"mget", l_mget}, {"mset", l_mset},
        {"fget", l_fget}, {"fset", l_fset},
        {"print", l_print},
        {"btn", l_btn}, {"btnp", l_btnp},
        {"cartdata", l_cartdata}, {"dget", l_dget}, {"dset", l_dset},
        {"peek", l_peek}, {"poke", l_poke},
        {"peek2", l_peek2}, {"poke2", l_poke2},
        {"peek4", l_peek4}, {"poke4", l_poke4},
        {"memcpy", l_memcpy}, {"memset", l_memset},
        {"flr", l_flr}, {"ceil", l_ceil}, {"abs", l_abs},
        {"sgn", l_sgn}, {"sqrt", l_sqrt},
        {"min", l_min}, {"max", l_max}, {"mid", l_mid},
        {"sin", l_sin}, {"cos", l_cos}, {"atan2", l_atan2},
        {"rnd", l_rnd}, {"srand", l_srand},
        {"band", l_band}, {"bor", l_bor}, {"bxor", l_bxor},
        {"bnot", l_bnot}, {"shl", l_shl}, {"shr", l_shr},
        {"tostr", l_tostr}, {"tonum", l_tonum}, {"sub", l_sub},
        {"ord", l_ord}, {"chr", l_chr}, {"split", l_split},
        {"time", l_time}, {"t", l_time}, {"stat", l_stat},
        {"sfx", l_sfx}, {"music", l_music},
        {"add", l_add}, {"del", l_del}, {"deli", l_deli},
        {"count", l_count}, {"foreach", l_foreach}, {"all", l_all},
        {"printh", l_printh}, {"cstore", l_cstore}, {"reload", l_reload},
        {"run", l_run}, {"load", l_load_cart},
        {NULL, NULL}
    };
    for (int i = 0; p8_funcs[i].name; i++) {
        lua_pushcfunction(L, p8_funcs[i].func);
        lua_setglobal(L, p8_funcs[i].name);
    }
}

static const char *find_section(const char *buf, const char *tag) {
    const char *p = buf;
    size_t tlen = strlen(tag);
    while (p && *p) {
        if (strncmp(p, tag, tlen) == 0 && (p[tlen] == '\r' || p[tlen] == '\n' || p[tlen] == '\0')) {
            const char *nl = strchr(p, '\n');
            return nl ? nl + 1 : p + tlen;
        }
        const char *nl = strchr(p, '\n');
        p = nl ? nl + 1 : NULL;
    }
    return NULL;
}

static const char *find_next_section(const char *p) {
    while (p && *p) {
        if (p[0] == '_' && p[1] == '_' &&
            (strncmp(p, "__lua__", 7) == 0 || strncmp(p, "__gfx__", 7) == 0 ||
             strncmp(p, "__gff__", 7) == 0 || strncmp(p, "__map__", 7) == 0 ||
             strncmp(p, "__sfx__", 7) == 0 || strncmp(p, "__music__", 9) == 0 ||
             strncmp(p, "__label__", 9) == 0)) {
            return p;
        }
        const char *nl = strchr(p, '\n');
        p = nl ? nl + 1 : NULL;
    }
    return NULL;
}

int p8_load_cart(const char *filepath) {
    p8_cdata_flush();
    p8_cdata_loaded = 0;
    p8_cdata_path[0] = '\0';
    p8_pending_cart[0] = '\0';
    last_err[0] = '\0';

    strncpy(current_cart_path, filepath, sizeof(current_cart_path) - 1);
    current_cart_path[sizeof(current_cart_path) - 1] = '\0';

    const char *sl = strrchr(filepath, '/');
    const char *bn = sl ? sl + 1 : filepath;
    char cid[128];
    strncpy(cid, bn, sizeof(cid) - 1); cid[sizeof(cid) - 1] = '\0';
    char *dot = strrchr(cid, '.');
    if (dot) *dot = '\0';
    p8_set_default_cart_id(cid);

    FILE *f = fopen(filepath, "rb");
    if (!f) { snprintf(last_err, sizeof(last_err), "NO SE PUDO ABRIR CARTUCHO"); return 0; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); snprintf(last_err, sizeof(last_err), "CARTUCHO VACIO O MUY GRANDE"); return 0; }

    char *raw = (char *)malloc((size_t)sz + 1);
    if (!raw) { fclose(f); return 0; }
    fread(raw, 1, (size_t)sz, f);
    raw[sz] = '\0';
    fclose(f);

    memset(p8_mem, 0, P8_MEM_SIZE);
    p8_gfx_reset();

    const char *sec_gfx = find_section(raw, "__gfx__");
    if (sec_gfx) { const char *e = find_next_section(sec_gfx); parse_gfx_section(sec_gfx, e ? e : raw + sz); }
    const char *sec_gff = find_section(raw, "__gff__");
    if (sec_gff) { const char *e = find_next_section(sec_gff); parse_gff_section(sec_gff, e ? e : raw + sz); }
    const char *sec_map = find_section(raw, "__map__");
    if (sec_map) { const char *e = find_next_section(sec_map); parse_map_section(sec_map, e ? e : raw + sz); }
    const char *sec_sfx = find_section(raw, "__sfx__");
    if (sec_sfx) { const char *e = find_next_section(sec_sfx); parse_sfx_section(sec_sfx, e ? e : raw + sz); }
    const char *sec_mus = find_section(raw, "__music__");
    if (sec_mus) { const char *e = find_next_section(sec_mus); parse_music_section(sec_mus, e ? e : raw + sz); }

    const char *sec_lua = find_section(raw, "__lua__");
    const char *lua_end = sec_lua ? find_next_section(sec_lua) : NULL;
    if (!sec_lua) { sec_lua = raw; lua_end = raw + sz; }
    else if (!lua_end) { lua_end = raw + sz; }

    char *clean_lua = preprocess_pico8(sec_lua, (size_t)(lua_end - sec_lua));
    free(raw);
    if (!clean_lua) { snprintf(last_err, sizeof(last_err), "SIN MEMORIA LUA"); return 0; }

    if (L) { lua_close(L); L = NULL; }
    L = luaL_newstate();
    if (!L) { free(clean_lua); snprintf(last_err, sizeof(last_err), "ERROR LUA_NEWSTATE"); return 0; }
    register_pico8_api(L);

    int st = luaL_loadbuffer(L, clean_lua, strlen(clean_lua), bn);
    free(clean_lua);
    if (st != LUA_OK) {
        snprintf(last_err, sizeof(last_err), "ERR COMP: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return 0;
    }
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        snprintf(last_err, sizeof(last_err), "ERR RUN: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return 0;
    }
    return 1;
}

int p8_has_hook(const char *name) {
    if (!L) return 0;
    lua_getglobal(L, name);
    int is_fn = lua_isfunction(L, -1);
    lua_pop(L, 1);
    return is_fn;
}

void p8_call_hook(const char *name) {
    if (!L) return;
    lua_getglobal(L, name);
    if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        snprintf(last_err, sizeof(last_err), "%s: %s", name, lua_tostring(L, -1));
        lua_pop(L, 1);
    }
}
