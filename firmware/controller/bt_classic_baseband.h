/* Bluetooth Classic spike, milestone A (the phone finds "Frost" in a Bluetooth search): the packet contents that
 * the Core specification fixes, independent of the radio's registers.
 *
 * - The access code's sync word from a LAP (Core v5.0, Vol 2, Part B, 6.3.3), e.g. the GIAC 0x9E8B33 that every
 *   phone's inquiry uses. Native order: bit 0 goes on air first. The specification's sample data writes the same
 *   words MSB first (air order reversed); tests/test_bt_classic_baseband.py checks all three of its samples.
 * - The FHS payload the pedal sends back to an inquiry (6.5.1.4), and the extended inquiry response (EIR, Vol 3,
 *   Part C, 8) that carries the name, so the phone can list "Frost" without connecting.
 *
 * Portable C, no registers: tests/test_bt_classic_baseband.py runs it on the host. Not included by any image yet. */
#ifndef FROST_BT_CLASSIC_BASEBAND_H
#define FROST_BT_CLASSIC_BASEBAND_H
#include <stdint.h>
#include <string.h>

#define FROST_BTC_GIAC_LAP        0x9E8B33u
#define FROST_BTC_ISCAN_INTERVAL  0x0800u    /* slots (1.28 s): the default inquiry scan interval */
#define FROST_BTC_ISCAN_WINDOW    0x0012u    /* slots (11.25 ms): the default window */
#define FROST_BTC_PSCAN_INTERVAL  0x0800u    /* page scan R1 */
#define FROST_BTC_PSCAN_WINDOW    0x0012u
#define FROST_BTC_FHS_BYTES       18u        /* 144 bits; the hardware adds the 16-bit CRC */
#define FROST_BTC_EIR_MAX         240u       /* DM5 payload */

/* The 64-bit sync word for a LAP, native order (bit 0 first on air). Bits 0..33 are the parity bits that the FHS
 * carries, bits 34..57 the LAP, bits 58..63 the Barker sequence (all whitened by the PN sequence). */
static uint64_t frost_btc_sync_word(uint32_t lap)
{
    const uint64_t pn=0x83848D96BBCC54FCull;              /* p63..p0 */
    const uint64_t g=0x585713DA9ull;                      /* g(D) = octal 260534236651, degree 34 */
    uint64_t x,r;int i;
    lap&=0xFFFFFFu;
    /* Barker: 001101 after a0..a23 when a23 is 0, else 110010 (a24 first): written LSB first */
    x=(uint64_t)lap|((uint64_t)((lap>>23)&1u?0x13u:0x2Cu)<<24);
    x^=pn>>34;                                             /* whiten the 30 information bits */
    r=x<<34;
    for(i=63;i>=34;--i)if((r>>i)&1u)r^=g<<(i-34);          /* parity = x * D^34 mod g(D) */
    return ((x<<34)|(r&0x3FFFFFFFFull))^pn;
}
static uint64_t frost_btc_parity34(uint32_t lap){return frost_btc_sync_word(lap)&0x3FFFFFFFFull;}

/* Put n bits of v at bit position *at of p (LSB first, the order they go on air). */
static void frost_btc_bits(uint8_t *p,unsigned *at,uint64_t v,unsigned n)
{
    unsigned i;
    for(i=0;i<n;++i,++*at){
        if((v>>i)&1u)p[*at>>3]|=(uint8_t)(1u<<(*at&7u));
        else p[*at>>3]&=(uint8_t)~(1u<<(*at&7u));
    }
}
/* FHS payload: the pedal's address (LAP, UAP, NAP), Class of Device, clock bits 27..2 at the time it is sent,
 * EIR follows (1), scan repetition (0 = R0, 1 = R1). */
static void frost_btc_fhs(uint8_t out[FROST_BTC_FHS_BYTES],const uint8_t bdaddr[6],uint32_t cod,unsigned lt_addr,
                          uint32_t clk27_2,unsigned eir,unsigned sr)
{
    /* bdaddr[0] is the least significant byte: LAP = bytes 0..2, UAP = byte 3, NAP = bytes 4..5 */
    uint32_t lap=(uint32_t)bdaddr[0]|((uint32_t)bdaddr[1]<<8)|((uint32_t)bdaddr[2]<<16);
    unsigned at=0;
    memset(out,0,FROST_BTC_FHS_BYTES);
    frost_btc_bits(out,&at,frost_btc_parity34(lap),34);
    frost_btc_bits(out,&at,lap,24);
    frost_btc_bits(out,&at,eir?1u:0u,1);
    frost_btc_bits(out,&at,0,1);                           /* undefined */
    frost_btc_bits(out,&at,sr&3u,2);
    frost_btc_bits(out,&at,2,2);                           /* reserved: 10 */
    frost_btc_bits(out,&at,bdaddr[3],8);
    frost_btc_bits(out,&at,(uint32_t)bdaddr[4]|((uint32_t)bdaddr[5]<<8),16);
    frost_btc_bits(out,&at,cod&0xFFFFFFu,24);
    frost_btc_bits(out,&at,lt_addr&7u,3);
    frost_btc_bits(out,&at,clk27_2&0x3FFFFFFu,26);
    frost_btc_bits(out,&at,0,3);                           /* page scan mode: mandatory */
}
/* EIR: the complete local name and the 16-bit service list (Audio Sink), zero padded. Returns the bytes used. */
static __attribute__((unused)) unsigned frost_btc_eir(uint8_t *out,unsigned size,const char *name)
{
    unsigned n=(unsigned)strlen(name),at=0;
    if(size>FROST_BTC_EIR_MAX)size=FROST_BTC_EIR_MAX;
    memset(out,0,size);
    if(n+2u+4u>size)return 0;
    out[at++]=(uint8_t)(n+1u);out[at++]=0x09;              /* Complete Local Name */
    memcpy(out+at,name,n);at+=n;
    out[at++]=3;out[at++]=0x03;out[at++]=0x0B;out[at++]=0x11;   /* Complete List of 16-bit UUIDs: 0x110B */
    return at;
}
#endif
