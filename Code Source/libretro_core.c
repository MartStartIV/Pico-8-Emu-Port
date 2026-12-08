#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "p8_hw.h"
#include "p8_gfx.h"
#include "p8_lua.h"

#define RETRO_API_VERSION 1
#define RETRO_DEVICE_JOYPAD 1
#define RETRO_DEVICE_ID_JOYPAD_B      0
#define RETRO_DEVICE_ID_JOYPAD_Y      1
#define RETRO_DEVICE_ID_JOYPAD_SELECT 2
#define RETRO_DEVICE_ID_JOYPAD_START  3
#define RETRO_DEVICE_ID_JOYPAD_UP     4
#define RETRO_DEVICE_ID_JOYPAD_DOWN   5
#define RETRO_DEVICE_ID_JOYPAD_LEFT   6
#define RETRO_DEVICE_ID_JOYPAD_RIGHT  7
#define RETRO_DEVICE_ID_JOYPAD_A      8
#define RETRO_DEVICE_ID_JOYPAD_X      9

#define RETRO_PIXEL_FORMAT_RGB565 2
#define RETRO_ENVIRONMENT_SET_PIXEL_FORMAT 10
#define RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME 18

struct retro_system_info {
    const char *library_name;
    const char *library_version;
    const char *valid_extensions;
    bool need_fullpath;
    bool block_extract;
};

struct retro_game_geometry {
    unsigned base_width;
    unsigned base_height;
    unsigned max_width;
    unsigned max_height;
    float aspect_ratio;
};

struct retro_system_timing {
    double fps;
    double sample_rate;
};

struct retro_system_av_info {
    struct retro_game_geometry geometry;
    struct retro_system_timing timing;
};

struct retro_game_info {
    const char *path;
    const void *data;
    size_t size;
    const char *meta;
};

typedef bool (*retro_environment_t)(unsigned cmd, void *data);
typedef void (*retro_video_refresh_t)(const void *data, unsigned width, unsigned height, size_t pitch);
typedef void (*retro_audio_sample_t)(int16_t left, int16_t right);
typedef size_t (*retro_audio_sample_batch_t)(const int16_t *data, size_t frames);
typedef void (*retro_input_poll_t)(void);
typedef int16_t (*retro_input_state_t)(unsigned port, unsigned device, unsigned index, unsigned id);

static retro_environment_t env_cb = NULL;
static retro_video_refresh_t video_cb = NULL;
static retro_audio_sample_t audio_cb = NULL;
static retro_audio_sample_batch_t audio_batch_cb = NULL;
static retro_input_poll_t input_poll_cb = NULL;
static retro_input_state_t input_state_cb = NULL;

static uint16_t frame_buf[128 * 128];
static char loaded_path[512] = {0};
static int use_60fps = 0;
static int frame_counter = 0;

unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_set_environment(retro_environment_t cb) {
    env_cb = cb;
    bool no_game = false;
    if (env_cb) env_cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);
}
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { audio_cb = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }

void retro_get_system_info(struct retro_system_info *info) {
    memset(info, 0, sizeof(*info));
    info->library_name = "Pico8-C";
    info->library_version = "1.0-1MB";
    info->valid_extensions = "p8";
    info->need_fullpath = true;
    info->block_extract = false;
}

void retro_get_system_av_info(struct retro_system_av_info *info) {
    memset(info, 0, sizeof(*info));
    info->geometry.base_width = 128;
    info->geometry.base_height = 128;
    info->geometry.max_width = 128;
    info->geometry.max_height = 128;
    info->geometry.aspect_ratio = 1.0f;
    info->timing.fps = 60.0;
    info->timing.sample_rate = 22050.0;
}

void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }

void retro_init(void) {
    memset(p8_mem, 0, sizeof(p8_mem));
    memset(p8_cdata, 0, sizeof(p8_cdata));
    p8_gfx_reset();
}

void retro_deinit(void) {
    p8_cdata_flush();
}

void retro_reset(void) {
    if (loaded_path[0]) {
        p8_load_cart(loaded_path);
        if (p8_has_hook("_init")) p8_call_hook("_init");
        use_60fps = p8_has_hook("_update60");
    }
}

bool retro_load_game(const struct retro_game_info *game) {
    if (env_cb) {
        unsigned fmt = RETRO_PIXEL_FORMAT_RGB565;
        env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    }
    if (!game || !game->path) return false;
    strncpy(loaded_path, game->path, sizeof(loaded_path) - 1);
    loaded_path[sizeof(loaded_path) - 1] = '\0';

    if (!p8_load_cart(loaded_path)) return false;
    if (p8_has_hook("_init")) p8_call_hook("_init");
    use_60fps = p8_has_hook("_update60");
    frame_counter = 0;
    return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t num) {
    (void)type; (void)num;
    return retro_load_game(info);
}

void retro_unload_game(void) {
    p8_cdata_flush();
    loaded_path[0] = '\0';
}

void retro_run(void) {
    if (input_poll_cb) input_poll_cb();
    uint8_t mask = 0;
    if (input_state_cb) {
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT))  mask |= (1 << P8_LEFT);
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT)) mask |= (1 << P8_RIGHT);
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP))    mask |= (1 << P8_UP);
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN))  mask |= (1 << P8_DOWN);
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A) ||
            input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y))     mask |= (1 << P8_O);
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B) ||
            input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X))     mask |= (1 << P8_X);
    }
    p8_hw_set_input_mask(mask);

    if (use_60fps) {
        p8_call_hook("_update60");
        if (p8_has_hook("_draw")) p8_call_hook("_draw");
    } else if ((frame_counter & 1) == 0) {
        if (p8_has_hook("_update")) p8_call_hook("_update");
        if (p8_has_hook("_draw")) p8_call_hook("_draw");
    }

    p8_hw_render_rgb565(frame_buf);
    if (video_cb) video_cb(frame_buf, 128, 128, 128 * sizeof(uint16_t));

    if (audio_batch_cb) {
        static int16_t silence[368 * 2] = {0};
        audio_batch_cb(silence, 368);
    }

    frame_counter++;
    if (frame_counter % 120 == 0) p8_cdata_flush();
}

unsigned retro_get_region(void) { return 0; }
void *retro_get_memory_data(unsigned id) { return (id == 0) ? p8_mem : NULL; }
size_t retro_get_memory_size(unsigned id) { return (id == 0) ? P8_MEM_SIZE : 0; }
size_t retro_serialize_size(void) { return P8_MEM_SIZE; }
bool retro_serialize(void *data, size_t size) {
    if (!data || size < P8_MEM_SIZE) return false;
    memcpy(data, p8_mem, P8_MEM_SIZE);
    return true;
}
bool retro_unserialize(const void *data, size_t size) {
    if (!data || size < P8_MEM_SIZE) return false;
    memcpy(p8_mem, data, P8_MEM_SIZE);
    return true;
}
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned index, bool enabled, const char *code) { (void)index; (void)enabled; (void)code; }
