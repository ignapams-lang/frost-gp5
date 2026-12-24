/* AVDTP Acceptor with one SBC Sink stream end point: see frost_avdtp.h.
 * Section numbers refer to AVDTP v1.3 unless another specification is named. */
#include "frost_avdtp.h"
typedef int frost_avdtp_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <string.h>

/* Signal identifiers (Table 8.6) */
enum {
    SIG_DISCOVER = 0x01, SIG_GET_CAPABILITIES = 0x02, SIG_SET_CONFIGURATION = 0x03, SIG_GET_CONFIGURATION = 0x04,
    SIG_RECONFIGURE = 0x05, SIG_OPEN = 0x06, SIG_START = 0x07, SIG_CLOSE = 0x08, SIG_SUSPEND = 0x09, SIG_ABORT = 0x0A,
    SIG_SECURITY_CONTROL = 0x0B, SIG_GET_ALL_CAPABILITIES = 0x0C, SIG_DELAYREPORT = 0x0D
};
enum { PT_SINGLE = 0, PT_START = 1, PT_CONTINUE = 2, PT_END = 3 };         /* Table 8.4 */
enum { MT_COMMAND = 0, MT_GENERAL_REJECT = 1, MT_ACCEPT = 2, MT_REJECT = 3 };   /* Table 8.5 */
/* Service categories (Table 8.47) */
enum { CAT_TRANSPORT = 1, CAT_REPORTING = 2, CAT_RECOVERY = 3, CAT_CP = 4, CAT_ROHC = 5, CAT_MUX = 6, CAT_CODEC = 7, CAT_DELAY = 8 };
#define AV_NONE 0xFFu
#define MEDIA_AUDIO 0x0u            /* Assigned Numbers 6.3.1 */
#define CODEC_SBC 0x00u             /* Assigned Numbers 6.5.1 */

static int av_time_reached(uint32_t now, uint32_t t) { return t && (int32_t)(now - t) >= 0; }
static uint32_t av_deadline(uint32_t now, uint32_t ms) { uint32_t t = now + ms; return t ? t : 1u; }
static void av_notify(frost_avdtp *s, int ev, uint32_t v) { if (s->ops.event) s->ops.event(s->ops.ctx, ev, v); }

static void av_set_state(frost_avdtp *s, uint8_t st)
{
    if (s->state == st) return;
    s->state = st;
    if (st == FROST_AVDTP_IDLE) { s->release_at = 0; s->int_seid = 0; }
    av_notify(s, FROST_AVDTP_EV_STATE, st);
}

/* ---------------------------------------------------------------- answers */
static void av_answer(frost_avdtp *s, uint8_t label, uint8_t sig, uint8_t type, const uint8_t *d, uint16_t n)
{
    uint8_t h[2];
    h[0] = (uint8_t)(label << 4 | PT_SINGLE << 2 | type);
    h[1] = sig;
    if (s->sig_ch != AV_NONE) frost_l2cap_send(s->l2, s->sig_ch, h, 2, d, n);
}
static void av_reject(frost_avdtp *s, uint8_t label, uint8_t sig, const uint8_t *d, uint16_t n, uint8_t err)
{
    av_answer(s, label, sig, MT_REJECT, d, n);
    av_notify(s, FROST_AVDTP_EV_REJECTED, (uint32_t)sig << 8 | err);
}
static void av_reject1(frost_avdtp *s, uint8_t label, uint8_t sig, uint8_t err) { av_reject(s, label, sig, &err, 1, err); }
static void av_reject2(frost_avdtp *s, uint8_t label, uint8_t sig, uint8_t first, uint8_t err)
{
    uint8_t d[2];
    d[0] = first; d[1] = err;
    av_reject(s, label, sig, d, 2, err);
}

/* Media Transport and Media Codec (SBC), as offered (caps) or as configured. */
static uint16_t av_capabilities(const frost_avdtp *s, uint8_t *d, int configured)
{
    d[0] = CAT_TRANSPORT; d[1] = 0;
    d[2] = CAT_CODEC; d[3] = 6; d[4] = MEDIA_AUDIO << 4; d[5] = CODEC_SBC;
    if (configured) memcpy(d + 6, s->sbc.info, 4);
    else frost_a2dp_sbc_caps(d + 6, s->cfg.max_bitpool);
    return 10;
}

/* Service capabilities of SET_CONFIGURATION or RECONFIGURE (8.9.1, 8.11.1, 8.21). Returns 0
 * and fills sbc, or the error with *cat the first failing category. */
static uint8_t av_parse_capabilities(const frost_avdtp *s, const uint8_t *p, uint16_t n, int reconfigure,
                                  frost_a2dp_sbc *sbc, int *have_codec, uint8_t *cat)
{
    uint16_t pos = 0;
    unsigned seen = 0;
    *have_codec = 0;
    *cat = 0;
    while (pos < n) {
        uint8_t c = p[pos], losc;
        const uint8_t *d;
        *cat = c;
        if (n - pos < 2 || p[pos + 1] > n - pos - 2) return FROST_AVDTP_BAD_LENGTH;
        losc = p[pos + 1];
        d = p + pos + 2;
        pos = (uint16_t)(pos + 2 + losc);
        if (c == 0 || c > CAT_DELAY) return FROST_AVDTP_BAD_SERV_CATEGORY;
        if (seen & (1u << c)) return FROST_AVDTP_BAD_PAYLOAD_FORMAT;           /* at most one per category */
        seen |= 1u << c;
        if (reconfigure && c != CAT_CODEC && c != CAT_CP) return FROST_AVDTP_INVALID_CAPABILITIES;
        switch (c) {
        case CAT_TRANSPORT: if (losc) return FROST_AVDTP_BAD_MEDIA_TRANSPORT_FORMAT; break;
        case CAT_REPORTING: return losc ? FROST_AVDTP_BAD_LENGTH : FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
        case CAT_RECOVERY:
            if (losc != 3) return FROST_AVDTP_BAD_RECOVERY_FORMAT;
            if (d[0] != 0x01) return FROST_AVDTP_BAD_RECOVERY_TYPE;             /* only RFC 2733 exists */
            if (!d[1] || d[1] > 0x18 || !d[2] || d[2] > 0x18) return FROST_AVDTP_BAD_RECOVERY_FORMAT;
            return FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
        case CAT_CP: return losc < 2 ? FROST_AVDTP_BAD_CP_FORMAT : FROST_A2DP_ERR_INVALID_CP_TYPE;
        case CAT_ROHC: return losc != 1 ? FROST_AVDTP_BAD_ROHC_FORMAT : FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
        case CAT_MUX: return losc < 3 || losc > 7 ? FROST_AVDTP_BAD_MULTIPLEXING_FORMAT : FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
        case CAT_DELAY: return losc ? FROST_AVDTP_BAD_LENGTH : FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
        default: {                                                               /* media codec */
            uint8_t err;
            if (losc < 2) return FROST_AVDTP_BAD_PAYLOAD_FORMAT;
            if (d[0] >> 4 != MEDIA_AUDIO) return FROST_AVDTP_UNSUPPORTED_CONFIGURATION;
            if (d[1] != CODEC_SBC)
                return d[1] <= 0x04 || d[1] == 0xFF ? FROST_A2DP_ERR_NOT_SUPPORTED_CODEC_TYPE : FROST_A2DP_ERR_INVALID_CODEC_TYPE;
            if (losc != 6) return FROST_A2DP_ERR_INVALID_CODEC_PARAMETER;
            err = frost_a2dp_sbc_check(d + 2, s->cfg.max_bitpool, sbc);
            if (err) return err;
            *have_codec = 1;
        } break;
        }
    }
    if (!reconfigure && !(seen & (1u << CAT_TRANSPORT))) { *cat = CAT_TRANSPORT; return FROST_AVDTP_UNSUPPORTED_CONFIGURATION; }
    if (!reconfigure && !*have_codec) { *cat = CAT_CODEC; return FROST_AVDTP_UNSUPPORTED_CONFIGURATION; }
    return 0;
}

/* START and SUSPEND: every SEID listed is checked first, then the change is made. */
static void av_start_or_suspend(frost_avdtp *s, uint8_t label, uint8_t sig, const uint8_t *d, uint16_t n)
{
    uint16_t i;
    uint8_t need = sig == SIG_START ? FROST_AVDTP_OPEN : FROST_AVDTP_STREAMING;
    if (!n) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_LENGTH); return; }
    for (i = 0; i < n; i++) {
        uint8_t seid = d[i] >> 2;
        if (seid != FROST_AVDTP_SEID) { av_reject2(s, label, sig, (uint8_t)(seid << 2), FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state != need || (sig == SIG_START && s->media_ch == AV_NONE) || !s->media_up) {
            av_reject2(s, label, sig, (uint8_t)(seid << 2), FROST_AVDTP_BAD_STATE); return;
        }
    }
    av_answer(s, label, sig, MT_ACCEPT, 0, 0);
    if (sig == SIG_START) s->rx.have_seq = 0;      /* a new burst may start anywhere */
    av_set_state(s, sig == SIG_START ? FROST_AVDTP_STREAMING : FROST_AVDTP_OPEN);
}

/* One complete command (8.5-8.19). d/n is what follows the signal identifier. */
static void av_command(frost_avdtp *s, uint8_t label, uint8_t sig, const uint8_t *d, uint16_t n)
{
    uint8_t out[12], seid = n ? (uint8_t)(d[0] >> 2) : 0;
    switch (sig) {
    case 0x00: return;                                                     /* reserved: discarded (8.4.6) */
    case SIG_DISCOVER:
        if (n) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        out[0] = (uint8_t)(FROST_AVDTP_SEID << 2 | (s->state != FROST_AVDTP_IDLE ? 2u : 0u));
        out[1] = MEDIA_AUDIO << 4 | 1u << 3;                               /* audio, Sink */
        av_answer(s, label, sig, MT_ACCEPT, out, 2);
        return;
    case SIG_GET_CAPABILITIES:
    case SIG_GET_ALL_CAPABILITIES:
        if (n != 1) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject1(s, label, sig, FROST_AVDTP_BAD_ACP_SEID); return; }
        av_answer(s, label, sig, MT_ACCEPT, out, av_capabilities(s, out, 0));
        return;
    case SIG_SET_CONFIGURATION: {
        frost_a2dp_sbc sbc;
        uint8_t err, cat, int_seid;
        int have_codec;
        if (n < 2) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state != FROST_AVDTP_IDLE) { av_reject2(s, label, sig, 0, FROST_AVDTP_SEP_IN_USE); return; }
        int_seid = d[1] >> 2;
        if (int_seid == 0 || int_seid == 0x3F) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_PAYLOAD_FORMAT); return; }
        err = av_parse_capabilities(s, d + 2, (uint16_t)(n - 2), 0, &sbc, &have_codec, &cat);
        if (err) { av_reject2(s, label, sig, cat, err); return; }
        s->sbc = sbc;
        s->int_seid = int_seid;
        av_answer(s, label, sig, MT_ACCEPT, 0, 0);
        av_set_state(s, FROST_AVDTP_CONFIGURED);
        av_notify(s, FROST_AVDTP_EV_CONFIGURED, 0);
        return;
    }
    case SIG_GET_CONFIGURATION:
        if (n != 1) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject1(s, label, sig, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state == FROST_AVDTP_IDLE || s->state == FROST_AVDTP_CLOSING || s->state == FROST_AVDTP_ABORTING) {
            av_reject1(s, label, sig, FROST_AVDTP_BAD_STATE); return;
        }
        av_answer(s, label, sig, MT_ACCEPT, out, av_capabilities(s, out, 1));
        return;
    case SIG_RECONFIGURE: {
        frost_a2dp_sbc sbc;
        uint8_t err, cat;
        int have_codec;
        if (n < 1) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state == FROST_AVDTP_IDLE) { av_reject2(s, label, sig, 0, FROST_AVDTP_SEP_NOT_IN_USE); return; }
        if (s->state != FROST_AVDTP_OPEN) { av_reject2(s, label, sig, 0, FROST_AVDTP_BAD_STATE); return; }
        err = av_parse_capabilities(s, d + 1, (uint16_t)(n - 1), 1, &sbc, &have_codec, &cat);
        if (err) { av_reject2(s, label, sig, cat, err); return; }
        if (have_codec) s->sbc = sbc;
        av_answer(s, label, sig, MT_ACCEPT, 0, 0);
        av_notify(s, FROST_AVDTP_EV_CONFIGURED, 0);
        return;
    }
    case SIG_OPEN:
        if (n != 1) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject1(s, label, sig, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state != FROST_AVDTP_CONFIGURED) { av_reject1(s, label, sig, FROST_AVDTP_BAD_STATE); return; }
        av_answer(s, label, sig, MT_ACCEPT, 0, 0);
        av_set_state(s, FROST_AVDTP_OPEN);                 /* the phone opens the media channel next */
        return;
    case SIG_START:
    case SIG_SUSPEND:
        av_start_or_suspend(s, label, sig, d, n);
        return;
    case SIG_CLOSE:
        if (n != 1) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject1(s, label, sig, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state != FROST_AVDTP_OPEN && s->state != FROST_AVDTP_STREAMING) { av_reject1(s, label, sig, FROST_AVDTP_BAD_STATE); return; }
        av_answer(s, label, sig, MT_ACCEPT, 0, 0);
        if (s->media_ch == AV_NONE) { av_set_state(s, FROST_AVDTP_IDLE); return; }
        av_set_state(s, FROST_AVDTP_CLOSING);              /* the phone releases the media channel (6.13) */
        s->release_at = av_deadline(s->now, FROST_AVDTP_RELEASE_MS);
        return;
    case SIG_ABORT:
        if (n != 1 || seid != FROST_AVDTP_SEID) return;  /* invalid SEID: no answer (8.16.2) */
        av_answer(s, label, sig, MT_ACCEPT, 0, 0);
        if (s->media_ch == AV_NONE) { av_set_state(s, FROST_AVDTP_IDLE); return; }
        av_set_state(s, FROST_AVDTP_ABORTING);
        s->release_at = av_deadline(s->now, FROST_AVDTP_RELEASE_MS);
        return;
    case SIG_SECURITY_CONTROL:
        if (n < 1) { av_reject1(s, label, sig, FROST_AVDTP_BAD_LENGTH); return; }
        if (seid != FROST_AVDTP_SEID) { av_reject1(s, label, sig, FROST_AVDTP_BAD_ACP_SEID); return; }
        if (s->state == FROST_AVDTP_IDLE || s->state == FROST_AVDTP_CLOSING || s->state == FROST_AVDTP_ABORTING) {
            av_reject1(s, label, sig, FROST_AVDTP_BAD_STATE); return;
        }
        av_reject1(s, label, sig, FROST_AVDTP_NOT_SUPPORTED_COMMAND);   /* no content protection configured */
        return;
    case SIG_DELAYREPORT:
        av_reject1(s, label, sig, FROST_AVDTP_NOT_SUPPORTED_COMMAND);   /* delay reporting not offered */
        return;
    default:
        av_answer(s, label, sig, MT_GENERAL_REJECT, 0, 0);           /* 8.18 */
        av_notify(s, FROST_AVDTP_EV_REJECTED, (uint32_t)sig << 8);
        return;
    }
}

/* One L2CAP packet on the signaling channel (8.2-8.4). */
static void av_on_signal(frost_avdtp *s, const uint8_t *p, uint16_t len)
{
    uint8_t label, pt, mt;
    if (len < 1) return;
    label = p[0] >> 4; pt = (p[0] >> 2) & 3u; mt = p[0] & 3u;
    if (pt == PT_SINGLE) {
        s->frag_on = 0;                       /* a single packet ends any half-received message */
        if (mt != MT_COMMAND || len < 2) return;
        av_command(s, label, p[1] & 0x3Fu, p + 2, (uint16_t)(len - 2));
        return;
    }
    if (pt == PT_START) {
        s->frag_on = 0;
        if (mt != MT_COMMAND || len < 3 || p[1] == 0) return;
        s->frag_on = 1; s->frag_label = label; s->frag_nosp = p[1]; s->frag_sig = p[2] & 0x3Fu;
        s->frag_size = len; s->frag_got = 1; s->frag_len = 0;
        if (len - 3u <= FROST_AVDTP_SIG_MAX) { memcpy(s->frag, p + 3, len - 3u); s->frag_len = (uint16_t)(len - 3u); }
        else s->frag_len = 0xFFFF;            /* too long to keep: answered with BAD_LENGTH */
    } else {
        if (!s->frag_on || label != s->frag_label || mt != MT_COMMAND) return;
        if (pt == PT_CONTINUE ? len != s->frag_size || s->frag_got + 1u >= s->frag_nosp : len > s->frag_size) {
            s->frag_on = 0; return;           /* breaks the size rules of 8.4.5: discarded */
        }
        if (s->frag_len != 0xFFFF && s->frag_len + len - 1u <= FROST_AVDTP_SIG_MAX) {
            memcpy(s->frag + s->frag_len, p + 1, len - 1u); s->frag_len = (uint16_t)(s->frag_len + len - 1u);
        } else s->frag_len = 0xFFFF;
        s->frag_got++;
        if (pt == PT_CONTINUE) return;
    }
    if (s->frag_got != s->frag_nosp) { if (pt == PT_END) s->frag_on = 0; return; }
    s->frag_on = 0;
    if (s->frag_len == 0xFFFF) {
        uint8_t sig = s->frag_sig;
        if (sig == SIG_SET_CONFIGURATION || sig == SIG_RECONFIGURE || sig == SIG_START || sig == SIG_SUSPEND)
            av_reject2(s, s->frag_label, sig, 0, FROST_AVDTP_BAD_LENGTH);
        else if (sig != SIG_ABORT && sig != 0 && sig <= SIG_DELAYREPORT) av_reject1(s, s->frag_label, sig, FROST_AVDTP_BAD_LENGTH);
        else if (sig > SIG_DELAYREPORT) av_command(s, s->frag_label, sig, 0, 0);
        return;
    }
    av_command(s, s->frag_label, s->frag_sig, s->frag, s->frag_len);
}

/* ---------------------------------------------------------------- L2CAP service */
static int av_on_accept(void *ctx, uint8_t ch)
{
    frost_avdtp *s = (frost_avdtp *)ctx;
    if (s->sig_ch == AV_NONE) { s->sig_ch = ch; return 1; }                 /* the first channel signals */
    if (s->state == FROST_AVDTP_OPEN && s->media_ch == AV_NONE) { s->media_ch = ch; s->media_up = 0; return 1; }
    return 0;
}
static void av_on_open(void *ctx, uint8_t ch, uint16_t peer_mtu)
{
    frost_avdtp *s = (frost_avdtp *)ctx;
    (void)peer_mtu;
    if (ch == s->sig_ch) av_notify(s, FROST_AVDTP_EV_SIGNALING_UP, 0);
    else if (ch == s->media_ch) {
        s->media_up = 1;                 /* media channel configured and usable */
        frost_a2dp_rx_reset(&s->rx);
        av_notify(s, FROST_AVDTP_EV_MEDIA_UP, 0);
    }
}
static void av_on_closed(void *ctx, uint8_t ch)
{
    frost_avdtp *s = (frost_avdtp *)ctx;
    if (ch == s->sig_ch) {
        s->sig_ch = AV_NONE;
        s->frag_on = 0;
        if (s->media_ch != AV_NONE) frost_l2cap_close(s->l2, s->media_ch);
        av_set_state(s, FROST_AVDTP_IDLE);
        av_notify(s, FROST_AVDTP_EV_SIGNALING_DOWN, 0);
    } else if (ch == s->media_ch) {
        s->media_ch = AV_NONE;
        s->media_up = 0;
        av_notify(s, FROST_AVDTP_EV_MEDIA_DOWN, 0);
        if (s->state != FROST_AVDTP_IDLE && s->state != FROST_AVDTP_CONFIGURED) av_set_state(s, FROST_AVDTP_IDLE);
    }
}
static void av_on_data(void *ctx, uint8_t ch, const uint8_t *p, uint16_t len)
{
    frost_avdtp *s = (frost_avdtp *)ctx;
    if (ch == s->sig_ch) av_on_signal(s, p, len);
    else if (ch == s->media_ch) {
        if (s->state == FROST_AVDTP_STREAMING && s->ops.frame) frost_a2dp_media(&s->rx, &s->sbc, p, len, s->ops.frame, s->ops.ctx);
        else s->dropped_media++;
    }
}

void frost_avdtp_poll(frost_avdtp *s, uint32_t now_ms)
{
    s->now = now_ms;
    if (av_time_reached(now_ms, s->release_at)) {      /* the phone kept the media channel too long */
        s->release_at = 0;
        if (s->media_ch != AV_NONE) frost_l2cap_close(s->l2, s->media_ch);
        else av_set_state(s, FROST_AVDTP_IDLE);
    }
}

int frost_avdtp_init(frost_avdtp *s, frost_l2cap *l2, const frost_avdtp_config *cfg, const frost_avdtp_ops *ops)
{
    frost_l2cap_service svc;
    memset(s, 0, sizeof *s);
    s->l2 = l2;
    if (cfg) s->cfg = *cfg;
    if (ops) s->ops = *ops;
    s->sig_ch = s->media_ch = AV_NONE;
    memset(&svc, 0, sizeof svc);
    svc.psm = FROST_L2CAP_PSM_AVDTP;
    svc.accept = av_on_accept;
    svc.open = av_on_open;
    svc.data = av_on_data;
    svc.closed = av_on_closed;
    svc.ctx = s;
    return frost_l2cap_register(l2, &svc);
}
#endif
