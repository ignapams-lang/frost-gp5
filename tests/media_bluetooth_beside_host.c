/* media_bluetooth.inc beside the own classic link (FROST_BLE_BESIDE): switching BLE off or on leaves the link's bits of
 * line 18 alone. The register stand-ins are media_bluetooth_host.c's. */
#define FROST_BLE_BESIDE 1
#include "firmware/controller/frost_btc.h"
#include "firmware/controller/frost_bt_share.h"
struct frost_btc_data frost_btc_data;
static unsigned asks;                                          /* what frost_bt_share_ask answers, once */
int frost_btc_on(void) { return 1; }
unsigned frost_bt_share_ask(int linked, int music, unsigned interval, uint32_t ms) { unsigned a = asks; (void)linked; (void)music; (void)interval; (void)ms; asks = 0; return a; }
#include "tests/media_bluetooth_host.c"
API void ask_for(unsigned ms, int music) { asks = ms; frost_btc_data.state = music ? 3u : 0u; }
API int awake(void) { return frost_ble_awake; }
API void set_reg(unsigned a, unsigned v) { R32(a) = v; }
API unsigned reg_at(unsigned a) { return R32(a); }
