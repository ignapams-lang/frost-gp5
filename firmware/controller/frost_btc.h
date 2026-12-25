/* Frost's own Bluetooth Classic link (frost_btc.c). */
#ifndef FROST_BTC_H
#define FROST_BTC_H
#include <stdint.h>
enum { FROST_BTC_OFF, FROST_BTC_SCAN, FROST_BTC_FIRST, FROST_BTC_LINK, FROST_BTC_GAVE_UP };
/* tools/bt_own.py reads these words in this order */
struct frost_btc_count {
    uint32_t calls, fhs, fhs_bad, unfinished, first, first_none, links, lost;
    uint32_t offset, fine_lt, link_ms, link_ms_most, windows, synced, missed, late;
    uint32_t poll, null, lmp, other, bad, last_status, last_lmp, gap_most;
    uint32_t errors, why, where, resets, skipped, irqs, half, half_fhs;
    uint32_t put, sent, dropped, repeats, ops[4];                 /* messages queued, taken by the PC, links we ended, messages that came twice; the last 16 */
    uint32_t searched;                                         /* searches answered */
    uint32_t quiet[4], quiet_slots, quiet_heard;               /* silences of the caller of 64, 128, 256, 512 slots and more; all their slots; the windows in them */
};
extern struct frost_btc_count frost_btc_count;
struct frost_btc_data { uint32_t put, sent, got, twice, full, media, frames, bad_frames, lost_media, rate, state, played, unread, dropped, dry, hops; };   /* L2CAP's packets, then the stream */
extern struct frost_btc_data frost_btc_data;
/* frost_btc_music.c */
void frost_btc_music_reset(void);
void frost_btc_music_frame(const uint8_t *sbc, unsigned bytes);
void frost_btc_music_poll(void);
int frost_btc_start(const uint8_t addr[6]);                    /* main loop; addr[0] the least significant byte; BLE off */
void frost_btc_stop(void);
int frost_btc_on(void);
void frost_btc_irq(void);                                      /* interrupt line 18 */
void frost_btc_poll(void);                                     /* main loop */
int frost_btc_send(const uint8_t *message, unsigned bytes);    /* main loop; an LMP message, up to 17 bytes; 0: no room */
int frost_btc_send_data(int start, const uint8_t *p, unsigned bytes);   /* the same, up to 17 bytes of L2CAP */
int frost_btc_tune(unsigned what, uint32_t v, uint32_t *was);  /* the window's shape; v 0: only read. 1: taken */
void frost_btc_classify(uint8_t map[10], uint32_t ms);           /* how we hear the channels, as LMP tells it: 2 bits for each two */
/* Beside BLE: how often no window of the link ended for long; how often that was the core's fault; the last time: turns
 * overdue, the table's 16 entries and how many slots ago each turn was due */
struct frost_btc_quiet { uint32_t times, stuck, missed;       /* missed: ends the interrupt didn't tell, found by the main loop */
     uint8_t overdue, table[16]; int8_t age[16]; };
extern struct frost_btc_quiet frost_btc_quiet;
void frost_btc_refill(void);                                    /* beside BLE: place the link's turns again if none is left */
void frost_btc_channels(uint32_t at, int fewer, const uint8_t map[10]);   /* from that slot of the caller's clock; fewer 0: all 79 */
unsigned frost_btc_report(uint8_t *out, unsigned max, unsigned page);
void frost_btc_sync(uint32_t clk, uint32_t at, uint32_t fine, uint32_t *off, uint32_t *place);
unsigned frost_btc_widen(uint32_t gone, uint32_t *off, uint32_t *place);
void frost_btc_drop(void);                                     /* end the link, wait for a call again */
/* frost_btc_link.c: the link manager on this radio */
struct frost_btc_events { uint16_t log[32]; uint32_t n, cipher; uint8_t pairing, keys; };   /* log: event | value << 8 (frost_lmp.h) */
extern struct frost_btc_events frost_btc_events;
extern uint8_t frost_btc_bitpool;                              /* the most music bits we ask for, 20 to 53, from the next start */
void frost_btc_show(int on);                                   /* a search finds us, while there is no link */
extern uint8_t frost_btc_slots;                                /* 1, 3 or 5: the longest packets we take, from the next start */
extern uint8_t frost_btc_rate;                                 /* what the caller is asked to send (frost_lmp.h), 0: nothing */
void frost_btc_prefer(uint8_t rate);                           /* main loop: ask now */
extern uint8_t frost_btc_edr;                                  /* 1: take 2 Mb/s packets, from the next start (a trial) */
void frost_btc_packets(int edr);                               /* the caller's data comes in the 2 Mb/s types now, or not */
void frost_btc_link_start(const uint8_t addr[6]);
void frost_btc_link_up(const uint8_t peer[6], uint32_t clk, uint32_t ours);
void frost_btc_link_down(void);
void frost_btc_link_heard(const uint8_t *message, unsigned bytes);
int frost_btc_link_data(int start, const uint8_t *p, unsigned bytes);   /* the radio's interrupt; 0: no room */
void frost_btc_link_sent(const uint8_t *message);
void frost_btc_link_poll(void);
void frost_btc_stir(uint32_t v);
/* The radio's cipher, being looked for: where the key goes in the exchange memory (0: nowhere), its byte order, and the words
 * to change with it: place, bits to set. Set over USB, used when the PC asks for the cipher. */
struct frost_btc_try { uint16_t key_at, at[2], set[2]; uint8_t reversed; };
extern struct frost_btc_try frost_btc_try;
void frost_btc_cipher(const uint8_t *key);                     /* main loop; 0: off */
int frost_btc_try_set(const uint8_t *p);                       /* 11 bytes, low byte first; 1: taken */
extern uint32_t frost_btc_after[12]; extern uint8_t frost_btc_afters;   /* status | header << 16 of the packets after it */
void frost_btc_pair(int on);                                   /* accept a new pairing, for two minutes at most */
int frost_btc_read_fhs(const uint8_t p[18], uint8_t addr[6], uint8_t *lt, uint32_t *clk);
#endif
