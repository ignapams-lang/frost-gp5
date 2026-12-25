/* OpenGP5 1.2.0 USB audio and BLE-MIDI backport. Only compiled by --media-platform.
 * The IR IRQ owns the shared audio exchange; no second SPI driver is started. */
#ifdef FROST_USB_AUDIO
#include <stdint.h>
#include "usb_audio.h"
#include "bt/ble.h"
#include "firmware/protocol/slot_wire.h"
#ifdef FROST_BLE_BESIDE
#include "frost_bt_share.h"
#include "frost_btc.h"
#endif
volatile uint8_t dsp_ctl_direct_off;
/* BLE timing compensation uses the actual Frost link-handler interval. */
volatile uint32_t gp5_link_t_in,gp5_link_t_out;
unsigned fw_media_host(const uint8_t *q,unsigned n,uint8_t *p,unsigned max)
{
    unsigned i;uint32_t v[13];
    /* 7E 5A [trim]: Bluetooth diagnostics, over USB or BLE (the reply goes to the port that asked).
     * With a trim byte (0x05..0x1D) the crystal trim is set live first (RAM only; a power cycle
     * restores the boot choice). Reply, 64 bytes: 7E 5A 01 version(1), trim now, trim at boot,
     * source (1 factory, 0 default 0x18), factory byte, factory mark (1 = "MVBT" found), state,
     * last end reason, interval request (bit 7 answered, bit 0 rejected, bit 6 the central updated, bit 5 the 15 ms retry went out), then u32: events, missed, late, errors, rx_ok, rx_err, connects,
     * disconnects, interval (slots), tx_ok, tx_drop, port_drop, stalls. */
    if((n==2 || n==3) && q[0]==0x7e && q[1]==0x5a && max>=64){
        extern unsigned frost_bt_trim,frost_bt_trim_boot,frost_bt_trim_src,frost_bt_trim_raw;
        volatile uint32_t *reg=(volatile uint32_t *)0x40021070u;
        if(n==3){
            if(q[2]<0x05u || q[2]>0x1du)return 0;
            frost_bt_trim=q[2];*reg=(*reg&~0x3ffu)|q[2]|((uint32_t)q[2]<<5);
        }
        p[0]=0x7e;p[1]=0x5a;p[2]=1;p[3]=1;p[4]=(uint8_t)(*reg&31u);p[5]=(uint8_t)frost_bt_trim_boot;
        p[6]=(uint8_t)frost_bt_trim_src;p[7]=(uint8_t)frost_bt_trim_raw;p[8]=(uint8_t)!(frost_bt_trim_raw>>8);
        p[9]=(uint8_t)ble.state;p[10]=ble.last_reason;
        {extern uint8_t frost_ble_upd_result,frost_ble_upd_retry;p[11]=(uint8_t)(frost_ble_upd_result|(ble.updates?0x40u:0u)|(frost_ble_upd_retry?0x20u:0u));}
        v[0]=ble.events;v[1]=ble.missed;v[2]=ble.late;v[3]=ble.errors;v[4]=ble.rx_ok;v[5]=ble.rx_err;
        v[6]=ble.connects;v[7]=ble.disconnects;v[8]=ble.interval;v[9]=ble.tx_ok;v[10]=ble.tx_drop;
        v[11]=ble.port_drop;v[12]=ble.stalls;
        for(i=0;i<13u;++i)frost_wire_put32(p+12+4*i,v[i]);
        return 64;
    }
#ifdef FROST_BLE_BESIDE
    if(n==3 && q[0]==0x7e && q[1]==0x5b && q[2]==0x10 && max>=32){   /* 7E 5B 10: BLE beside the own link, the window table's counters */
        const uint32_t *w=(const uint32_t *)&frost_bt_share_count;
        p[0]=0x7e;p[1]=0x5b;p[2]=0x10;p[3]=(uint8_t)ble.state;
        for(i=0;i<7u;++i)frost_wire_put32(p+4+4*i,w[i]);
        if(max<72)return 32;
        frost_wire_put32(p+32,frost_btc_quiet.times);frost_wire_put32(p+36,frost_btc_quiet.stuck|frost_btc_quiet.missed<<8);   /* stuck: at most 5 */
        for(i=0;i<16u;++i){p[40+i]=frost_btc_quiet.table[i];p[56+i]=(uint8_t)frost_btc_quiet.age[i];}
        return 72;
    }
    if(n==4 && q[0]==0x7e && q[1]==0x5b && q[2]==0x11 && q[3]<3u && max>=68){   /* 7E 5B 11 k: 16 words of bt_cht (ble.c: hop and map, then hits | misses << 16 of each unmapped channel); the last two of k = 2: how far from its place each packet came, us: the sum and how many */
        extern volatile uint32_t bt_cht[48];
        p[0]=0x7e;p[1]=0x5b;p[2]=0x11;p[3]=q[3];
        for(i=0;i<16u;++i)frost_wire_put32(p+4+4*i,bt_cht[16u*q[3]+i]);
        if(q[3]==2u){frost_wire_put32(p+60,(uint32_t)ble.delta_sum);frost_wire_put32(p+64,ble.delta_n);}
        return 68;
    }
#endif
#ifdef FROST_BT_OWN
    if(n==14 && q[0]==0x7e && q[1]==0x5b && q[2]==0x0f && max>=4){   /* 7E 5B 0F + 11 bytes: frost_btc_try_set */
        extern int frost_btc_try_set(const uint8_t *);
        p[0]=0x7e;p[1]=0x5b;p[2]=0x0f;p[3]=(uint8_t)frost_btc_try_set(q+3);return 4;}
    if(n==8 && q[0]==0x7e && q[1]==0x5b && q[2]==0x0c && max>=8){    /* 7E 5B 0C what + 4 bytes: frost_btc_tune; gives what it was */
        extern int frost_btc_tune(unsigned,uint32_t,uint32_t *);uint32_t was=0;unsigned i;
        p[0]=0x7e;p[1]=0x5b;p[2]=0x0c;p[3]=(uint8_t)frost_btc_tune(q[3],q[4]|(uint32_t)q[5]<<8|(uint32_t)q[6]<<16|(uint32_t)q[7]<<24,&was);
        for(i=0;i<4u;i++)p[4u+i]=(uint8_t)(was>>8u*i);
        return 8;}
    /* 7E 5B 0E k: Frost's own classic link (frost_btc.c; a --bt-own test image only). k 0 to 15: the counters,
     * the link's memory and its events (never a key);
     * 0x10: start (Bluetooth MIDI goes off until the pedal is switched off); 0x11: stop; 0x12: accept a new pairing for two minutes;
     * 0x21, 0x23, 0x25: packets of up to 1, 3 or 5 slots from the next start on. */
    if(n==4 && q[0]==0x7e && q[1]==0x5b && q[2]==0x0e && (q[3]<0x10 || (q[3]>=0x10 && q[3]<0x13) || q[3]==0x21 || q[3]==0x23 || q[3]==0x25)){
        extern void frost_btc_request(int);extern unsigned frost_btc_report(uint8_t *,unsigned,unsigned);
        extern void frost_btc_pair(int);
        extern uint8_t frost_btc_slots;
        if(q[3]>0x20)frost_btc_slots=q[3]&7u;else if(q[3]==0x12)frost_btc_pair(1);else if(q[3]>=0x10)frost_btc_request(q[3]==0x10);
        return frost_btc_report(p,max,q[3]<0x10?q[3]:0u);
    }
#endif
    /* 7E 21 [direct 0/1]; upstream 7E 19 is Frost's live-slot query already. */
    if(n<2 || n>3 || q[0]!=0x7e || q[1]!=0x21 || max<32)return 0;
    if(n==3){if(q[2]>1)return 0;gp5_usb_audio_set_direct(q[2]);}
    p[0]=0x7e;p[1]=0x21;p[2]=1;p[3]=(uint8_t)gp5_usb_audio_direct();
    p[4]=(uint8_t)usb_audio_get_interface(USB_AUDIO_IF_PLAY);
    p[5]=(uint8_t)usb_audio_get_interface(USB_AUDIO_IF_REC);
    p[6]=(uint8_t)ble.state;p[7]=0;
    v[0]=usb_audio_p_under;v[1]=usb_audio_p_over;v[2]=usb_audio_r_over;
    v[3]=(uint32_t)usb_audio_ppm;v[4]=ble.midi_rx;v[5]=ble.port_drop;
    for(i=0;i<6;++i)frost_wire_put32(p+8+4*i,v[i]);
    return 32;
}
#endif
