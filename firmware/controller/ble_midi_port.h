/* BLE-MIDI <-> the platform's second MIDI port, for a Bluetooth stack that is not OpenGP5's driver (for example a
 * vendor stack that already owns the radio for classic audio and offers its own GATT server). The same framing as
 * OpenGP5 1.2.0's bt/ble.c (MIT, see THIRD_PARTY_NOTICES.md) with Frost's changes: writes to the BLE-MIDI
 * characteristic become USB-MIDI-shaped events for the main loop's protocol parser (SysEx, real-time, notes,
 * controllers, program changes), and the parser's replies become BLE-MIDI notifications of at most 20 bytes
 * (MTU 23), which web/ble.js decodes. Hardware-free; the main loop only (none of it runs in an interrupt).
 *
 * Wiring, for a stack with a GATT server (the plan in frost-ble-convivencia/PLAN.md):
 *   - a write (with or without response) to the MIDI characteristic value: frost_blemidi_on_write(value, length);
 *   - the CCCD: frost_blemidi_set_notify(bit 0 of the value); a new or lost connection: frost_blemidi_reset();
 *   - gp5_midi_port_read(ev, max) returns frost_blemidi_port_read(ev, max);
 *   - gp5_midi_port_write(ev, n) returns frost_blemidi_port_write(ev, n, ms), whose notify callback hands each value to
 *     the stack (a GATT notification of the MIDI characteristic). It returns 0 while notifications are off. */
#ifndef FROST_BLE_MIDI_PORT_H
#define FROST_BLE_MIDI_PORT_H
#include <stdint.h>

#ifndef FROST_BLEMIDI_PORTQ
#define FROST_BLEMIDI_PORTQ 128u                 /* events of 4 bytes waiting for the main loop */
#endif

struct frost_blemidi {
    uint8_t q[FROST_BLEMIDI_PORTQ][4];
    uint16_t head, n;
    uint8_t sx[3], sxn, in_sx;                   /* SysEx being cut into 3-byte events */
    uint8_t ch_msg[3], ch_n, ch_need, ch_status; /* a channel message being collected (running status) */
    uint8_t ox[20], oxn;                         /* the notification value being filled */
    uint8_t notify_on;
    int (*notify)(const uint8_t *value, unsigned n);   /* hands one notification value to the stack: 0 sent */
    uint32_t midi_rx, sysex_rx, sysex_tx, port_drop, notify_fail;
};

static void frost_blemidi_push(struct frost_blemidi *m, uint8_t cin, uint8_t a, uint8_t b, uint8_t c)
{
    unsigned i;
    if (m->n >= FROST_BLEMIDI_PORTQ) { m->port_drop++; return; }
    i = (m->head + m->n) % FROST_BLEMIDI_PORTQ;
    m->q[i][0] = cin; m->q[i][1] = a; m->q[i][2] = b; m->q[i][3] = c;
    m->n++;
}

/* MIDI bytes, timestamps removed */
static void frost_blemidi_bytes(struct frost_blemidi *m, const uint8_t *b, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        uint8_t v = b[i];
        if (v >= 0xF8u) { frost_blemidi_push(m, 0x0F, v, 0, 0); continue; }   /* real-time: anywhere */
        if (!m->in_sx && v != 0xF0) {
            if (v >= 0x80u && v < 0xF0u) {
                m->ch_status = v; m->ch_n = 0;
                m->ch_need = (v & 0xF0u) == 0xC0u || (v & 0xF0u) == 0xD0u ? 1u : 2u;
                continue;
            }
            if (v < 0x80u && m->ch_status) {
                m->ch_msg[m->ch_n++] = v;
                if (m->ch_n == m->ch_need) {
                    frost_blemidi_push(m, (uint8_t)(m->ch_status >> 4), m->ch_status, m->ch_msg[0],
                                       m->ch_need > 1u ? m->ch_msg[1] : 0);
                    m->ch_n = 0;
                }
            }
            continue;
        }
        if (v == 0xF0) { m->in_sx = 1; m->sxn = 0; }
        if (!m->in_sx) continue;
        m->sx[m->sxn++] = v;
        if (v == 0xF7) {
            frost_blemidi_push(m, (uint8_t)(0x04 + m->sxn), m->sx[0], m->sxn > 1 ? m->sx[1] : 0, m->sxn > 2 ? m->sx[2] : 0);
            m->sxn = 0; m->in_sx = 0; m->sysex_rx++;
        } else if (m->sxn == 3u) { frost_blemidi_push(m, 0x04, m->sx[0], m->sx[1], m->sx[2]); m->sxn = 0; }
    }
}

/* A write to the BLE-MIDI characteristic: [header][timestamp][status][data...]([timestamp][status or data...])...
 * A byte with bit 7 set is a timestamp, unless it directly follows one: then it is a status byte. */
static void frost_blemidi_on_write(struct frost_blemidi *m, const uint8_t *p, unsigned n)
{
    uint8_t out[20];
    unsigned i, k = 0, after_ts = 0;
    if (n < 2u || !(p[0] & 0x80u)) return;
    for (i = 1; i < n; i++) {
        uint8_t b = p[i];
        if ((b & 0x80u) && !after_ts) { after_ts = 1; continue; }
        after_ts = 0;
        if (k < sizeof out) out[k++] = b;
    }
    m->midi_rx++;
    frost_blemidi_bytes(m, out, k);
}

static void frost_blemidi_set_notify(struct frost_blemidi *m, int on) { m->notify_on = (uint8_t)!!on; }

/* a new or lost connection: nothing half done is carried over (frost_ble_conn_fresh in media_bluetooth.inc) */
static void frost_blemidi_reset(struct frost_blemidi *m)
{
    m->oxn = 0; m->sxn = m->in_sx = 0; m->ch_n = m->ch_status = 0; m->head = m->n = 0; m->notify_on = 0;
}

static unsigned frost_blemidi_port_read(struct frost_blemidi *m, uint8_t *ev, unsigned max)
{
    unsigned k = 0;
    while (m->n && k + 4u <= max) {
        ev[k] = m->q[m->head][0]; ev[k + 1] = m->q[m->head][1];
        ev[k + 2] = m->q[m->head][2]; ev[k + 3] = m->q[m->head][3];
        m->head = (uint16_t)((m->head + 1u) % FROST_BLEMIDI_PORTQ); m->n--; k += 4u;
    }
    return k;
}

static void frost_blemidi_flush(struct frost_blemidi *m)
{
    if (m->oxn > 1u && m->notify && m->notify(m->ox, m->oxn)) m->notify_fail++;
    m->oxn = 0;
}

/* The parser's reply (USB-MIDI SysEx events) -> notifications: [hdr][ts][F0..], [hdr][..], [hdr][..][ts][F7]. ms: a
 * millisecond clock for the timestamps. 0 while notifications are off (the reply is not sent), 1 otherwise. */
static int frost_blemidi_port_write(struct frost_blemidi *m, const uint8_t *ev, unsigned n, uint32_t ms)
{
    unsigned i, j;
    uint8_t hdr = (uint8_t)(0x80u | ((ms >> 7) & 0x3Fu)), ts = (uint8_t)(0x80u | (ms & 0x7Fu));
    if (!m->notify_on || !m->notify) return 0;
    for (i = 0; i + 4u <= n; i += 4u) {
        unsigned cin = ev[i] & 0x0Fu, cnt = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : cin == 5u ? 1u : 0u;
        for (j = 0; j < cnt; j++) {
            uint8_t b = ev[i + 1 + j];
            if (!m->oxn) { m->ox[0] = hdr; m->oxn = 1; }
            if (b == 0xF0 || b == 0xF7) {                       /* both get a timestamp before them */
                if (m->oxn + 2u > sizeof m->ox) { frost_blemidi_flush(m); m->ox[0] = hdr; m->oxn = 1; }
                m->ox[m->oxn++] = ts;
            } else if (m->oxn + 1u > sizeof m->ox) { frost_blemidi_flush(m); m->ox[0] = hdr; m->oxn = 1; }
            m->ox[m->oxn++] = b;
            if (b == 0xF7) { frost_blemidi_flush(m); m->sysex_tx++; }
        }
    }
    return 1;
}
#endif
