/* The radio's window table, shared by Frost's own Bluetooth Classic link (frost_btc.c) and OpenGP5's BLE driver beside it
 * (bt/ble.c, as tools/media_compat.py adapts it for a --ble-beside test image). Only with FROST_BLE_BESIDE.
 *
 * At each slot (625 us) the core starts what the entry slot & 15 of the table says: 1 a classic window (frost_btc.c's link
 * structure), 2 a BLE event (one of ble.c's control structures). Alone, the classic link writes a window in every turn of
 * its caller 14 slots ahead, and BLE's events find no free entry. Here BLE asks first:
 *
 * - BLE claims its event's slots when it plans the event (ble.c schedule(), up to 2.5 s before): the start, and its
 *   receive window plus FROST_BLE_EVENT_SLOTS more. One event at a time, as ble.c plans them.
 * - The classic link writes no turn that reaches into the claim: a turn at slot k uses k, the caller's packet (up to
 *   frost_btc_slots long) and our answer after it. Turns it wrote before the claim come out of the table again while
 *   they are 2 slots or more ahead (the core reads an entry 230 us before its slot). A missed turn is one the caller
 *   repeats; the link counts it as missed.
 * - The classic link's long windows are not taken back: the link waits for their end. Waiting to be called (18 slots,
 *   one after the other) it places the next one after the claim, moved by whole turns (an even number of slots), or, while
 *   that is past the 16 slots the table holds, a little later (frost_btc_poll places it again). Its first turns after a
 *   call (32 slots, once a link) stay where they are, and the BLE event in them is skipped, as when its timer comes too
 *   late; unless BLE already wrote its entry, then they wait too.
 * - Neither side clears the other's entries: the classic link clears all but the one BLE holds, BLE only its own.
 *
 * Interrupt line 18 is the classic core's: its bits are the link's, but bit 9 (FROST_BT_SHARE_BLE_TIMER, the core's
 * fine timer) is BLE's alarm a few slots before an event. Each side reads, clears and switches on only its own bits.
 * The link's first start resets nothing: a BLE connection goes on (frost_bt_share_rearm arms its alarm again, in case). A
 * reset of the core (after an error, or a start after a stop) is BLE's too: frost_bt_share_ble ends its connection before
 * and starts it afresh after, from the main loop.
 *
 * Clocks count slots and wrap at 27 bits. Everything here runs with the Bluetooth interrupts held off: in the interrupts
 * themselves (lines 18 and 19 share level 2 and don't nest) or in the main loop with every interrupt off. */
#ifndef FROST_BT_SHARE_H
#define FROST_BT_SHARE_H
#include <stdint.h>

#define FROST_BT_SHARE_BLE_TIMER 0x200u                        /* line 18's bit that is BLE's */
#ifndef FROST_BLE_EVENT_SLOTS
#define FROST_BLE_EVENT_SLOTS 4u                               /* a BLE connection event after its receive window (C_MAXEVT) */
#endif
#ifndef FROST_BLE_EVENT_MUSIC
#define FROST_BLE_EVENT_MUSIC 1u                               /* ... while music plays: one exchange, data both ways */
#endif

struct frost_bt_share_count {
    uint32_t claims;                                           /* BLE events planned */
    uint32_t armed;                                            /* ... that got their entry */
    uint32_t refused;                                          /* ... that found a classic long window in their slots */
    uint32_t withheld;                                         /* classic turns not written: BLE's */
    uint32_t withdrawn;                                        /* classic turns taken out of the table again */
    uint32_t moved;                                            /* classic long windows placed after a claim */
    uint32_t resets;                                           /* classic core resets that BLE was told of */
    uint32_t heard, unheard, far;                              /* BLE's events that heard the central, that didn't; turns to the full reach */
};
extern struct frost_bt_share_count frost_bt_share_count;
extern void (*frost_bt_share_rearm)(void);                     /* ble.c: arm its alarm again */
extern void (*frost_bt_share_ble)(int on);                     /* BLE off, and from the start again: around a reset of the core */

/* the classic link (frost_btc.c) */
int frost_bt_share_from(uint32_t *slot, unsigned length, uint32_t now, int wait);   /* a long window: where; 0: not yet */
int frost_bt_share_may(uint32_t slot);                         /* a turn of the link at slot: 1 if it may be written */
int frost_bt_share_ours(unsigned at);                          /* an entry (its byte in the table): 1 if not BLE's */
int frost_bt_share_often(uint32_t now);                               /* 1: a BLE connection's events, not just advertising: windows of the link are rare */
void frost_bt_share_after_reset(void);
/* BLE (ble.c) */
void frost_bt_share_claim(uint32_t slot, unsigned length, uint32_t now);
int frost_bt_share_arm(uint32_t slot, unsigned length, uint32_t now);    /* 1: write the entry now */
/* How many of its connection's next events BLE leaves out while music plays: every one takes air the music needs, and a
 * central just repeats what wasn't taken. rest[0] with nothing said lately, rest[1] with traffic in the last 40 events. */
extern uint8_t frost_bt_share_rest[2];
/* How many slots a turn of the link needs free before BLE's claim. 0: its longest packet and the answer (frost_btc_slots + 1).
 * 2 to 6: that many, a trial over USB. 1: by itself: 2, the shortest packet and our answer, while BLE's events hear the
 * central. The central that plays the music is BLE's central too and starts nothing that would run into its own BLE event,
 * so a long packet never comes there, and the turns just before the event are its last chance to send. Music from another
 * device (a phone, with the web on a PC) knows nothing of BLE's events: its long packet there keeps the pedal's radio and
 * BLE's event hears nothing. After 3 of BLE's events in a row that heard nothing (frost_bt_share_heard) the link keeps the
 * full reach for the next 32 heard events, so BLE is never starved for long. Off by default: on the simulated air
 * (tools/bt_air.py, 2026-12-25) it gave the music little next to frost_bt_share_event, and cost BLE with music from a phone. */
extern uint8_t frost_bt_share_reach;
void frost_bt_share_heard(int heard);                          /* BLE, at a connection event's end: the central was heard */
/* The slots after its receive window a connection event may run (its C_MAXEVT and the claim's end): [0] without music,
 * [1] while music plays. One is an exchange both ways with data; the rest of a longer event's data waits for the next one.
 * Each slot of the claim that the event doesn't use is a turn the link misses: four cost the music most of what it lost
 * beside BLE on the simulated air (tools/bt_air.py). Over USB. */
extern uint8_t frost_bt_share_event[2];
unsigned frost_bt_share_event_slots(int music);
unsigned frost_bt_share_skip(int music, int traffic);
/* The central talks at every interval, heard or not, and when it also sends the music that is its own radio's time: with one
 * of 15 ms a PC never got all of the music across (2026-12-25). So the pedal asks for a longer one while music plays, and
 * for 15 ms again after. Main loop; interval in slots. Returns the ms to ask for now, the longest it may be, or 0. */
extern uint8_t frost_bt_share_interval;                        /* while music plays, in ms; 0: never ask */
unsigned frost_bt_share_ask(int linked, int music, unsigned interval, uint32_t ms);
void frost_bt_share_release(void);                             /* its event ended, was skipped or BLE stopped */
#endif
