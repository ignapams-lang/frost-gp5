/* The first answers to a computer or phone over Frost's own Bluetooth Classic link (Core spec, Vol 2 Part C), to try the
 * radio both ways. It knows no pairing: messages about keys stay unanswered, so the other side's stored key is left alone. */
#if defined(FROST_BT_OWN) || defined(FROST_BTC_HOST)
#include <string.h>
#include "frost_btc.h"
enum { NAME_REQ = 1, NAME_RES, ACCEPTED, NOT_ACCEPTED, CLOCK_REQ, CLOCK_RES, DETACH, IN_RAND, ENC_LAST = 18, SWITCH_REQ,
       RATE_AUTO = 35, RATE_WISH, VERSION_REQ, VERSION_RES, FEATURES_REQ, FEATURES_RES, QOS, MAX_SLOT = 45, MAX_SLOT_REQ, ACCURACY_REQ,
       ACCURACY_RES, SETUP_DONE, CONNECT_REQ = 51, SUPERVISION = 55, KEYS_FIRST = 59, SET_AFH, KEYS_LAST = 66, MORE = 127 };
enum { X_ACCEPTED = 1, X_NOT_ACCEPTED, X_FEATURES_REQ, X_FEATURES_RES, X_PAIR_FIRST = 25, X_PAIR_LAST = 30 };

unsigned frost_btc_answer(const uint8_t *in, uint8_t *out)
{
    static const char name[] = "Frost Audio";
    const unsigned op = in[0] >> 1, tid = in[0] & 1u, size = sizeof name - 1u;
    unsigned i, at;
    memset(out, 0, 17);
#define OP(x) out[0] = (uint8_t)((x) << 1 | tid)
    switch (op) {
    case NAME_REQ:
        at = in[1]; OP(NAME_RES); out[1] = (uint8_t)at; out[2] = (uint8_t)size;
        for (i = 0; i < 14u && at + i < size; i++) out[3u + i] = (uint8_t)name[at + i];
        return 17;
    case VERSION_REQ:                                          /* 4.2; no company: 0xFFFF is for tests */
        OP(VERSION_RES); out[1] = 8; out[2] = 0xFF; out[3] = 0xFF; return 6;
    case FEATURES_REQ: OP(FEATURES_RES); out[8] = 0x80; return 9;                  /* only extended feature pages */
    case CONNECT_REQ: case MAX_SLOT_REQ: OP(ACCEPTED); out[1] = (uint8_t)op; return 2;
    case SETUP_DONE: OP(SETUP_DONE); return 1;
    case CLOCK_REQ: OP(CLOCK_RES); return 3;
    case ACCURACY_REQ: OP(ACCURACY_RES); out[1] = 50; out[2] = 10; return 3;       /* 50 ppm, 10 us */
    case MORE:
        out[1] = X_NOT_ACCEPTED; out[2] = MORE; out[3] = in[1];
        if (in[1] == X_FEATURES_REQ) { OP(MORE); out[1] = X_FEATURES_RES; out[2] = in[2]; out[3] = 0; if (!in[2]) out[11] = 0x80; return 12; }
        if (in[1] <= X_FEATURES_RES || (in[1] >= X_PAIR_FIRST && in[1] <= X_PAIR_LAST)) return 0;
        OP(MORE); out[4] = 0x1A; return 5;                     /* a feature we don't have */
    case SWITCH_REQ: OP(NOT_ACCEPTED); out[1] = (uint8_t)op; out[2] = 0x21; return 3;       /* role change not allowed */
    default: break;
    }
    if (op == NAME_RES || op == ACCEPTED || op == NOT_ACCEPTED || op == CLOCK_RES || op == DETACH || (op >= IN_RAND && op <= ENC_LAST) ||
        op == RATE_AUTO || op == RATE_WISH || op == VERSION_RES || op == FEATURES_RES || op == QOS || op == MAX_SLOT || op == ACCURACY_RES ||
        op == SUPERVISION || (op >= KEYS_FIRST && op <= KEYS_LAST)) return 0;                /* wants none, or is about keys */
    OP(NOT_ACCEPTED); out[1] = (uint8_t)op; out[2] = 0x1A; return 3;
#undef OP
}
#endif
