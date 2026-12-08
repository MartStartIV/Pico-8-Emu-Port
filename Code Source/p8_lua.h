#ifndef P8_LUA_H
#define P8_LUA_H

extern char p8_pending_cart[256];

int  p8_load_cart(const char *path);
int  p8_load_cart_from_string(const char *cart_text, const char *cart_id);
void p8_call_hook(const char *fn_name);
int  p8_has_hook(const char *fn_name);
const char *p8_get_error(void);

#endif
