/* BLE register stand-ins: exercise the real bounded stop/resume adapter. */
#include <stdint.h>
enum {BLE_OFF,BLE_ADVERTISING,BLE_CONNECTED};
#define BLE 0u
#define BT 32u
static uint32_t regs[64];
#define R32(a) regs[(a)/4u]
#define BIT_SET(a,mask,v) (R32(a)=(R32(a)&~(mask))|(v))
static struct {unsigned state,disconnects,last_reason,midi_notify,connects,interval;} ble;
static struct {unsigned pending,armed;} ev;
static struct {unsigned rxi;} cn;
static unsigned frost_ble_ready,irq_on,core_calls,adv_calls,schedules,tx_calls;
static unsigned portq_head,portq_n,sxn,in_sx,oxn,ch_n,ch_status;
static uint8_t cccd[2];
static unsigned gp5_irq_global_state(void){return irq_on;}
static void gp5_irq_global(int on){irq_on=(unsigned)on;}
static void clear_entry(void){ev.armed=0;}
static void tx_reset(void){++tx_calls;}
static void core_setup(void){++core_calls;R32(BLE+0x0C)=0x33A;}
static void adv_setup(void){++adv_calls;}
static unsigned slot_now(void){return 42;}
static void adv_schedule(unsigned slot){(void)slot;++schedules;ev.pending=1;}
/* L2CAP stand-in: records what frost_ble_ask_interval sends on the signaling channel. */
static unsigned l2cap_calls,l2cap_cid,l2cap_len;
static uint8_t l2cap_last[16];
static void l2cap_send(unsigned cid,const uint8_t *p,unsigned n)
{unsigned i;++l2cap_calls;l2cap_cid=cid;l2cap_len=n;for(i=0;i<n && i<sizeof l2cap_last;++i)l2cap_last[i]=p[i];}
/* Interrupt levels gp5_bt_coexist sets: lines 18 and 19. */
static unsigned level[32];
static void gp5_irq_priority(unsigned line,unsigned p){level[line]=p;}
/* The main-loop packet queue (ble.c with lighten_bluetooth): a new connection drops what is left in it. */
#define L2Q 16u
static unsigned l2q_head,l2q_n;
#include "firmware/controller/media_bluetooth.inc"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
API void init(unsigned ready,unsigned state,unsigned irq)
{
    unsigned i;for(i=0;i<64;++i)regs[i]=0;
    frost_ble_ready=ready;ble.state=state;irq_on=irq;
    ble.disconnects=ble.last_reason=0;ble.midi_notify=cccd[0]=cccd[1]=1;
    core_calls=adv_calls=schedules=tx_calls=0;
    portq_head=portq_n=sxn=in_sx=ev.armed=ev.pending=1;
    R32(BLE)=1u<<8;R32(BLE+0x0C)=0x33A;R32(BT+0x0C)=0x200;
}
API void enable(int on){gp5_bt_set_enabled(on);}
/* Connection-interval request: a connection (count, and interval in 625 us slots as ble.c keeps it) and one main-loop call at now ms. */
API void conn(unsigned state,unsigned connects,unsigned interval){ble.state=state;ble.connects=connects;ble.interval=interval;}
API void ask(unsigned now){frost_ble_ask_interval(now);}
API void l2cap_reset(void){unsigned i;l2cap_calls=l2cap_cid=l2cap_len=0;for(i=0;i<sizeof l2cap_last;++i)l2cap_last[i]=0;}
API unsigned l2cap(unsigned i)
{return i==0?l2cap_calls:i==1?l2cap_cid:i==2?l2cap_len:i-3u<sizeof l2cap_last?l2cap_last[i-3u]:0u;}
API unsigned asked(void){return frost_ble_upd_asked;}
/* The central's 0x13 answer as ble.c's patched l2cap_rx keeps it: 0x80 accepted, 0x81 rejected. */
API void answer(unsigned r){frost_ble_upd_result=(uint8_t)r;}
API unsigned retried(void){return frost_ble_upd_retry;}
/* Classic audio on/off (gp5_bt_coexist) and what it set: the mode and the advertising gap in slots. */
API void coexist(int on){gp5_bt_coexist(on);}
API unsigned coex(unsigned i){return i==0?frost_ble_coex:i==1?frost_ble_adv_gap:level[16+i];}   /* 2: line 18, 3: line 19 */
API void ready(unsigned r){frost_ble_ready=r;level[18]=level[19]=2;}
/* conn_start's reset: a half-filled reply, SysEx and channel message from the last connection, then the call. */
API void stale(void){oxn=7;sxn=2;in_sx=1;ch_n=1;ch_status=0xB0;portq_n=3;cccd[0]=1;ble.midi_notify=1;l2q_head=5;l2q_n=2;}
API void fresh(void){frost_ble_conn_fresh();}
API unsigned parser(unsigned i){unsigned v[]={oxn,sxn,in_sx,ch_n,ch_status,portq_n,cccd[0],ble.midi_notify,l2q_head|l2q_n};return i<9u?v[i]:0;}
API unsigned get(unsigned i)
{
    unsigned v[]={ble.state,ble.disconnects,ble.last_reason,irq_on,core_calls,adv_calls,schedules,tx_calls,
        portq_head|portq_n|sxn|in_sx|cccd[0]|cccd[1]|ble.midi_notify,ev.pending,ev.armed,
        R32(BLE),R32(BLE+0x0C),R32(BT+0x0C)};
    return i<sizeof(v)/sizeof(v[0])?v[i]:0;
}
