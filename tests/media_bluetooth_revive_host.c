/* media_bluetooth.inc in an own-link image (FROST_BT_OWN): BLE's core that takes no event any more is reset, once the
 * watchdog's own cure failed three times. The register stand-ins are media_bluetooth_host.c's. */
#define FROST_BT_OWN 1
#include <stdint.h>
static unsigned slot_now(void);
static uint8_t our_addr[6];
static int slot_diff(unsigned a, unsigned b) { return (int)(a - b); }
static void fine_timer(unsigned slot) { (void)slot; }
void frost_btc_stop(void) { }
int frost_btc_start(const unsigned char addr[6]) { (void)addr; return 0; }
void (*frost_bt_share_rearm)(void);
void (*frost_bt_share_ble)(int on);
#include "tests/media_bluetooth_beside_host.c"
API void watch(unsigned events, unsigned restarts) { ble.events = events; ble.adv_restarts = restarts; }
API unsigned revived(void) { return frost_ble_revived; }
