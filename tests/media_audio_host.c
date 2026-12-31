/* The recording and playback half of the output, with the audio link's real state at its real addresses (Linux). */
#define _GNU_SOURCE 1
#include <stdint.h>
#include <sys/mman.h>
__asm__(".macro dmb x:vararg\n.endm");
#define FROST_USB_AUDIO 1
#define FROST_IR_LINK 1
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#include "line_host.c"
/* The shared RAM and the registers the link touches; 0 if the computer has something there. */
API int media_map(void)
{
    static const uintptr_t at[]={0x1001E000u,0x4000C000u,0x40020000u,0xE0001000u};static int done;unsigned i;
    for(i=0;!done && i<4u;++i)
        if(mmap((void *)at[i],0x2000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=(void *)at[i])return 0;
    done=1;return 1;
}
API void media_render(float l,float r,unsigned frame,unsigned off,unsigned valid,unsigned volume)
{
    int32_t left[64],right[64];unsigned i;FrostIrlState *s=FROST_IRL;
    s->frame_ok=valid;s->usb_direct_off=off;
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
/* The output as it was until 2026-12-28: recording and playback, then frost_line_render. */
static void two_passes(const int32_t *left,const int32_t *right,uint32_t *record,uint32_t *out_left,uint32_t *out_right,uint32_t requested)
{
    FrostIrlState *s=FROST_IRL;int32_t lmix[GP5_BLOCK],rmix[GP5_BLOCK];unsigned i;float g0=s->usb_direct_gain,target=1.0f;
    if(s->frame_ok && s->usb_direct_off)target=0.0f;
    for(i=0;i<GP5_BLOCK;++i){
        float l=frost_output_unpack(left[i]),r=frost_output_unpack(right[i]),g=g0+(target-g0)*(float)(i+1u)*(1.0f/GP5_BLOCK);
        uint32_t play=s->frame_ok?FROST_MEDIA_PLAY[i]:0u;
        if(!(l>=-16.0f && l<=16.0f && r>=-16.0f && r<=16.0f))
            {frost_output_count(&frost_output_meter.invalid);frost_line_latch(&line_output,FROST_LINE_INVALID); }
        if(line_output.flags)l=r=0.0f;
        record[i]=frost_media_record(l,r);
        l=l*g+frost_media_play(play,0);r=r*g+frost_media_play(play,1);
        if(l>16.0f)l=16.0f;if(l< -16.0f)l=-16.0f;
        if(r>16.0f)r=16.0f;if(r< -16.0f)r=-16.0f;
        lmix[i]=frost_output_pack(l);rmix[i]=frost_output_pack(r);
    }
    s->usb_direct_gain=target;
    if(line_output.flags)for(i=0;i<GP5_BLOCK;++i)record[i]=0;
    frost_line_render(&line_output,&frost_output_meter,lmix,rmix,out_left,out_right,GP5_BLOCK,requested);
}
/* Both on the same random blocks: mono and stereo, quiet to beyond full scale, volume moves, playback, the direct sound
 * off and on, sometimes an invalid sample or level. Returns the first block that differs, or -1; the meters too. */
API int media_same_as_two_passes(unsigned seed,unsigned blocks)
{
    unsigned n,i;uint32_t v=seed,volume=65536;FrostIrlState *s=FROST_IRL;
#define RND() ((v=v*1664525u+1013904223u)>>8)
#define FRAC() ((float)RND()*(1.0f/8388608.0f)-1.0f)
    for(n=0;n<blocks;++n){
        int32_t left[64],right[64];uint32_t rec[64],a[64],b[64];FrostLineOutput line;FrostOutputMeter meter;float direct,k;
        const unsigned kind=RND()%8u;
        if(RND()%200u==0){line_output.flags=0;}
        if(RND()%20u==0)volume=RND()%5u?RND()%65537u:65536u;
        s->frame_ok=RND()%10u!=0;if(RND()%8u==0)s->usb_direct_off=RND()&1u;
        k=kind==0?16.0f:kind<3?1.5f:kind<5?.3f:1e-3f;
        for(i=0;i<64;++i){
            const float l=k*FRAC();left[i]=frost_output_pack(RND()%50u?l:RND()%2u?1.0f:-1.0f);right[i]=RND()%4u && (kind&1u)?frost_output_pack(k*FRAC()):left[i];
            FROST_MEDIA_PLAY[i]=seed&1u && kind!=4u?RND()*2654435761u:0;
        }
        if(RND()%150u==0){i=RND()%64u;right[i]=(int32_t)(i&1u?0x7fc00000u:0xc1800001u);}
        direct=s->usb_direct_gain;line=line_output;meter=frost_output_meter;
        two_passes(left,right,rec,a,b,RND()%300u?volume:65537u);
        {FrostLineOutput l2=line_output;FrostOutputMeter m2=frost_output_meter;float d2=s->usb_direct_gain;
         line_output=line;frost_output_meter=meter;s->usb_direct_gain=direct;
         fw_output_block(left,right,left_buffer+1,right_buffer+1,l2.requested);
         if(memcmp(a,(void *)(left_buffer+1),sizeof a) || memcmp(b,(void *)(right_buffer+1),sizeof b) || d2!=s->usb_direct_gain)return (int)n;
         if(!(l2.flags&FROST_LINE_LEVEL) && memcmp(rec,FROST_MEDIA_RECORD,sizeof rec))return (int)n;
         if(l2.gain!=line_output.gain || (line.flags?!line_output.flags:l2.flags!=line_output.flags))return (int)n;   /* once latched it looks at no more samples */
         if(l2.flags){line_output=l2;frost_output_meter=m2;}   /* a latched block's counts are not compared */
         else if(memcmp(&m2,&frost_output_meter,sizeof m2) || l2.opened!=line_output.opened)return (int)n;}
    }
    return -1;
}
API unsigned media_recorded(unsigned i){return FROST_MEDIA_RECORD[i];}
API int media_right(unsigned i){return (int32_t)right_buffer[i+1];}
/* Both frames of the exchange: one may be on the wire while a block is recorded. */
API void media_dma_sentinel(void){for(unsigned i=0;i<FROST_NAM_BUFFER/4u;++i)frost_nam_tx(0)[i]=frost_nam_tx(1)[i]=0xdeadbeefu;}
API unsigned media_dma_untouched(void)
{for(unsigned i=0;i<FROST_NAM_BUFFER/4u;++i)if(frost_nam_tx(0)[i]!=0xdeadbeefu || frost_nam_tx(1)[i]!=0xdeadbeefu)return 0;return 1;}
