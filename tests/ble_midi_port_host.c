/* frost_blemidi (firmware/controller/ble_midi_port.h) for the host tests: writes in, events out, replies to notifications. */
#include <stdint.h>
#include "firmware/controller/ble_midi_port.h"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
static struct frost_blemidi port;
static uint8_t sent[4096];
static unsigned sent_n, sent_count, fail;
static int notify(const uint8_t *v, unsigned n)
{
    unsigned i;
    if (fail) return -1;
    if (sent_n + 1u + n > sizeof sent) return -1;
    sent[sent_n++] = (uint8_t)n;                 /* length-prefixed values */
    for (i = 0; i < n; ++i) sent[sent_n++] = v[i];
    ++sent_count;
    return 0;
}
API void init(void) { static const struct frost_blemidi zero; port = zero; port.notify = notify; sent_n = sent_count = fail = 0; }
API void write_value(const uint8_t *p, unsigned n) { frost_blemidi_on_write(&port, p, n); }
API unsigned read_events(uint8_t *ev, unsigned max) { return frost_blemidi_port_read(&port, ev, max); }
API int reply(const uint8_t *ev, unsigned n, unsigned ms) { return frost_blemidi_port_write(&port, ev, n, ms); }
API void set_notify(int on) { frost_blemidi_set_notify(&port, on); }
API void reset(void) { frost_blemidi_reset(&port); }
API void failing(unsigned f) { fail = f; }
API unsigned sent_bytes(uint8_t *out, unsigned max) { unsigned i; for (i = 0; i < sent_n && i < max; ++i) out[i] = sent[i]; return sent_n; }
API void clear_sent(void) { sent_n = sent_count = 0; }
API unsigned stat(unsigned i)
{
    uint32_t v[] = { port.midi_rx, port.sysex_rx, port.sysex_tx, port.port_drop, port.notify_fail, port.n, sent_count };
    return i < sizeof v / sizeof v[0] ? v[i] : 0;
}
