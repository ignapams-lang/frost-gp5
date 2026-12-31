#include "firmware/protocol/media_audio.h"
/* Called after the finished stereo chain and before the listening master.
 * USB words use staging buffers outside the SPI DMA frames. The next early
 * IR exchange carries this recording block; playback was snapshotted before
 * that exchange began. No in-flight DMA buffer is modified here. */
/* The guitar of the block being output, before INPUT and the effects. The platform (audio.h) keeps the
 * finished input half 0x400 bytes before the output half of the same block and channel, and hands the
 * chain inL/2 - inR/2; that half is not written again until the next block has finished. */
#define FROST_MEDIA_DRY(out_left,out_right,i) \
    (((int32_t)(out_left)[(int)(i)-256]>>1)-((int32_t)(out_right)[(int)(i)-256]>>1))
/* Recording other than the two outputs as they are. REC WET+DRY: the effects in mono on the left, the dry
 * guitar on the right, sample-aligned. BALANCED: the mono signal on both channels (the right output is
 * its negative, and a mono mix of the recording would cancel). A latched line records silence.
 * In the dsp-data flash tail, so no existing function moves (see frost_media_output below). */
void frost_media_record_mode(volatile const uint32_t *out_left,volatile const uint32_t *out_right);
FROST_XCODE_TAIL_APPEND FROST_NOINLINE void frost_media_record_mode(volatile const uint32_t *out_left,volatile const uint32_t *out_right)
{
    unsigned i,mode=frost_global_mode;
    for(i=0;i<GP5_BLOCK;++i){
        /* the two outputs, as just recorded (16 bits each) */
        int32_t word=(int32_t)FROST_MEDIA_RECORD[i],l=(int16_t)word,r=word>>16,d;
        if(line_output.flags){FROST_MEDIA_RECORD[i]=0;continue;}
        if(!(mode&FROST_GLOBAL_BALANCED))l=(l+r)>>1;
        d=mode&FROST_GLOBAL_USB_DRY?FROST_MEDIA_DRY(out_left,out_right,i)>>16:l;
        FROST_MEDIA_RECORD[i]=(int32_t)(((uint32_t)l&0xffffu)|((uint32_t)d<<16));
    }
}
/* 9-slot work (2026-12-02): in LARGE, not dsp-data flash. It runs every block (~8k
 * instructions); from XFLASH its speed depended on where other code landed there: adding
 * overlay code that moved it cost ~7k cycles per block even with an empty chain. */
/* 2026-12-28: one pass. It was a pass for recording and playback, then frost_line_render (line_output.h), which called
 * frost_output_sample in DSP flash for every sample, and twice in stereo. Same outputs, recording and meters. */
/* One finished sample: its peak bits, and the PCM word of frost_output_sample, which is called only at full scale. */
static inline __attribute__((always_inline)) uint32_t frost_media_sample(float y,int32_t *peak)
{
    const int32_t a=frost_output_pack(y)&0x7fffffff;
    if(a>=0x3f7fffff)return (uint32_t)frost_output_sample(&frost_output_meter,y);
    if(a>*peak)*peak=a;
#if defined(__arm__) && defined(GP5_FIRMWARE)
    {int32_t v;__asm__("vcvt.s32.f32 %1, %1, #31\n\tvmov %0, %1" : "=r"(v),"+t"(y));return (uint32_t)v;}
#else
    return (uint32_t)(int32_t)(y*2147483648.0f);
#endif
}
FROST_LARGE_ONLY __attribute__((noinline)) static void frost_media_output(const int32_t *left,const int32_t *right,
                              volatile uint32_t *out_left,volatile uint32_t *out_right,uint32_t requested)
{
    FrostIrlState *s=FROST_IRL;const uint32_t *play=s->frame_ok?FROST_MEDIA_PLAY:0;
    const float g0=s->usb_direct_gain,target=s->frame_ok && s->usb_direct_off?0.0f:1.0f;
    const uint32_t level=requested>65536u?0u:requested;   /* full-scale unity */
    const uint32_t before=frost_output_meter.frames;   /* frost_output_sample counts its own */
    uint32_t volume=line_output.gain,frames=GP5_BLOCK;int32_t peak=frost_output_pack(frost_output_meter.peak);
    float g=g0,gain=(float)volume*(1.0f/65536.0f);unsigned i;
    if(!line_output.flags)for(i=0;i<GP5_BLOCK;++i){
        const int32_t a=left[i],b=right[i];float l,r;
        /* outside +/-16, infinite or not a number */
        if((uint32_t)a<<1>0x83000000u || (uint32_t)b<<1>0x83000000u)
            {frost_output_count(&frost_output_meter.invalid);frost_line_latch(&line_output,FROST_LINE_INVALID);break;}
        l=frost_output_unpack(a);r=frost_output_unpack(b);
        FROST_MEDIA_RECORD[i]=frost_media_record(l,r);
        if(g0!=target)g=g0+(target-g0)*(float)(i+1u)*(1.0f/GP5_BLOCK);
        l*=g;r*=g;
        if(play && play[i]){
            l+=frost_media_play(play[i],0);r+=frost_media_play(play[i],1);
            /* A valid chain plus playback can exceed the chain-only envelope. */
            if(l>16.0f)l=16.0f;if(l< -16.0f)l=-16.0f;
            if(r>16.0f)r=16.0f;if(r< -16.0f)r=-16.0f;
        }
        /* Four Q16 steps a sample: the ~340 ms full-range ramp of frost_line_render. */
        if(volume!=level){
            if(volume<level)volume+=level-volume<4u?level-volume:4u;else volume-=volume-level<4u?volume-level:4u;
            gain=(float)volume*(1.0f/65536.0f);
        }
        {const uint32_t v=frost_media_sample(l*gain,&peak);out_left[i]=v;
         if(l==r)out_right[i]=v;
         else{++frames;out_right[i]=frost_media_sample(r*gain,&peak);}}
    }
    s->usb_direct_gain=target;
    /* Fail the whole recording block closed, just as the line output does. */
    /* >>2 = BALANCED or USB_DRY (the highest flags). */
    if(line_output.flags|(frost_global_mode>>2)){
#if defined(__arm__) && defined(GP5_FIRMWARE)
        /* Through a register: no linker veneer in DSP flash. */
        void (*record)(volatile const uint32_t *,volatile const uint32_t *);
        __asm__("movw %0, #:lower16:frost_media_record_mode\n\tmovt %0, #:upper16:frost_media_record_mode" : "=r"(record));
        record(out_left,out_right);
#else
        frost_media_record_mode(out_left,out_right);
#endif
    }
    line_output.requested=requested;
    if(requested>65536u)frost_line_latch(&line_output,FROST_LINE_LEVEL);
    /* A bad sample cuts the entire block, including any samples preceding it. */
    if(line_output.flags){for(i=0;i<GP5_BLOCK;++i)out_left[i]=out_right[i]=0;return;}
    if(requested)line_output.opened=1;
    line_output.gain=volume;
    {float p=frost_output_unpack(peak);if(p>frost_output_meter.peak)frost_output_meter.peak=p;}
    frost_output_meter.frames=before>UINT32_MAX-frames?UINT32_MAX:before+frames;
#if defined(__arm__) && defined(GP5_FIRMWARE)
    /* 0x3e4 bytes, 0x3e8 before: the next five functions move 4 bytes, later LARGE and dsp-data code not at all (one
     * more nop makes it 0x3ec, which moves everything). Jumped over. */
    __asm__ volatile("b 1f\n\t.rept 15\n\tnop\n\t.endr\n1:");
#endif
}
