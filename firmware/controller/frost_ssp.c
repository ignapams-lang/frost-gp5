/* Secure Simple Pairing cryptography: see frost_ssp.h. */
#include "frost_ssp.h"
typedef int frost_ssp_translation_unit;   /* keeps the file a valid C unit when the option is off */
#if defined(FROST_BT_OWN) || defined(FROST_LMP_HOST)
#include <string.h>

#if defined(FROST_LMP_HOST)
uint32_t frost_ssp_mul32_count;
#define COUNT_MUL32(n) (frost_ssp_mul32_count += (n))
#else
#define COUNT_MUL32(n) ((void)0)
#endif

void frost_ssp_wipe(void *p, uint32_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n--) *v++ = 0;
}

/* ---------------------------------------------------------------- SHA-256 (FIPS 180-4) */
static const uint32_t sha_k[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[16], a, b, c, d, e, f, g, hh, t1, t2;
    unsigned i;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (i = 0; i < 64; i++) {
        if (i >= 16) {
            uint32_t w15 = w[(i + 1) & 15], w2 = w[(i + 14) & 15];
            w[i & 15] += (ROR(w15, 7) ^ ROR(w15, 18) ^ (w15 >> 3)) + w[(i + 9) & 15]
                       + (ROR(w2, 17) ^ ROR(w2, 19) ^ (w2 >> 10));
        }
        t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i & 15];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    frost_ssp_wipe(w, sizeof w);
}

void frost_sha256_init(frost_sha256_ctx *c)
{
    static const uint32_t iv[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                                   0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    memcpy(c->h, iv, sizeof iv);
    c->total_lo = c->total_hi = 0;
    c->fill = 0;
}

void frost_sha256_update(frost_sha256_ctx *c, const uint8_t *p, uint32_t n)
{
    while (n) {
        uint32_t take = 64u - c->fill;
        if (take > n) take = n;
        memcpy(c->buf + c->fill, p, take);
        c->fill = (uint8_t)(c->fill + take);
        p += take; n -= take;
        if ((c->total_lo += take) < take) c->total_hi++;
        if (c->fill == 64) { sha_block(c->h, c->buf); c->fill = 0; }
    }
}

void frost_sha256_final(frost_sha256_ctx *c, uint8_t out[32])
{
    uint32_t hi = c->total_hi << 3 | c->total_lo >> 29, lo = c->total_lo << 3;
    unsigned i;
    c->buf[c->fill++] = 0x80;
    if (c->fill > 56) {
        memset(c->buf + c->fill, 0, 64u - c->fill);
        sha_block(c->h, c->buf);
        c->fill = 0;
    }
    memset(c->buf + c->fill, 0, 56u - c->fill);
    for (i = 0; i < 4; i++) {
        c->buf[56 + i] = (uint8_t)(hi >> (24 - 8 * i));
        c->buf[60 + i] = (uint8_t)(lo >> (24 - 8 * i));
    }
    sha_block(c->h, c->buf);
    for (i = 0; i < 32; i++) out[i] = (uint8_t)(c->h[i >> 2] >> (24 - 8 * (i & 3)));
    frost_ssp_wipe(c, sizeof *c);
}

void frost_sha256(const uint8_t *p, uint32_t n, uint8_t out[32])
{
    frost_sha256_ctx c;
    frost_sha256_init(&c);
    frost_sha256_update(&c, p, n);
    frost_sha256_final(&c, out);
}

/* ---------------------------------------------------------------- HMAC (RFC 2104) */
void frost_hmac_init(frost_hmac_ctx *c, const uint8_t *key, uint32_t key_len)
{
    uint8_t k[64];
    unsigned i;
    memset(k, 0, sizeof k);
    if (key_len > 64) frost_sha256(key, key_len, k);
    else memcpy(k, key, key_len);
    for (i = 0; i < 64; i++) { c->opad_key[i] = (uint8_t)(k[i] ^ 0x5c); k[i] ^= 0x36; }
    frost_sha256_init(&c->inner);
    frost_sha256_update(&c->inner, k, 64);
    frost_ssp_wipe(k, sizeof k);
}

void frost_hmac_update(frost_hmac_ctx *c, const uint8_t *p, uint32_t n) { frost_sha256_update(&c->inner, p, n); }

void frost_hmac_final(frost_hmac_ctx *c, uint8_t out[32])
{
    uint8_t inner[32];
    frost_sha256_ctx o;
    frost_sha256_final(&c->inner, inner);
    frost_sha256_init(&o);
    frost_sha256_update(&o, c->opad_key, 64);
    frost_sha256_update(&o, inner, 32);
    frost_sha256_final(&o, out);
    frost_ssp_wipe(inner, sizeof inner);
    frost_ssp_wipe(c, sizeof *c);
}

void frost_hmac_sha256(const uint8_t *key, uint32_t key_len, const uint8_t *p, uint32_t n, uint8_t out[32])
{
    frost_hmac_ctx c;
    frost_hmac_init(&c, key, key_len);
    frost_hmac_update(&c, p, n);
    frost_hmac_final(&c, out);
}

/* ---------------------------------------------------------------- f1, g, f2, f3 (P-192) */
static void take128(frost_hmac_ctx *c, uint8_t out[16])
{
    uint8_t mac[32];
    frost_hmac_final(c, mac);
    memcpy(out, mac, 16);
    frost_ssp_wipe(mac, sizeof mac);
}

void frost_ssp_f1(const uint8_t u[24], const uint8_t v[24], const uint8_t x[16], uint8_t z, uint8_t out[16])
{
    frost_hmac_ctx c;
    frost_hmac_init(&c, x, 16);
    frost_hmac_update(&c, u, 24);
    frost_hmac_update(&c, v, 24);
    frost_hmac_update(&c, &z, 1);
    take128(&c, out);
}

uint32_t frost_ssp_g(const uint8_t u[24], const uint8_t v[24], const uint8_t x[16], const uint8_t y[16])
{
    frost_sha256_ctx c;
    uint8_t h[32];
    uint32_t r;
    frost_sha256_init(&c);
    frost_sha256_update(&c, u, 24);
    frost_sha256_update(&c, v, 24);
    frost_sha256_update(&c, x, 16);
    frost_sha256_update(&c, y, 16);
    frost_sha256_final(&c, h);
    r = (uint32_t)h[28] << 24 | (uint32_t)h[29] << 16 | (uint32_t)h[30] << 8 | h[31];
    frost_ssp_wipe(h, sizeof h);
    return r;
}

void frost_ssp_f2(const uint8_t w[24], const uint8_t n1[16], const uint8_t n2[16], const uint8_t key_id[4],
                  const uint8_t a1[6], const uint8_t a2[6], uint8_t out[16])
{
    frost_hmac_ctx c;
    frost_hmac_init(&c, w, 24);
    frost_hmac_update(&c, n1, 16);
    frost_hmac_update(&c, n2, 16);
    frost_hmac_update(&c, key_id, 4);
    frost_hmac_update(&c, a1, 6);
    frost_hmac_update(&c, a2, 6);
    take128(&c, out);
}

void frost_ssp_f3(const uint8_t w[24], const uint8_t n1[16], const uint8_t n2[16], const uint8_t r[16],
                  const uint8_t io_cap[3], const uint8_t a1[6], const uint8_t a2[6], uint8_t out[16])
{
    frost_hmac_ctx c;
    frost_hmac_init(&c, w, 24);
    frost_hmac_update(&c, n1, 16);
    frost_hmac_update(&c, n2, 16);
    frost_hmac_update(&c, r, 16);
    frost_hmac_update(&c, io_cap, 3);
    frost_hmac_update(&c, a1, 6);
    frost_hmac_update(&c, a2, 6);
    take128(&c, out);
}

/* ---------------------------------------------------------------- P-192 field arithmetic
 * Numbers are 6 little-endian 32-bit limbs, always fully reduced (< p).
 * p = 2^192 - 2^64 - 1, so 2^192 = 2^64 + 1 (mod p). */
typedef uint32_t fe[FROST_P192_LIMBS];
static const fe P192 = {0xffffffffu,0xffffffffu,0xfffffffeu,0xffffffffu,0xffffffffu,0xffffffffu};
static const fe N192 = {0xb4d22831u,0x146bc9b1u,0x99def836u,0xffffffffu,0xffffffffu,0xffffffffu};
static const fe B192 = {0xc146b9b1u,0xfeb8deecu,0x72243049u,0x0fa7e9abu,0xe59c80e7u,0x64210519u};
const uint8_t frost_p192_gx[24] = {0x18,0x8d,0xa8,0x0e,0xb0,0x30,0x90,0xf6,0x7c,0xbf,0x20,0xeb,
                                   0x43,0xa1,0x88,0x00,0xf4,0xff,0x0a,0xfd,0x82,0xff,0x10,0x12};
const uint8_t frost_p192_gy[24] = {0x07,0x19,0x2b,0x95,0xff,0xc8,0xda,0x78,0x63,0x10,0x11,0xed,
                                   0x6b,0x24,0xcd,0xd5,0x73,0xf9,0x77,0xa1,0x1e,0x79,0x48,0x11};

static void fe_from_bytes(fe r, const uint8_t b[24])
{
    unsigned i;
    for (i = 0; i < 6; i++) {
        const uint8_t *q = b + 20 - 4 * i;
        r[i] = (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3];
    }
}

static void fe_to_bytes(uint8_t b[24], const fe a)
{
    unsigned i;
    for (i = 0; i < 24; i++) b[23 - i] = (uint8_t)(a[i >> 2] >> (8 * (i & 3)));
}

/* -1, 0 or 1 */
static int fe_cmp(const fe a, const fe b)
{
    int i;
    for (i = 5; i >= 0; i--) {
        if (a[i] > b[i]) return 1;
        if (a[i] < b[i]) return -1;
    }
    return 0;
}

static int fe_is_zero(const fe a)
{
    return (a[0] | a[1] | a[2] | a[3] | a[4] | a[5]) == 0;
}

/* r = a - b over 192 bits, returns the borrow */
static uint32_t sub192(fe r, const fe a, const fe b)
{
    uint64_t t;
    uint32_t borrow = 0;
    unsigned i;
    for (i = 0; i < 6; i++) {
        t = (uint64_t)a[i] - b[i] - borrow;
        r[i] = (uint32_t)t;
        borrow = (uint32_t)(t >> 63);
    }
    return borrow;
}

/* r = x + carry * 2^192 reduced, for carry small */
static void fe_fold(fe r, uint32_t carry)
{
    while (carry) {
        uint64_t t = (uint64_t)r[0] + carry;
        uint32_t c2;
        r[0] = (uint32_t)t;
        t = (uint64_t)r[1] + (t >> 32); r[1] = (uint32_t)t;
        t = (uint64_t)r[2] + carry + (t >> 32); r[2] = (uint32_t)t;
        t = (uint64_t)r[3] + (t >> 32); r[3] = (uint32_t)t;
        t = (uint64_t)r[4] + (t >> 32); r[4] = (uint32_t)t;
        t = (uint64_t)r[5] + (t >> 32); r[5] = (uint32_t)t;
        c2 = (uint32_t)(t >> 32);
        carry = c2;
    }
    if (fe_cmp(r, P192) >= 0) sub192(r, r, P192);
}

static void fe_add(fe r, const fe a, const fe b)
{
    uint64_t t = 0;
    unsigned i;
    for (i = 0; i < 6; i++) {
        t += (uint64_t)a[i] + b[i];
        r[i] = (uint32_t)t;
        t >>= 32;
    }
    fe_fold(r, (uint32_t)t);
}

static void fe_sub(fe r, const fe a, const fe b)
{
    if (sub192(r, a, b)) {          /* add p back */
        uint64_t t = 0;
        unsigned i;
        for (i = 0; i < 6; i++) {
            t += (uint64_t)r[i] + P192[i];
            r[i] = (uint32_t)t;
            t >>= 32;
        }
    }
}

static void fe_mul(fe r, const fe a, const fe b)
{
    uint32_t t[12];
    uint64_t acc;
    unsigned i, j;
    memset(t, 0, sizeof t);
    for (i = 0; i < 6; i++) {
        uint64_t carry = 0;
        for (j = 0; j < 6; j++) {
            carry += (uint64_t)a[i] * b[j] + t[i + j];
            t[i + j] = (uint32_t)carry;
            carry >>= 32;
        }
        t[i + 6] = (uint32_t)carry;
    }
    COUNT_MUL32(36);
    /* With 64-bit words c0..c5 (c_i = t[2i] + 2^32 t[2i+1]):
     * r = (c2,c1,c0) + (0,c3,c3) + (c4,c4,0) + (c5,c5,c5) */
    acc = 0;
    for (i = 0; i < 2; i++) { acc += (uint64_t)t[i] + t[6 + i] + t[10 + i]; r[i] = (uint32_t)acc; acc >>= 32; }
    for (i = 2; i < 4; i++) { acc += (uint64_t)t[i] + t[4 + i] + t[6 + i] + t[8 + i]; r[i] = (uint32_t)acc; acc >>= 32; }
    for (i = 4; i < 6; i++) { acc += (uint64_t)t[i] + t[4 + i] + t[6 + i]; r[i] = (uint32_t)acc; acc >>= 32; }
    fe_fold(r, (uint32_t)acc);
    frost_ssp_wipe(t, sizeof t);
}

int frost_p192_on_curve(const uint8_t x[24], const uint8_t y[24])
{
    fe X, Y, l, r;
    fe_from_bytes(X, x);
    fe_from_bytes(Y, y);
    if (fe_cmp(X, P192) >= 0 || fe_cmp(Y, P192) >= 0) return 0;
    fe_mul(l, Y, Y);                    /* y^2 */
    fe_mul(r, X, X);
    fe_mul(r, r, X);                    /* x^3 */
    fe_sub(r, r, X);
    fe_sub(r, r, X);
    fe_sub(r, r, X);                    /* x^3 - 3x */
    fe_add(r, r, B192);
    return fe_cmp(l, r) == 0;
}

void frost_p192_check_start(frost_p192_check *c, const uint8_t x[24], const uint8_t y[24])
{
    fe_from_bytes(c->x, x);
    fe_from_bytes(c->y, y);
    c->step = 0;
    c->state = (fe_cmp(c->x, P192) >= 0 || fe_cmp(c->y, P192) >= 0) ? FROST_ECC_FAILED : FROST_ECC_BUSY;
}

int frost_p192_check_run(frost_p192_check *c, uint32_t limit_mul32)
{
    uint32_t spent = 0;
    while (c->state == FROST_ECC_BUSY) {
        if (spent && spent + FROST_ECC_MUL32_PER_FIELD > limit_mul32) break;
        switch (c->step++) {
        case 0: fe_mul(c->l, c->y, c->y); break;          /* y^2 */
        case 1: fe_mul(c->r, c->x, c->x); break;
        default:
            fe_mul(c->r, c->r, c->x);                     /* x^3 - 3x + b */
            fe_sub(c->r, c->r, c->x);
            fe_sub(c->r, c->r, c->x);
            fe_sub(c->r, c->r, c->x);
            fe_add(c->r, c->r, B192);
            c->state = fe_cmp(c->l, c->r) == 0 ? FROST_ECC_DONE : FROST_ECC_FAILED;
            break;
        }
        spent += FROST_ECC_MUL32_PER_FIELD;
    }
    return c->state;
}

int frost_p192_private_ok(const uint8_t d[24])
{
    fe D;
    int ok;
    fe_from_bytes(D, d);
    ok = !fe_is_zero(D) && fe_cmp(D, N192) < 0;
    frost_ssp_wipe(D, sizeof D);
    return ok;
}

/* ---------------------------------------------------------------- k*P as a resumable job
 * The scalar walk (double, then always add the base and keep the sum only when the bit
 * is set) is a small register program run one instruction at a time, so a call can stop
 * after any field multiplication. Jacobian coordinates, a = -3. */
enum { X1, Y1, Z1, X2, Y2, Z2, PX, PY, T0, T1, T2, T3, T4, ZI };
enum { OP_MUL, OP_ADD, OP_SUB, OP_SEL };
typedef struct { uint8_t op, d, a, b; } instr;
static const instr ladder[] = {
    /* R = 2R (dbl-2001-b): 3M + 5S */
    {OP_MUL,T0,Z1,Z1},{OP_MUL,T1,Y1,Y1},{OP_MUL,T2,X1,T1},{OP_SUB,T3,X1,T0},{OP_ADD,T4,X1,T0},
    {OP_MUL,T3,T3,T4},{OP_ADD,T4,T3,T3},{OP_ADD,T3,T3,T4},{OP_ADD,T4,Y1,Z1},{OP_MUL,T4,T4,T4},
    {OP_SUB,T4,T4,T1},{OP_SUB,Z1,T4,T0},{OP_ADD,T2,T2,T2},{OP_ADD,T2,T2,T2},{OP_MUL,T0,T3,T3},
    {OP_SUB,T0,T0,T2},{OP_SUB,X1,T0,T2},{OP_SUB,T2,T2,X1},{OP_MUL,T2,T3,T2},{OP_MUL,T1,T1,T1},
    {OP_ADD,T1,T1,T1},{OP_ADD,T1,T1,T1},{OP_ADD,T1,T1,T1},{OP_SUB,Y1,T2,T1},
    /* T = R + P, P affine: 8M + 3S */
    {OP_MUL,T0,Z1,Z1},{OP_MUL,T1,PX,T0},{OP_MUL,T0,Z1,T0},{OP_MUL,T0,PY,T0},{OP_SUB,T1,T1,X1},
    {OP_SUB,T0,T0,Y1},{OP_MUL,Z2,Z1,T1},{OP_MUL,T2,T1,T1},{OP_MUL,T3,T1,T2},{OP_MUL,T2,X1,T2},
    {OP_MUL,T4,T0,T0},{OP_SUB,T4,T4,T3},{OP_SUB,T4,T4,T2},{OP_SUB,X2,T4,T2},{OP_SUB,T2,T2,X2},
    {OP_MUL,T2,T0,T2},{OP_MUL,T3,Y1,T3},{OP_SUB,Y2,T2,T3},
    /* keep T when the scalar bit is set (no branch on the bit) */
    {OP_SEL,0,0,0}};
#define LADDER_LEN ((uint8_t)(sizeof ladder / sizeof ladder[0]))
enum { PH_LADDER, PH_INVERT, PH_FINISH };

void frost_ecc_clear(frost_ecc_job *j) { frost_ssp_wipe(j, sizeof *j); }

void frost_ecc_start(frost_ecc_job *j, const uint8_t k[24], const uint8_t px[24], const uint8_t py[24])
{
    int top;
    frost_ecc_clear(j);
    j->curve = FROST_ECC_CURVE_P192;
    fe_from_bytes(j->k, k);
    fe_from_bytes(j->reg[PX], px);
    fe_from_bytes(j->reg[PY], py);
    for (top = 191; top > 0 && !(j->k[top >> 5] >> (top & 31) & 1); top--) {}
    memcpy(j->reg[X1], j->reg[PX], sizeof(fe));      /* R = P for the top bit */
    memcpy(j->reg[Y1], j->reg[PY], sizeof(fe));
    j->reg[Z1][0] = 1;
    j->bit = (int16_t)(top - 1);
    j->phase = PH_LADDER;
    j->pc = 0;
    j->state = FROST_ECC_BUSY;
    if (j->bit < 0) { j->phase = PH_INVERT; j->bit = 191; memcpy(j->reg[ZI], j->reg[Z1], sizeof(fe)); }
}

static void select_sum(frost_ecc_job *j)
{
    uint32_t mask = 0u - (j->k[j->bit >> 5] >> (j->bit & 31) & 1u);
    unsigned i, r;
    for (r = 0; r < 3; r++)
        for (i = 0; i < 6; i++)
            j->reg[X1 + r][i] = (j->reg[X1 + r][i] & ~mask) | (j->reg[X2 + r][i] & mask);
}

/* exponent p - 2 = 2^192 - 2^64 - 3: bit i is 0 only for i = 64 and i = 1 */
static int pm2_bit(int i) { return i != 64 && i != 1; }

int frost_ecc_run(frost_ecc_job *j, uint32_t limit_mul32)
{
    uint32_t spent = 0;
    if (j->state != FROST_ECC_BUSY) return j->state;
    for (;;) {
        if (j->phase == PH_LADDER) {
            const instr *in = &ladder[j->pc];
            if (in->op == OP_MUL) {
                if (spent && spent + FROST_ECC_MUL32_PER_FIELD > limit_mul32) return j->state;
                fe_mul(j->reg[in->d], j->reg[in->a], j->reg[in->b]);
                spent += FROST_ECC_MUL32_PER_FIELD;
            } else if (in->op == OP_ADD) fe_add(j->reg[in->d], j->reg[in->a], j->reg[in->b]);
            else if (in->op == OP_SUB) fe_sub(j->reg[in->d], j->reg[in->a], j->reg[in->b]);
            else select_sum(j);
            if (++j->pc == LADDER_LEN) {
                j->pc = 0;
                if (--j->bit < 0) {
                    /* Z^(p-2) by square and multiply, from the top bit (set): acc = Z */
                    j->phase = PH_INVERT;
                    j->bit = 190;
                    memcpy(j->reg[ZI], j->reg[Z1], sizeof(fe));
                }
            }
        } else if (j->phase == PH_INVERT) {
            /* pc 0: square, pc 1: multiply by Z when the exponent bit is set */
            if (spent && spent + FROST_ECC_MUL32_PER_FIELD > limit_mul32) return j->state;
            if (j->pc == 0) {
                fe_mul(j->reg[ZI], j->reg[ZI], j->reg[ZI]);
                spent += FROST_ECC_MUL32_PER_FIELD;
                j->pc = pm2_bit(j->bit) ? 1 : 2;
            } else {
                if (j->pc == 1) {
                    fe_mul(j->reg[ZI], j->reg[ZI], j->reg[Z1]);
                    spent += FROST_ECC_MUL32_PER_FIELD;
                }
                j->pc = 0;
                if (--j->bit < 0) { j->phase = PH_FINISH; j->pc = 0; }
            }
        } else {
            /* x = X / Z^2, y = Y / Z^3: four multiplications */
            if (spent && spent + FROST_ECC_MUL32_PER_FIELD > limit_mul32) return j->state;
            switch (j->pc) {
            case 0:
                if (fe_is_zero(j->reg[Z1])) {         /* the point at infinity: no answer */
                    frost_ecc_clear(j);
                    j->state = FROST_ECC_FAILED;
                    return j->state;
                }
                fe_mul(j->reg[T0], j->reg[ZI], j->reg[ZI]); break;
            case 1: fe_mul(j->reg[X1], j->reg[X1], j->reg[T0]); break;
            case 2: fe_mul(j->reg[T0], j->reg[T0], j->reg[ZI]); break;
            default:
                fe_mul(j->reg[Y1], j->reg[Y1], j->reg[T0]);
                frost_ssp_wipe(j->k, sizeof j->k);
                j->state = FROST_ECC_DONE;
                return j->state;
            }
            spent += FROST_ECC_MUL32_PER_FIELD;
            j->pc++;
        }
    }
}

void frost_ecc_take(frost_ecc_job *j, uint8_t x[24], uint8_t y[24])
{
    if (j->state == FROST_ECC_DONE) {
        if (x) fe_to_bytes(x, j->reg[X1]);
        if (y) fe_to_bytes(y, j->reg[Y1]);
    }
    frost_ecc_clear(j);
}

/* ---------------------------------------------------------------- SAFER+, E1 and E3 (Part H 6)
 * Octet arrays are indexed as the specification indexes them; octet 0 is the first
 * octet LMP sends. */
static uint8_t exp45[256], log45[256];

static void safer_tables(void)
{
    unsigned i, v = 1;
    if (exp45[0]) return;                   /* exp45[0] = 1 once built */
    for (i = 0; i < 256; i++) {
        exp45[i] = (uint8_t)(v & 0xff);     /* 45^128 = 256 = -1 is stored as 0 */
        log45[v & 0xff] = (uint8_t)i;
        v = v * 45u % 257u;
    }
}

/* odd-even pattern of SAFER+: octets 0,3,4,7,8,11,12,15 take XOR (or exp), the others add (or log) */
static int xor_octet(unsigned i) { return ((i + 1) >> 1 & 1) == 0; }

static void safer_key_schedule(const uint8_t key[16], uint8_t sub[17][16])
{
    uint8_t reg[17];
    unsigned p, i;
    memcpy(reg, key, 16);
    reg[16] = 0;
    for (i = 0; i < 16; i++) reg[16] ^= key[i];
    memcpy(sub[0], key, 16);
    for (p = 2; p <= 17; p++) {
        for (i = 0; i < 17; i++) reg[i] = (uint8_t)(reg[i] << 3 | reg[i] >> 5);
        for (i = 0; i < 16; i++) {
            /* bias B_p[i] = 45^(45^(17p+i+1) mod 257) mod 257, octet i 0..15 */
            uint8_t bias = exp45[exp45[(17u * p + i + 1u) & 0xff]];
            sub[p - 1][i] = (uint8_t)(reg[(p - 1u + i) % 17u] + bias);
        }
    }
    frost_ssp_wipe(reg, sizeof reg);
}

static void safer_encrypt(uint8_t sub[17][16], const uint8_t in[16], uint8_t out[16], int prime)
{
    static const uint8_t shuffle[16] = {8, 11, 12, 15, 2, 1, 6, 5, 10, 9, 14, 13, 0, 7, 4, 3};
    uint8_t x[16], t[16];
    unsigned r, i, layer;
    memcpy(x, in, 16);
    for (r = 0; r < 8; r++) {
        if (prime && r == 2)                /* A'r: the input of round 1 joins the input of round 3 */
            for (i = 0; i < 16; i++) x[i] = xor_octet(i) ? (uint8_t)(x[i] ^ in[i]) : (uint8_t)(x[i] + in[i]);
        for (i = 0; i < 16; i++) {
            const uint8_t *k1 = sub[2 * r], *k2 = sub[2 * r + 1];
            if (xor_octet(i)) x[i] = (uint8_t)(exp45[x[i] ^ k1[i]] + k2[i]);
            else x[i] = (uint8_t)(log45[(uint8_t)(x[i] + k1[i])] ^ k2[i]);
        }
        for (layer = 0; layer < 4; layer++) {
            for (i = 0; i < 16; i += 2) {   /* pseudo-Hadamard transform */
                uint8_t a = x[i], b = x[i + 1];
                x[i] = (uint8_t)(2 * a + b);
                x[i + 1] = (uint8_t)(a + b);
            }
            if (layer < 3) {
                for (i = 0; i < 16; i++) t[i] = x[shuffle[i]];
                memcpy(x, t, 16);
            }
        }
    }
    for (i = 0; i < 16; i++)
        out[i] = xor_octet(i) ? (uint8_t)(x[i] ^ sub[16][i]) : (uint8_t)(x[i] + sub[16][i]);
    frost_ssp_wipe(x, sizeof x);
    frost_ssp_wipe(t, sizeof t);
}

/* Hash(K, I1, I2, L) = A'r(K~, E(I2, L) + (Ar(K, I1) xor I1)) */
static void safer_hash(const uint8_t key[16], const uint8_t i1[16], const uint8_t *i2, unsigned l, uint8_t out[16])
{
    static const uint8_t offset[8] = {233, 229, 223, 193, 179, 167, 149, 131};
    uint8_t sub[17][16], kt[16], y[16];
    unsigned i;
    safer_tables();
    safer_key_schedule(key, sub);
    safer_encrypt(sub, i1, y, 0);
    for (i = 0; i < 16; i++) y[i] = (uint8_t)((y[i] ^ i1[i]) + i2[i % l]);
    for (i = 0; i < 16; i++) {
        uint8_t o = offset[i & 7];
        int add = (i < 8) ? !(i & 1) : (i & 1);   /* K~: +,^,+,^.. then ^,+,^,+.. */
        kt[i] = add ? (uint8_t)(key[i] + o) : (uint8_t)(key[i] ^ o);
    }
    safer_key_schedule(kt, sub);
    safer_encrypt(sub, y, out, 1);
    frost_ssp_wipe(sub, sizeof sub);
    frost_ssp_wipe(kt, sizeof kt);
    frost_ssp_wipe(y, sizeof y);
}

void frost_e1(const uint8_t key[16], const uint8_t rand[16], const uint8_t bd_addr[6], uint8_t sres[4], uint8_t aco[12])
{
    uint8_t h[16];
    safer_hash(key, rand, bd_addr, 6, h);
    memcpy(sres, h, 4);
    memcpy(aco, h + 4, 12);
    frost_ssp_wipe(h, sizeof h);
}

void frost_e3(const uint8_t key[16], const uint8_t rand[16], const uint8_t cof[12], uint8_t kc[16])
{
    safer_hash(key, rand, cof, 12, kc);
}

#endif
