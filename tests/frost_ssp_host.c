/* Host driver for firmware/controller/frost_ssp.c, run by tests/test_frost_ssp.py.
 * Reads one command per line on stdin and prints the answer in hex:
 *   sha MSG | hmac KEY MSG | f1 U V X Z | g U V X Y | f2 W N1 N2 KEYID A1 A2
 *   f3 W N1 N2 R IOCAP A1 A2 | oncurve X Y | priv D | ecc K PX PY LIMIT
 *   e1 KEY RAND ADDR | e3 KEY RAND COF
 * "-" stands for an empty byte string. */
#define FROST_LMP_HOST 1
#include "firmware/controller/frost_ssp.c"
#include <stdio.h>
#include <stdlib.h>

static uint8_t arg[8][512];
static unsigned arg_len[8];

static int unhex(const char *s, uint8_t *out, unsigned max, unsigned *len)
{
    unsigned n = 0;
    if (s[0] == '-' && !s[1]) { *len = 0; return 1; }
    while (s[0] && s[1]) {
        unsigned v;
        if (n == max || sscanf(s, "%2x", &v) != 1) return 0;
        out[n++] = (uint8_t)v;
        s += 2;
    }
    if (*s) return 0;
    *len = n;
    return 1;
}

static void put(const uint8_t *p, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) printf("%02x", p[i]);
}

static int need(unsigned count, const unsigned *sizes)
{
    unsigned i;
    for (i = 0; i < count; i++)
        if (sizes[i] && arg_len[i] != sizes[i]) return 0;
    return 1;
}

int main(void)
{
    char line[4096], cmd[16], word[8][1100];
    while (fgets(line, sizeof line, stdin)) {
        int n = sscanf(line, "%15s %1099s %1099s %1099s %1099s %1099s %1099s %1099s %1099s", cmd,
                       word[0], word[1], word[2], word[3], word[4], word[5], word[6], word[7]);
        int i, ok = 1;
        uint8_t out[32], out2[32];
        if (n < 1) continue;
        for (i = 0; i < n - 1; i++) ok &= unhex(word[i], arg[i], sizeof arg[i], &arg_len[i]);
        if (!ok) { puts("bad"); continue; }
        if (!strcmp(cmd, "sha") && n == 2) {
            frost_sha256(arg[0], arg_len[0], out); put(out, 32);
        } else if (!strcmp(cmd, "hmac") && n == 3) {
            frost_hmac_sha256(arg[0], arg_len[0], arg[1], arg_len[1], out); put(out, 32);
        } else if (!strcmp(cmd, "f1") && n == 5 && need(4, (const unsigned[]){24, 24, 16, 1})) {
            frost_ssp_f1(arg[0], arg[1], arg[2], arg[3][0], out); put(out, 16);
        } else if (!strcmp(cmd, "g") && n == 5 && need(4, (const unsigned[]){24, 24, 16, 16})) {
            printf("%08x", (unsigned)frost_ssp_g(arg[0], arg[1], arg[2], arg[3]));
        } else if (!strcmp(cmd, "f2") && n == 7 && need(6, (const unsigned[]){24, 16, 16, 4, 6, 6})) {
            frost_ssp_f2(arg[0], arg[1], arg[2], arg[3], arg[4], arg[5], out); put(out, 16);
        } else if (!strcmp(cmd, "f3") && n == 8 && need(7, (const unsigned[]){24, 16, 16, 16, 3, 6, 6})) {
            frost_ssp_f3(arg[0], arg[1], arg[2], arg[3], arg[4], arg[5], arg[6], out); put(out, 16);
        } else if (!strcmp(cmd, "oncurve") && n == 3 && need(2, (const unsigned[]){24, 24})) {
            printf("%d", frost_p192_on_curve(arg[0], arg[1]));
        } else if (!strcmp(cmd, "priv") && n == 2 && need(1, (const unsigned[]){24})) {
            printf("%d", frost_p192_private_ok(arg[0]));
        } else if (!strcmp(cmd, "ecc") && n == 5 && need(3, (const unsigned[]){24, 24, 24})) {
            frost_ecc_job job;
            uint32_t limit = (uint32_t)strtoul(word[3], NULL, 16), worst = 0, calls = 0, before, state;
            frost_ecc_start(&job, arg[0], arg[1], arg[2]);
            do {
                before = frost_ssp_mul32_count;
                state = (uint32_t)frost_ecc_run(&job, limit);
                if (frost_ssp_mul32_count - before > worst) worst = frost_ssp_mul32_count - before;
                calls++;
            } while (state == FROST_ECC_BUSY);
            if (state == FROST_ECC_DONE) {
                frost_ecc_take(&job, out, out2); put(out, 24); putchar(' '); put(out2, 24);
            } else printf("fail");
            printf(" %u %u", (unsigned)worst, (unsigned)calls);
        } else if (!strcmp(cmd, "e1") && n == 4 && need(3, (const unsigned[]){16, 16, 6})) {
            frost_e1(arg[0], arg[1], arg[2], out, out2); put(out, 4); putchar(' '); put(out2, 12);
        } else if (!strcmp(cmd, "e3") && n == 4 && need(3, (const unsigned[]){16, 16, 12})) {
            frost_e3(arg[0], arg[1], arg[2], out); put(out, 16);
        } else {
            printf("bad");
        }
        putchar('\n');
        fflush(stdout);
    }
    return 0;
}
