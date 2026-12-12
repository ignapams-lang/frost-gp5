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
FROST_LARGE_ONLY __attribute__((noinline)) static void frost_media_output(const int32_t *left,const int32_t *right,
                              volatile uint32_t *out_left,volatile uint32_t *out_right,uint32_t requested)
{
    FrostIrlState *s=FROST_IRL;int32_t lmix[GP5_BLOCK],rmix[GP5_BLOCK];unsigned i;

    float g0=s->usb_direct_gain,target=1.0f;
    if(s->frame_ok && s->usb_direct_off)target=0.0f;
    for(i=0;i<GP5_BLOCK;++i){
        float l=frost_output_unpack(left[i]),r=frost_output_unpack(right[i]);
        uint32_t play=s->frame_ok?FROST_MEDIA_PLAY[i]:0u;
        float g=g0+(target-g0)*(float)(i+1u)*(1.0f/GP5_BLOCK);
        if(!(l>=-16.0f && l<=16.0f && r>=-16.0f && r<=16.0f))
            {frost_output_count(&frost_output_meter.invalid);frost_line_latch(&line_output,FROST_LINE_INVALID); }
        if(line_output.flags)l=r=0.0f;
        FROST_MEDIA_RECORD[i]=(int32_t)frost_media_record(l,r);
        l=l*g+frost_media_play(play,0);r=r*g+frost_media_play(play,1);
        /* A valid chain plus playback can exceed the chain-only envelope. */
        if(l>16.0f)l=16.0f;if(l< -16.0f)l=-16.0f;
        if(r>16.0f)r=16.0f;if(r< -16.0f)r=-16.0f;
        lmix[i]=frost_output_pack(l);rmix[i]=frost_output_pack(r);
    }
    s->usb_direct_gain=target;
    /* Fail the whole recording block closed, just as the line output does. */
    /* >>2 = BALANCED or USB_DRY (the highest flags). Keep this function at 0x3c4 bytes: growing it
     * moves every later LARGE and dsp-data function (effect.c frost_instance_process). */
    if(line_output.flags|(frost_global_mode>>2)){
#if defined(__arm__) && defined(GP5_FIRMWARE)
        /* Through a register: no linker veneer in DSP flash. */
        void (*record)(volatile const uint32_t *,volatile const uint32_t *);
        __asm__("movw %0, #:lower16:frost_media_record_mode\n\tmovt %0, #:upper16:frost_media_record_mode" : "=r"(record));
        record(out_left,out_right);
        __asm__ volatile("nop.w");
#else
        frost_media_record_mode(out_left,out_right);
#endif
    }
    frost_line_render(&line_output,&frost_output_meter,lmix,rmix,out_left,out_right,GP5_BLOCK,requested);
}
