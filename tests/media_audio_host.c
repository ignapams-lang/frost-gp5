#define FROST_USB_AUDIO 1
#define FROST_IR_LINK 1
#define FROST_IRL_HOST 1
#define REG(a) 0u
#include "line_host.c"
API void media_render(float l,float r,unsigned frame,unsigned off,unsigned valid,unsigned volume)
{
    int32_t left[64],right[64];unsigned i;FrostIrlState *s=FROST_IRL;
    s->frame_ok=valid;s->rxoff=4;s->usb_direct_off=off;
    frost_irl_host_rx[1+FROST_IRL_W_INFO]=(int32_t)off;
    for(i=0;i<64;++i){left[i]=frost_output_pack(l);right[i]=frost_output_pack(r);
        FROST_MEDIA_PLAY[i]=frame;}
    fw_output_block(left,right,left_buffer+1,right_buffer+1,volume);
}
/* As the platform lays the blocks out (audio.h ABUF, in words): inL 0, inR 128, outL 256, outR 384, two halves of 64. */
API void media_render_dry(float l,float r,int in_a,int in_b,unsigned half)
{
    static uint32_t abuf[512];int32_t left[64],right[64];unsigned i;FROST_IRL->frame_ok=1;FROST_IRL->usb_direct_off=0;
    for(i=0;i<512;++i)abuf[i]=0x5a5a5a5au;
    for(i=0;i<64;++i){left[i]=frost_output_pack(l);right[i]=frost_output_pack(r);FROST_MEDIA_PLAY[i]=0x20002000u;
        abuf[64u*half+i]=(uint32_t)(in_a+(int)i*65536);abuf[128u+64u*half+i]=(uint32_t)in_b;}
    fw_output_block(left,right,abuf+256u+64u*half,abuf+384u+64u*half,65536);
}
API unsigned media_recorded(unsigned i){return FROST_MEDIA_RECORD[i];}
API int media_right(unsigned i){return (int32_t)right_buffer[i+1];}

API void media_dma_sentinel(void){for(unsigned i=0;i<FROST_IRL_BYTES/4u;++i)frost_irl_host_tx[i]=(int32_t)0xdeadbeefu;}
API unsigned media_dma_word(unsigned i){return (uint32_t)frost_irl_host_tx[i];}
