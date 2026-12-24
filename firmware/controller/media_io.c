/* OpenGP5 1.2.0 USB audio and BLE-MIDI backport. Only compiled by --media-platform.
 * The IR IRQ owns the shared audio exchange; no second SPI driver is started. */
#ifdef FROST_USB_AUDIO
#include <stdint.h>
#include "usb_audio.h"
#include "bt/ble.h"
#include "firmware/protocol/slot_wire.h"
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
#ifdef FROST_BLE_LIGHT
    /* 7E 5A 7F: the BLE driver's load beside classic audio (lighten_bluetooth); 7E 5A 7E the same, then the two peaks
     * start again (to measure one test). Reply, 64 bytes: 7E 5A 02 01, classic-audio mode, 0, advertising gap
     * (slots, u16), then u32: longest radio interrupt (us), most packets waiting for the main loop, packets dropped
     * (queue full), tx_drop, port_drop, interval (slots), central's updates, interval requests sent, rx_dup, missed,
     * late, SysEx in, SysEx out. */
    if(n==3 && q[0]==0x7e && q[1]==0x5a && (q[2]==0x7f || q[2]==0x7e) && max>=64){
        extern uint8_t frost_ble_upd_asked;extern uint16_t frost_ble_adv_gap;
        p[0]=0x7e;p[1]=0x5a;p[2]=2;p[3]=1;p[4]=frost_ble_coex;p[5]=0;
        p[6]=(uint8_t)frost_ble_adv_gap;p[7]=(uint8_t)(frost_ble_adv_gap>>8);
        v[0]=frost_ble_worst_us;v[1]=frost_ble_l2q_peak;v[2]=frost_ble_l2q_drop;v[3]=ble.tx_drop;v[4]=ble.port_drop;
        v[5]=ble.interval;v[6]=ble.updates;v[7]=frost_ble_upd_asked;v[8]=ble.rx_dup;v[9]=ble.missed;v[10]=ble.late;
        v[11]=ble.sysex_rx;v[12]=ble.sysex_tx;
        for(i=0;i<13u;++i)frost_wire_put32(p+8+4*i,v[i]);
        for(i=60;i<64u;++i)p[i]=0;
        if(q[2]==0x7e){frost_ble_worst_us=0;frost_ble_l2q_peak=0;}
        return 64;
    }
#endif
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
