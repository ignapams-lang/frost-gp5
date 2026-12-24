/* SDP server with the A2DP Audio Sink record: see frost_sdp.h.
 * Section numbers refer to the Bluetooth Core Specification v5.4, Vol 3 Part B. */
#include "frost_sdp.h"
typedef int frost_sdp_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <string.h>

enum {
    PDU_ERROR_RSP = 0x01, PDU_SEARCH_REQ = 0x02, PDU_SEARCH_RSP = 0x03, PDU_ATTR_REQ = 0x04, PDU_ATTR_RSP = 0x05,
    PDU_SEARCH_ATTR_REQ = 0x06, PDU_SEARCH_ATTR_RSP = 0x07
};
/* Data element types (3.2) */
enum { DE_NIL = 0, DE_UINT = 1, DE_INT = 2, DE_UUID = 3, DE_TEXT = 4, DE_BOOL = 5, DE_SEQ = 6, DE_ALT = 7, DE_URL = 8 };

/* ---------------------------------------------------------------- the records (big-endian elements) */
static const uint8_t v_server_handle[] = {0x0A, 0x00, 0x00, 0x00, 0x00};
static const uint8_t v_server_class[] = {0x35, 0x03, 0x19, 0x10, 0x00};           /* ServiceDiscoveryServer */
static const uint8_t v_server_versions[] = {0x35, 0x03, 0x09, 0x01, 0x00};        /* SDP 1.0 */
static const frost_sdp_attr server_attrs[] = {
    {0x0000, sizeof v_server_handle, v_server_handle},
    {0x0001, sizeof v_server_class, v_server_class},
    {0x0200, sizeof v_server_versions, v_server_versions},
};
static const uint8_t v_sink_handle[] = {0x0A, 0x00, 0x01, 0x00, 0x00};
static const uint8_t v_sink_class[] = {0x35, 0x03, 0x19, 0x11, 0x0B};             /* Audio Sink */
static const uint8_t v_sink_protocols[] = {                                       /* (L2CAP, AVDTP PSM), (AVDTP, 1.3) */
    0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19, 0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03};
static const uint8_t v_sink_browse[] = {0x35, 0x03, 0x19, 0x10, 0x02};            /* PublicBrowseRoot */
static const uint8_t v_sink_profiles[] = {0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03};   /* A2DP 1.3 */
static const char default_name[] = "Frost Audio";

/* ---------------------------------------------------------------- helpers */
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put_be16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

/* Header of one data element (3.1-3.3). Returns 0 when it does not fit in avail. */
static int de_head(const uint8_t *p, uint32_t avail, uint8_t *type, uint32_t *hl, uint32_t *dl)
{
    uint8_t si;
    if (avail < 1) return 0;
    *type = (uint8_t)(p[0] >> 3);
    si = (uint8_t)(p[0] & 7u);
    if (si <= 4) { *hl = 1; *dl = *type == DE_NIL ? 0u : 1u << si; }
    else if (si == 5) { if (avail < 2) return 0; *hl = 2; *dl = p[1]; }
    else if (si == 6) { if (avail < 3) return 0; *hl = 3; *dl = be16(p + 1); }
    else { if (avail < 5) return 0; *hl = 5; *dl = be32(p + 1); }
    if (*type == DE_NIL && si != 0) return 0;
    return *dl <= avail - *hl;
}

typedef struct { uint32_t handle; const frost_sdp_attr *attrs; uint8_t count; } record;

static unsigned records(const frost_sdp *s, record r[2])
{
    r[0].handle = 0; r[0].attrs = server_attrs; r[0].count = (uint8_t)(sizeof server_attrs / sizeof server_attrs[0]);
    r[1].handle = FROST_SDP_SINK_HANDLE; r[1].attrs = s->sink; r[1].count = (uint8_t)(sizeof s->sink / sizeof s->sink[0]);
    return 2;
}

/* Does the record hold this UUID (pattern element of dl octets) anywhere in its values? */
static int uuid_equals16(const uint8_t *u, uint32_t dl, uint16_t x)
{
    static const uint8_t base_tail[12] = {0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};
    if (dl == 2) return be16(u) == x;
    if (dl == 4) return be32(u) == x;
    return dl == 16 && u[0] == 0 && u[1] == 0 && be16(u + 2) == x && !memcmp(u + 4, base_tail, 12);
}
static int record_has(const record *r, const uint8_t *u, uint32_t dl)
{
    unsigned a;
    for (a = 0; a < r->count; a++) {
        const uint8_t *p = r->attrs[a].value;
        uint32_t left = r->attrs[a].len;
        while (left) {   /* flat walk: step into sequences, over everything else */
            uint8_t t; uint32_t hl, el;
            if (!de_head(p, left, &t, &hl, &el)) break;
            if (t == DE_UUID && el == 2 && uuid_equals16(u, dl, be16(p + 1))) return 1;
            if (t == DE_SEQ || t == DE_ALT) { p += hl; left -= hl; }
            else { p += hl + el; left -= hl + el; }
        }
    }
    return 0;
}
static int record_matches(const record *r, const uint8_t *pat, uint32_t len)
{
    while (len) {
        uint8_t t; uint32_t hl, dl;
        de_head(pat, len, &t, &hl, &dl);
        if (!record_has(r, pat + hl, dl)) return 0;
        pat += hl + dl; len -= hl + dl;
    }
    return 1;
}

/* Is attribute id asked for by the AttributeIDList contents (already checked)? */
static int wanted(const uint8_t *list, uint32_t len, uint16_t id)
{
    while (len) {
        if (list[0] == 0x09) { if (be16(list + 1) == id) return 1; list += 3; len -= 3; }
        else { if (id >= be16(list + 1) && id <= be16(list + 3)) return 1; list += 5; len -= 5; }
    }
    return 0;
}

/* ---------------------------------------------------------------- the response as a window over one stream */
typedef struct { uint8_t *out; uint32_t pos, from, to; } window;
static void w_put(window *w, const uint8_t *p, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++, w->pos++) if (w->pos >= w->from && w->pos < w->to) w->out[w->pos - w->from] = p[i];
}
static void w_seq(window *w, uint32_t dl)
{
    uint8_t h[3];
    if (dl <= 0xFF) { h[0] = 0x35; h[1] = (uint8_t)dl; w_put(w, h, 2); }
    else { h[0] = 0x36; put_be16(h + 1, (uint16_t)dl); w_put(w, h, 3); }
}
static uint32_t seq_size(uint32_t dl) { return (dl <= 0xFF ? 2u : 3u) + dl; }
static uint32_t list_dl(const record *r, const uint8_t *ids, uint32_t idlen)
{
    uint32_t n = 0;
    unsigned a;
    for (a = 0; a < r->count; a++) if (wanted(ids, idlen, r->attrs[a].id)) n += 3u + r->attrs[a].len;
    return n;
}
static void w_list(window *w, const record *r, const uint8_t *ids, uint32_t idlen)
{
    unsigned a;
    w_seq(w, list_dl(r, ids, idlen));
    for (a = 0; a < r->count; a++) {
        uint8_t h[3];
        if (!wanted(ids, idlen, r->attrs[a].id)) continue;
        h[0] = 0x09; put_be16(h + 1, r->attrs[a].id);
        w_put(w, h, 3);
        w_put(w, r->attrs[a].value, r->attrs[a].len);
    }
}

/* ---------------------------------------------------------------- request parsing */
/* A ServiceSearchPattern: a sequence of 1..12 UUIDs. Returns its total size, 0 on error. */
static uint32_t parse_pattern(const uint8_t *p, uint32_t avail, const uint8_t **body, uint32_t *blen)
{
    uint8_t t; uint32_t hl, dl, left, count = 0;
    const uint8_t *q;
    if (!de_head(p, avail, &t, &hl, &dl) || t != DE_SEQ || (p[0] & 7u) < 5) return 0;
    q = p + hl; left = dl;
    while (left) {
        uint8_t et; uint32_t ehl, edl;
        if (!de_head(q, left, &et, &ehl, &edl) || et != DE_UUID || ehl != 1 || (edl != 2 && edl != 4 && edl != 16)) return 0;
        q += ehl + edl; left -= ehl + edl; count++;
    }
    if (count < 1 || count > 12) return 0;
    *body = p + hl; *blen = dl;
    return hl + dl;
}
/* An AttributeIDList: 16-bit IDs (0x09) and 32-bit ranges (0x0A). */
static uint32_t parse_ids(const uint8_t *p, uint32_t avail, const uint8_t **body, uint32_t *blen)
{
    uint8_t t; uint32_t hl, dl, left;
    const uint8_t *q;
    if (!de_head(p, avail, &t, &hl, &dl) || t != DE_SEQ || (p[0] & 7u) < 5 || dl == 0) return 0;
    q = p + hl; left = dl;
    while (left) {
        if (q[0] == 0x09 && left >= 3) { q += 3; left -= 3; }
        else if (q[0] == 0x0A && left >= 5) { if (be16(q + 1) > be16(q + 3)) return 0; q += 5; left -= 5; }
        else return 0;
    }
    *body = p + hl; *blen = dl;
    return hl + dl;
}

/* Ties a continuation state to its request: the PDU ID and every parameter before the
 * continuation (the transaction ID and length differ between the two requests). */
static uint16_t request_check(uint8_t pid, const uint8_t *p, uint32_t n)
{
    uint32_t h = (0x811C9DC5u ^ pid) * 0x01000193u, i;
    for (i = 0; i < n; i++) { h ^= p[i]; h *= 0x01000193u; }
    return (uint16_t)(h ^ (h >> 16));
}

static void send_rsp(frost_sdp *s, uint8_t ch, uint8_t pid, uint16_t tid, uint16_t plen)
{
    s->rsp[0] = pid; put_be16(s->rsp + 1, tid); put_be16(s->rsp + 3, plen);
    frost_l2cap_send(s->l2, ch, s->rsp, (uint16_t)(5u + plen), 0, 0);
}
static void send_error(frost_sdp *s, uint8_t ch, uint16_t tid, uint16_t code)
{
    s->errors++;
    put_be16(s->rsp + 5, code);
    send_rsp(s, ch, PDU_ERROR_RSP, tid, 2);
}

/* ---------------------------------------------------------------- one request */
static void on_data(void *ctx, uint8_t ch, const uint8_t *p, uint16_t len)
{
    frost_sdp *s = (frost_sdp *)ctx;
    record rec[2];
    unsigned nrec = records(s, rec), i;
    uint8_t pid;
    uint16_t tid, plen, room, check, max, off = 0;
    uint32_t pos, n;
    const uint8_t *pat = 0, *ids = 0, *cont;
    uint32_t patlen = 0, idlen = 0;
    int target = -1;
    uint16_t mtu = frost_l2cap_peer_mtu(s->l2, ch);
    s->requests++;
    if (len < 5) { send_error(s, ch, len >= 3 ? be16(p + 1) : 0, FROST_SDP_ERR_PDU_SIZE); return; }
    pid = p[0]; tid = be16(p + 1); plen = be16(p + 3);
    if (plen != len - 5u) { send_error(s, ch, tid, FROST_SDP_ERR_PDU_SIZE); return; }
    if (pid != PDU_SEARCH_REQ && pid != PDU_ATTR_REQ && pid != PDU_SEARCH_ATTR_REQ) {
        send_error(s, ch, tid, FROST_SDP_ERR_SYNTAX); return;
    }
    p += 5; pos = 0;
    if (pid == PDU_ATTR_REQ) {
        uint32_t handle;
        if (plen < 4) { send_error(s, ch, tid, FROST_SDP_ERR_PDU_SIZE); return; }
        handle = be32(p);
        for (i = 0; i < nrec; i++) if (rec[i].handle == handle) target = (int)i;
        pos = 4;
    } else {
        n = parse_pattern(p, plen, &pat, &patlen);
        if (!n) { send_error(s, ch, tid, FROST_SDP_ERR_SYNTAX); return; }
        pos = n;
    }
    if (plen - pos < 2) { send_error(s, ch, tid, FROST_SDP_ERR_PDU_SIZE); return; }
    max = be16(p + pos); pos += 2;
    if (pid != PDU_SEARCH_REQ) {
        if (max < 7) { send_error(s, ch, tid, FROST_SDP_ERR_SYNTAX); return; }
        n = parse_ids(p + pos, plen - pos, &ids, &idlen);
        if (!n) { send_error(s, ch, tid, FROST_SDP_ERR_SYNTAX); return; }
        pos += n;
    } else if (max == 0) { send_error(s, ch, tid, FROST_SDP_ERR_SYNTAX); return; }
    if (pos >= plen || p[pos] > 16 || plen - pos - 1u != p[pos]) { send_error(s, ch, tid, FROST_SDP_ERR_PDU_SIZE); return; }
    cont = p + pos;
    check = request_check(pid, p, pos);
    if (cont[0] == 4) {
        if (be16(cont + 3) != check) { send_error(s, ch, tid, FROST_SDP_ERR_CONTINUATION); return; }
        off = be16(cont + 1);
    } else if (cont[0] != 0) { send_error(s, ch, tid, FROST_SDP_ERR_CONTINUATION); return; }
    if (pid == PDU_ATTR_REQ && target < 0) { send_error(s, ch, tid, FROST_SDP_ERR_HANDLE); return; }
    room = (uint16_t)(FROST_SDP_RSP_MAX - 5u - 5u);
    if (mtu < FROST_SDP_RSP_MAX) room = (uint16_t)(mtu > 10u + 6u ? mtu - 10u : 6u);

    if (pid == PDU_SEARCH_REQ) {
        uint32_t handles[2], total = 0, cap, cnt, k;
        uint8_t *o = s->rsp + 5;
        for (i = 0; i < nrec; i++) if (record_matches(&rec[i], pat, patlen) && total < max) handles[total++] = rec[i].handle;
        if (off > total || (cont[0] && off == total && total)) { send_error(s, ch, tid, FROST_SDP_ERR_CONTINUATION); return; }
        cap = (uint32_t)(room - 4u) / 4u;
        cnt = total - off < cap ? total - off : cap;
        put_be16(o, (uint16_t)total); put_be16(o + 2, (uint16_t)cnt);
        for (k = 0; k < cnt; k++) {
            uint32_t h = handles[off + k];
            o[4 + 4 * k] = (uint8_t)(h >> 24); o[5 + 4 * k] = (uint8_t)(h >> 16);
            o[6 + 4 * k] = (uint8_t)(h >> 8); o[7 + 4 * k] = (uint8_t)h;
        }
        o += 4 + 4 * cnt;
        if (off + cnt < total) { o[0] = 4; put_be16(o + 1, (uint16_t)(off + cnt)); put_be16(o + 3, check); o += 5; }
        else *o++ = 0;
        send_rsp(s, ch, PDU_SEARCH_RSP, tid, (uint16_t)(o - (s->rsp + 5)));
        return;
    }
    {
        window w;
        uint32_t total, chunk;
        uint8_t *o = s->rsp + 5;
        /* size of the whole AttributeList(s) */
        if (pid == PDU_ATTR_REQ) total = seq_size(list_dl(&rec[target], ids, idlen));
        else {
            uint32_t dl = 0;
            for (i = 0; i < nrec; i++) if (record_matches(&rec[i], pat, patlen)) dl += seq_size(list_dl(&rec[i], ids, idlen));
            total = seq_size(dl);
        }
        if (off >= total || total > 0xFFFFu) { send_error(s, ch, tid, FROST_SDP_ERR_CONTINUATION); return; }
        chunk = total - off;
        if (chunk > max) chunk = max;
        if (chunk > (uint32_t)room - 2u) chunk = (uint32_t)room - 2u;
        w.out = o + 2; w.pos = 0; w.from = off; w.to = off + chunk;
        if (pid == PDU_ATTR_REQ) w_list(&w, &rec[target], ids, idlen);
        else {
            uint32_t dl = 0;
            for (i = 0; i < nrec; i++) if (record_matches(&rec[i], pat, patlen)) dl += seq_size(list_dl(&rec[i], ids, idlen));
            w_seq(&w, dl);
            for (i = 0; i < nrec; i++) if (record_matches(&rec[i], pat, patlen)) w_list(&w, &rec[i], ids, idlen);
        }
        put_be16(o, (uint16_t)chunk);
        o += 2 + chunk;
        if (off + chunk < total) { o[0] = 4; put_be16(o + 1, (uint16_t)(off + chunk)); put_be16(o + 3, check); o += 5; }
        else *o++ = 0;
        send_rsp(s, ch, (uint8_t)(pid + 1), tid, (uint16_t)(o - (s->rsp + 5)));
    }
}

static int on_accept(void *ctx, uint8_t ch) { (void)ctx; (void)ch; return 1; }

int frost_sdp_init(frost_sdp *s, frost_l2cap *l2, const frost_sdp_config *cfg)
{
    frost_l2cap_service svc;
    const char *name = cfg && cfg->name ? cfg->name : default_name;
    size_t n = strlen(name);
    uint16_t features = cfg && cfg->features ? cfg->features : 0x0002u;
    memset(s, 0, sizeof *s);
    s->l2 = l2;
    if (n > FROST_SDP_NAME_MAX) n = FROST_SDP_NAME_MAX;
    s->name_el[0] = 0x25; s->name_el[1] = (uint8_t)n;           /* text string, 8-bit length */
    memcpy(s->name_el + 2, name, n);
    s->features_el[0] = 0x09; put_be16(s->features_el + 1, features);
    s->sink[0].id = 0x0000; s->sink[0].len = sizeof v_sink_handle; s->sink[0].value = v_sink_handle;
    s->sink[1].id = 0x0001; s->sink[1].len = sizeof v_sink_class; s->sink[1].value = v_sink_class;
    s->sink[2].id = 0x0004; s->sink[2].len = sizeof v_sink_protocols; s->sink[2].value = v_sink_protocols;
    s->sink[3].id = 0x0005; s->sink[3].len = sizeof v_sink_browse; s->sink[3].value = v_sink_browse;
    s->sink[4].id = 0x0009; s->sink[4].len = sizeof v_sink_profiles; s->sink[4].value = v_sink_profiles;
    s->sink[5].id = 0x0100; s->sink[5].len = (uint8_t)(2 + n); s->sink[5].value = s->name_el;
    s->sink[6].id = 0x0311; s->sink[6].len = 3; s->sink[6].value = s->features_el;
    memset(&svc, 0, sizeof svc);
    svc.psm = FROST_L2CAP_PSM_SDP;
    svc.accept = on_accept;
    svc.data = on_data;
    svc.ctx = s;
    return frost_l2cap_register(l2, &svc);
}
#endif
