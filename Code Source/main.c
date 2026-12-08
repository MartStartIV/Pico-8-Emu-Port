#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "p8_hw.h"
#include "p8_gfx.h"
#include "p8_lua.h"
#include "p8_audio.h"

#define MAX_CARTS 256

static char cart_names[MAX_CARTS][128];
static int cart_count = 0;

static int cmp_cart_names(const void *a, const void *b) {
    return strcasecmp((const char *)a, (const char *)b);
}

static void scan_carts(void) {
    mkdir(CARTS_DIR, 0755);
    mkdir(CDATA_DIR, 0755);
    cart_count = 0;

    DIR *d = opendir(CARTS_DIR);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && cart_count < MAX_CARTS) {
        int len = (int)strlen(ent->d_name);
        if (len > 3 && strcasecmp(ent->d_name + len - 3, ".p8") == 0) {
            strncpy(cart_names[cart_count], ent->d_name, 127);
            cart_names[cart_count][127] = '\0';
            cart_count++;
        }
    }
    closedir(d);
    if (cart_count > 1) {
        qsort(cart_names, (size_t)cart_count, sizeof(cart_names[0]), cmp_cart_names);
    }
}

static int run_pause_menu(void) {
    p8_cdata_flush();
    int sel = 0;
    char filter_opt[32];
    const char *opts[5] = {
        "CONTINUAR",
        filter_opt,
        "REINICIAR CARTUCHO",
        "SELECTOR CARTUCHOS",
        "SALIR AL MENU"
    };

    while (1) {
        snprintf(filter_opt, sizeof(filter_opt), "FILTRO: %s", p8_smooth_filter ? "NITIDO" : "OFF");
        p8_hw_poll_input();
        if (p8_btnp(P8_UP))   sel = (sel + 4) % 5;
        if (p8_btnp(P8_DOWN)) sel = (sel + 1) % 5;
        if (p8_btnp(P8_X))    return 0;

        if (sel == 1 && (p8_btnp(P8_O) || p8_btnp(P8_LEFT) || p8_btnp(P8_RIGHT))) {
            p8_smooth_filter = !p8_smooth_filter;
        } else if (p8_btnp(P8_O)) {
            if (sel == 0) return 0;
            if (sel == 2) return 1;
            if (sel == 3) return 2;
            if (sel == 4) return 3;
        }

        p8_rectfill(14, 30, 113, 99, 1);
        p8_rect(14, 30, 113, 99, 7);
        p8_print("PAUSA PICO-8", 38, 33, 10, 1);
        char abuf[40];
        extern int p8_save_status;
        snprintf(abuf, sizeof(abuf), "SAV:%s D0:%x",
            p8_save_status==2?"LOAD":(p8_save_status==1?"NEW":(p8_save_status==0?"OFF":"ERR")),
            (unsigned int)p8_cdata[0]);
        p8_print(abuf, 20, 41, p8_audio_ok ? 11 : 8, 1);

        for (int i = 0; i < 5; i++) {
            int y = 50 + i * 9;
            if (i == sel) p8_rectfill(18, y - 1, 109, y + 6, 8);
            p8_print(opts[i], 22, y, i == sel ? 7 : 6, 1);
        }
        p8_hw_flip();
        usleep(16000);
    }
}

static int run_cart_browser(void) {
    scan_carts();
    int sel = 0, scroll = 0, warmup = 10;
    while (1) {
        p8_hw_poll_input();
        if (warmup > 0) { warmup--; p8_hw_flip(); usleep(16000); continue; }
        if (p8_btnp(P8_PAUSE)) return -1;

        if (cart_count > 0) {
            if (p8_btnp(P8_UP))   sel = (sel + cart_count - 1) % cart_count;
            if (p8_btnp(P8_DOWN)) sel = (sel + 1) % cart_count;
            if (p8_btnp(P8_O))    return sel;
            if (sel < scroll) scroll = sel;
            if (sel >= scroll + 11) scroll = sel - 10;
        }

        p8_gfx_reset();
        p8_cls(1);
        p8_rectfill(0, 0, 127, 15, 2);
        p8_print("PICO-8 EMULATOR", 28, 5, 7, 1);

        if (cart_count == 0) {
            p8_print("SIN CARTUCHOS .P8 EN:", 16, 48, 8, 1);
            p8_print("/SDCARD/ROMS/PICO8/", 20, 58, 7, 1);
        } else {
            for (int i = scroll; i < cart_count && i < scroll + 11; i++) {
                int y = 20 + (i - scroll) * 8;
                if (i == sel) p8_rectfill(3, y - 1, 124, y + 6, 12);
                char short_name[32];
                strncpy(short_name, cart_names[i], 29);
                short_name[29] = '\0';
                p8_print(short_name, 6, y, i == sel ? 0 : 7, 1);
            }
        }

        p8_rectfill(0, 114, 127, 127, 0);
        p8_print("/SDCARD/ROMS/PICO8/*.P8", 6, 116, 13, 1);
        p8_print("[A] JUGAR   [SEL] SALIR", 6, 122, 10, 1);

        p8_hw_flip();
        usleep(16000);
    }
}

static void run_p8_hook_sh(const char *cart_path) {
    if (!cart_path || !cart_path[0]) return;
    char sh_path[512];
    strncpy(sh_path, cart_path, sizeof(sh_path) - 4);
    sh_path[sizeof(sh_path) - 4] = '\0';
    char *slash = strrchr(sh_path, '/');
    char *dot = strrchr(slash ? slash + 1 : sh_path, '.');
    if (dot && strcasecmp(dot, ".p8") == 0) {
        strcpy(dot, ".sh");
    } else {
        strcat(sh_path, ".sh");
    }
    if (access(sh_path, F_OK) == 0) {
        char cmd[600];
        snprintf(cmd, sizeof(cmd), "/bin/sh \"%s\"", sh_path);
        system(cmd);
    }
}

int main(int argc, char **argv) {
    if (p8_hw_init() != 0) return 1;
    p8_audio_init();
    p8_gfx_reset();

    int direct_arg = (argc > 1);
    char active_cart_path[256] = {0};

    while (1) {
        int choice = 0;
        if (!direct_arg) {
            choice = run_cart_browser();
            if (choice < 0) break;
            snprintf(active_cart_path, sizeof(active_cart_path), "%s/%s", CARTS_DIR, cart_names[choice]);
        } else {
            strncpy(active_cart_path, argv[1], 255);
            active_cart_path[255] = '\0';
        }

    reload_cart:
        p8_pending_cart[0] = '\0';
        p8_music_play(-1, 0, 0);
        p8_sfx_play(-1, -1, 0, 0);
        p8_cls(1);
        p8_print("CARGANDO CARTUCHO...", 22, 58, 7, 1);
        p8_hw_flip();

        run_p8_hook_sh(active_cart_path);
        if (!p8_load_cart(active_cart_path)) {
            const char *err = p8_get_error();
            FILE *fe = fopen("/mnt/sdcard/picoarch/Pico_emu/last_lua_err.txt", "w");
            if (fe) { fprintf(fe, "%s\n", err); fclose(fe); }
            p8_cls(8);
            p8_print("ERR LOAD:", 4, 8, 7, 1);
            int ey = 20;
            for (int off = 0; err[off] && ey < 118; off += 30, ey += 8) {
                char line[34]; strncpy(line, err + off, 30); line[30] = 0;
                p8_print(line, 4, ey, 7, 1);
            }
            p8_hw_flip();
            sleep(5);
            if (direct_arg) break;
            continue;
        }

        if (p8_has_hook("_init")) { p8_cls(4); p8_print("EJECUTANDO _INIT...", 10, 58, 7, 1); p8_hw_flip(); p8_call_hook("_init"); }
        if (p8_pending_cart[0] != '\0') {
            p8_cdata_flush();
            strncpy(active_cart_path, p8_pending_cart, 255);
            active_cart_path[255] = '\0';
            goto reload_cart;
        }

        int use_60fps = p8_has_hook("_update60");
        int frame_us = use_60fps ? 16666 : 33333;
        int frame_cnt = 0;

        while (1) {
            struct timespec ts_f0, ts_f1;
            clock_gettime(CLOCK_MONOTONIC, &ts_f0);
            p8_hw_poll_input();
            if (p8_btnp(P8_PAUSE)) {
                int act = run_pause_menu();
                if (act == 1) goto reload_cart;
                if (act == 2) { direct_arg = 0; break; }
                if (act == 3) { p8_audio_close(); p8_hw_close(); return 0; }
            }

            if (use_60fps) p8_call_hook("_update60");
            else if (p8_has_hook("_update")) p8_call_hook("_update");

            if (p8_pending_cart[0] != '\0') {
                p8_cdata_flush();
                strncpy(active_cart_path, p8_pending_cart, 255);
                active_cart_path[255] = '\0';
                goto reload_cart;
            }

            if (p8_has_hook("_draw")) p8_call_hook("_draw");
            else { p8_cls(1); p8_print("CART LOAD INFO:", 6, 40, 10, 1); {
                const char *err = p8_get_error();
                FILE *fe = fopen("/mnt/sdcard/picoarch/Pico_emu/last_lua_err.txt", "w");
                if (fe) { fprintf(fe, "%s\n", err); fclose(fe); }
                int ey = 48;
                for (int off = 0; err[off] && ey < 112; off += 28, ey += 8) {
                    char line[32]; strncpy(line, err + off, 28); line[28] = 0;
                    p8_print(line, 4, ey, 7, 1);
                }
            } p8_print("[SEL] MENU", 6, 70, 6, 1); }

            if (p8_pending_cart[0] != '\0') {
                p8_cdata_flush();
                strncpy(active_cart_path, p8_pending_cart, 255);
                active_cart_path[255] = '\0';
                goto reload_cart;
            }

            p8_audio_step(use_60fps ? 1 : 2);
            p8_hw_flip();
            frame_cnt++;
            if ((frame_cnt % 180) == 0) p8_cdata_flush();
            clock_gettime(CLOCK_MONOTONIC, &ts_f1);
            long elapsed_us = (ts_f1.tv_sec - ts_f0.tv_sec) * 1000000L + (ts_f1.tv_nsec - ts_f0.tv_nsec) / 1000L;
            if (elapsed_us < frame_us) usleep((useconds_t)(frame_us - elapsed_us));
        }
        p8_cdata_flush();
        if (direct_arg) break;
    }

    p8_audio_close();
    p8_hw_close();
    return 0;
}
