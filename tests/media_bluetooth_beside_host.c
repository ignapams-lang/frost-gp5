/* media_bluetooth.inc beside the own classic link (FROST_BLE_BESIDE): switching BLE off or on leaves the link's bits of
 * line 18 alone. The register stand-ins are media_bluetooth_host.c's. */
#define FROST_BLE_BESIDE 1
#include "tests/media_bluetooth_host.c"
API void set_reg(unsigned a, unsigned v) { R32(a) = v; }
API unsigned reg_at(unsigned a) { return R32(a); }
