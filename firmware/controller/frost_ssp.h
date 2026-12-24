#ifndef FROST_SSP_H
#define FROST_SSP_H
/*
 * Cryptography for BR/EDR Secure Simple Pairing on the pedal's own Bluetooth stack
 * (frost_lmp.h). Written from the public Bluetooth Core Specification (Vol 2 Part H)
 * and the public SHA-256 (FIPS 180-4), HMAC (RFC 2104), SAFER+ and NIST P-192
 * (FIPS 186) definitions.
 *
 * Rules for this file and frost_ssp.c:
 *  - no registers, no heap, no floating point, no recursion;
 *  - nothing here prints or logs a key; secrets are wiped from the work areas when
 *    a job ends;
 *  - every byte array is a number written most significant octet first, as the
 *    specification writes them in its functions and sample data. LMP sends
 *    multi-octet parameters least significant octet first: frost_lmp.c converts.
 *
 * The elliptic-curve work is the only long computation. It runs as a job that the
 * main loop advances with frost_ecc_run(), each call bounded by a limit counted in
 * 32x32-bit multiplications. One field multiplication is FROST_ECC_MUL32_PER_FIELD
 * of them, and a call always does at least one, so the longest call does
 * max(limit, FROST_ECC_MUL32_PER_FIELD) multiplications.
 *
 * P-256 (Secure Connections) is not implemented. The job keeps a curve id so a
 * P-256 job can be added beside P-192 without changing the callers.
 */
#include <stdint.h>

#define FROST_P192_BYTES 24
#define FROST_P192_LIMBS 6
#define FROST_ECC_MUL32_PER_FIELD 36u
#define FROST_ECC_CURVE_P192 1u

/* SHA-256 */
typedef struct {
    uint32_t h[8];
    uint32_t total_lo, total_hi;      /* bytes so far */
    uint8_t buf[64];
    uint8_t fill;
} frost_sha256_ctx;
void frost_sha256_init(frost_sha256_ctx *c);
void frost_sha256_update(frost_sha256_ctx *c, const uint8_t *p, uint32_t n);
void frost_sha256_final(frost_sha256_ctx *c, uint8_t out[32]);
void frost_sha256(const uint8_t *p, uint32_t n, uint8_t out[32]);

/* HMAC-SHA-256 */
typedef struct {
    frost_sha256_ctx inner;
    uint8_t opad_key[64];
} frost_hmac_ctx;
void frost_hmac_init(frost_hmac_ctx *c, const uint8_t *key, uint32_t key_len);
void frost_hmac_update(frost_hmac_ctx *c, const uint8_t *p, uint32_t n);
void frost_hmac_final(frost_hmac_ctx *c, uint8_t out[32]);
void frost_hmac_sha256(const uint8_t *key, uint32_t key_len, const uint8_t *p, uint32_t n, uint8_t out[32]);

/* Secure Simple Pairing functions for P-192 (Vol 2 Part H 7.7). Outputs are the most
 * significant 128 bits of the HMAC. */
void frost_ssp_f1(const uint8_t u[24], const uint8_t v[24], const uint8_t x[16], uint8_t z, uint8_t out[16]);
uint32_t frost_ssp_g(const uint8_t u[24], const uint8_t v[24], const uint8_t x[16], const uint8_t y[16]);
void frost_ssp_f2(const uint8_t w[24], const uint8_t n1[16], const uint8_t n2[16], const uint8_t key_id[4],
                  const uint8_t a1[6], const uint8_t a2[6], uint8_t out[16]);
void frost_ssp_f3(const uint8_t w[24], const uint8_t n1[16], const uint8_t n2[16], const uint8_t r[16],
                  const uint8_t io_cap[3], const uint8_t a1[6], const uint8_t a2[6], uint8_t out[16]);

/* NIST P-192 */
extern const uint8_t frost_p192_gx[24], frost_p192_gy[24];
int frost_p192_on_curve(const uint8_t x[24], const uint8_t y[24]);   /* 1: a valid point, 0: not */
int frost_p192_private_ok(const uint8_t d[24]);                      /* 1: 0 < d < n */

/* The same check spread over several calls, one field multiplication at a time:
 * frost_p192_check_run returns FROST_ECC_BUSY, FROST_ECC_DONE (on the curve) or
 * FROST_ECC_FAILED (not a valid point). */
typedef struct { uint32_t x[FROST_P192_LIMBS], y[FROST_P192_LIMBS], l[FROST_P192_LIMBS], r[FROST_P192_LIMBS]; uint8_t step, state; } frost_p192_check;
void frost_p192_check_start(frost_p192_check *c, const uint8_t x[24], const uint8_t y[24]);
int frost_p192_check_run(frost_p192_check *c, uint32_t limit_mul32);

enum { FROST_ECC_IDLE = 0, FROST_ECC_BUSY = 1, FROST_ECC_DONE = 2, FROST_ECC_FAILED = 3 };
#define FROST_ECC_REGS 14
typedef struct {
    uint32_t reg[FROST_ECC_REGS][FROST_P192_LIMBS];
    uint32_t k[FROST_P192_LIMBS];
    int16_t bit;          /* scalar bit being processed, or exponent bit while inverting */
    uint8_t phase, pc, state, curve;
} frost_ecc_job;
/* Starts k*P. P must be on the curve and 0 < k < n (the caller checks). */
void frost_ecc_start(frost_ecc_job *j, const uint8_t k[24], const uint8_t px[24], const uint8_t py[24]);
/* Advances the job by at most max(limit_mul32, FROST_ECC_MUL32_PER_FIELD) 32-bit
 * multiplications and returns its state. */
int frost_ecc_run(frost_ecc_job *j, uint32_t limit_mul32);
/* Copies the result once the job is DONE and wipes the job. */
void frost_ecc_take(frost_ecc_job *j, uint8_t x[24], uint8_t y[24]);
void frost_ecc_clear(frost_ecc_job *j);

/* SAFER+ based functions for authentication and the encryption key (Vol 2 Part H 6).
 * E1 gives SRES and ACO; E3 gives Kc. Unlike the functions above, these take octet
 * arrays indexed as Part H indexes them (octet 0 first, the least significant octet of
 * a number, which is also the first octet LMP sends). */
void frost_e1(const uint8_t key[16], const uint8_t rand[16], const uint8_t bd_addr[6],
              uint8_t sres[4], uint8_t aco[12]);
void frost_e3(const uint8_t key[16], const uint8_t rand[16], const uint8_t cof[12], uint8_t kc[16]);

/* Clears memory in a way the compiler keeps. */
void frost_ssp_wipe(void *p, uint32_t n);

#if defined(FROST_LMP_HOST)
extern uint32_t frost_ssp_mul32_count;   /* host builds only: 32-bit multiplications done */
#endif
#endif
