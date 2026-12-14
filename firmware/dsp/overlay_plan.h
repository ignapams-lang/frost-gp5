/* Overlay route planning, kept after all existing code/state for stable layout.
 * No planner flash-descriptor reads: immutable descriptors and the type
 * index are cached once at boot. Module order and loader overflow rules match
 * the original descriptor/slot scan exactly. */
FrostOvlPlanCache frost_ovl_plan_cache FROST_RAM_TAIL_APPEND;
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD __attribute__((aligned(8))) void frost_ovl_plan_init(void)
{
    unsigned i;
    for(i=0;i<FROST_EFFECTS;++i){frost_ovl_units[i]=0;frost_ovl_plan_cache.index[i]=0;}
    for(i=0;i<FROST_OVL_MODULE_COUNT;++i){
        const volatile FrostOvlModule *src=&frost_ovl_modules[i];
        FrostOvlModule *dst=&frost_ovl_plan_cache.modules[i];
        dst->type=src->type;dst->start=src->start;dst->end=src->end;dst->entry=src->entry;
        frost_ovl_plan_cache.index[dst->type]=(uint8_t)(i+1u);
        frost_ovl_units[dst->type]=(uint16_t)(((((unsigned)(dst->end-dst->start)+7u)>>3)<<6)|(i+1u));
    }
    /* the amp heads share DELUXE's module (frost_ovl_type) */
    for(i=FROST_TWIN;i<=FROST_5150;++i)frost_ovl_units[i]=frost_ovl_units[FROST_DELUXE];
    /* and BASSAMP, SUBOCT, BASSWAH share BASS's (frost_ovl_type) */
    for(i=FROST_BASSAMP;i<=FROST_BASSWAH;++i)frost_ovl_units[i]=frost_ovl_units[FROST_BASS];
    frost_ovl_plan_cache.first=FROST_OVL_MODULE_COUNT;
#if defined(FROST_LOAD_ADMIT) && defined(__arm__) && defined(GP5_FIRMWARE)
    /* Retain the original flash tables and their addresses. */
    for(i=0;i<FROST_EFFECTS;++i)frost_load_cost_ram[i]=((const volatile uint32_t *)frost_load_cost)[i];
    for(i=0;i<4u;++i)frost_load_rv6_ram[i]=((const volatile uint32_t *)frost_load_rv6_mode)[i];
    for(i=0;i<2u;++i)frost_load_fcm_ram[i]=((const volatile uint32_t *)frost_load_fcm_quality)[i];
    for(i=0;i<2u;++i)frost_load_shimmer_ram[i]=((const volatile uint32_t *)frost_load_shimmer_quality)[i];
    for(i=0;i<2u;++i)frost_load_reverb_ram[i]=((const volatile uint32_t *)frost_load_reverb_quality)[i];
    for(i=0;i<2u;++i)frost_load_reverse_ram[i]=((const volatile uint32_t *)frost_load_reverse_quality)[i];
    for(i=0;i<2u;++i)frost_load_tape_ram[i]=((const volatile uint32_t *)frost_load_tape_quality)[i];
    for(i=0;i<2u;++i)frost_load_verbity2_ram[i]=((const volatile uint32_t *)frost_load_verbity2_quality)[i];
    for(i=0;i<2u;++i)frost_load_lofi_ram[i]=((const volatile uint32_t *)frost_load_lofi_quality)[i];
    for(i=0;i<2u;++i)frost_load_clearcoat_ram[i]=((const volatile uint32_t *)frost_load_clearcoat_quality)[i];
    for(i=0;i<2u;++i)frost_load_dualecho_ram[i]=((const volatile uint32_t *)frost_load_dualecho_quality)[i];
#endif
    frost_ovl_loaded_inv=0;
}
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD void frost_ovl_plan_copy_start(void)
{
    FrostOvlCopy *c=&frost_ovl_copy;
    /* The planner already found the first module the copy writes. A zero
     * budget probe therefore need not walk preceding descriptors. Empty
     * copies start at MODULE_COUNT and complete at once. */
    c->active=1;c->module=frost_ovl_plan_cache.first;c->offset=0;c->pos=(uint8_t *)frost_ovl_pool;
    if(!frost_ovl_defer)(void)frost_ovl_copy_step(UINT32_MAX);
}
/* Lowest bit of a nonzero 64-bit set; 32-bit ctz stays inline (no libgcc call, no veneer). */
static inline __attribute__((always_inline)) unsigned frost_ovl_low(uint64_t v)
{uint32_t lo=(uint32_t)v;return lo?(unsigned)__builtin_ctz(lo):32u+(unsigned)__builtin_ctz((uint32_t)(v>>32));}
static inline __attribute__((always_inline)) unsigned frost_ovl_span(unsigned m)
{const FrostOvlModule *o=&frost_ovl_plan_cache.modules[m];return ((unsigned)(o->end-o->start)+7u)&~7u;}
/* Which of n modules go to the second pool so that each pool holds its share (bit i = module i); 0 when the first
 * holds them all, ~0 when no split works. Exact: it walks the subsets in Gray order (at most 511, RAM data only),
 * and only for chains over the first pool. web/dsp_cost.js answers the same question. */
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD static unsigned frost_ovl_split(const uint16_t *size,unsigned n)
{
    unsigned i,total=0,sum=0;
    for(i=0;i<n;++i)total+=size[i];
    if(total<=FROST_OVL_POOL)return 0;
    if(total<=FROST_OVL_POOL+FROST_OVL_POOL2)for(i=1;i<(1u<<n);++i){
        unsigned g=i^(i>>1),bit=(unsigned)__builtin_ctz(i);
        if((g>>bit)&1u)sum+=size[bit];else sum-=size[bit];
        if(sum<=FROST_OVL_POOL2 && total-sum<=FROST_OVL_POOL)return g;
    }
    return ~0u;
}
/* Called from assembly (frost_ovl_fits_cached), which counts on it using no float register. */
__attribute__((used)) FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD int frost_ovl_fits_split(const unsigned *types)
{
    unsigned i,n=0;uint64_t seen=0;uint16_t size[FROST_SLOTS];
    for(i=0;i<FROST_SLOTS;++i){
        unsigned t=types[i],v=t<FROST_EFFECTS?frost_ovl_units[t]:0u,m=v&63u;
        if(!m || ((seen>>(m-1u))&1u))continue;
        seen|=UINT64_C(1)<<(m-1u);size[n++]=(uint16_t)((v>>6)<<3);
    }
    return frost_ovl_split(size,n)!=~0u;
}
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD void frost_ovl_plan_load(const void *chain)
{
    const FrostChain *c=(const FrostChain *)chain;
    unsigned i,m,top=0;uint64_t want=0,rest;
    for(i=0;i<FROST_SLOTS;++i){
        unsigned t=frost_ovl_type(c->slots[i].type),index;
        if(t<FROST_EFFECTS && (index=frost_ovl_plan_cache.index[t])!=0u)
            want|=UINT64_C(1)<<(index-1u);
    }
    if(~frost_ovl_loaded_inv==want)return;
    frost_ovl_loaded_inv=~want;
    for(i=0;i<FROST_EFFECTS;++i)frost_ovl_kernel[i]=0;
    frost_fcm_block_kernel=0;frost_amphead_block_kernel=0;frost_sl100_block_kernel=0;
    frost_ovl_plan_cache.first=FROST_OVL_MODULE_COUNT;
    /* Keep: wanted modules already intact in the pool stay where they are; each new
     * one goes into the first free gap. Modules no longer wanted stay usable until a
     * new module overlaps them. If any new module finds no gap, fall back to the
     * packed loader (module order, split over the two pools as admission found). */
    {
        /* Intervals of the wanted modules in the pool (at most one per slot). Each
         * new module goes to the lowest free candidate: a pool's start or a module end. */
        uint64_t used=frost_ovl_plan_cache.placed&want,fresh=0,bits;
        unsigned lo[FROST_SLOTS],hi[FROST_SLOTS],k=0,kept,full=0;
        for(bits=used;bits;bits&=bits-1u){m=frost_ovl_low(bits);lo[k]=frost_ovl_plan_cache.at[m];hi[k]=lo[k]+frost_ovl_span(m);++k;}
        kept=k;
        for(bits=want&~used;bits && !full;bits&=bits-1u){
            unsigned size,best=FROST_OVL_POOL+FROST_OVL_POOL2,j,q;
            m=frost_ovl_low(bits);size=frost_ovl_span(m);
            for(q=0;q<=k+1u;++q){
                unsigned at=q<k?hi[q]:q==k?0u:FROST_OVL_POOL,clear=1;
                if(at>=best || size>(at<FROST_OVL_POOL?FROST_OVL_POOL:FROST_OVL_POOL+FROST_OVL_POOL2)-at)continue;
                for(j=0;j<k;++j)if(at<hi[j] && lo[j]<at+size){clear=0;break;}
                if(clear)best=at;
            }
            if(best>=FROST_OVL_POOL+FROST_OVL_POOL2 || k>=FROST_SLOTS){full=1;break;}
            frost_ovl_plan_cache.at[m]=(uint16_t)best;lo[k]=best;hi[k]=best+size;++k;
            used|=UINT64_C(1)<<m;fresh|=UINT64_C(1)<<m;
        }
        if(full){   /* packed fallback: rewrites the pools */
            uint16_t size[FROST_SLOTS];unsigned n=0,second,next[2]={0u,FROST_OVL_POOL};
            for(bits=want;bits;bits&=bits-1u)size[n++]=(uint16_t)frost_ovl_span(frost_ovl_low(bits));   /* at most one per slot */
            second=frost_ovl_split(size,n);
            used=0;fresh=0;
            for(n=0,bits=want;bits;bits&=bits-1u,++n){
                /* no split (a chain admission refuses): the first pool, then the second, and what is left overflows */
                unsigned p=second!=~0u?(second>>n)&1u:size[n]>FROST_OVL_POOL-next[0]?1u:0u;
                m=frost_ovl_low(bits);
                if(size[n]>(p?FROST_OVL_POOL+FROST_OVL_POOL2:FROST_OVL_POOL)-next[p]){++frost_ovl_overflows;continue;}
                frost_ovl_plan_cache.at[m]=(uint16_t)next[p];used|=UINT64_C(1)<<m;fresh|=UINT64_C(1)<<m;
                next[p]+=size[n];
            }
            frost_ovl_plan_cache.placed=used;
        }else{   /* modules no longer wanted stay usable unless a new one overlaps them */
            uint64_t stale=frost_ovl_plan_cache.placed&~want;
            for(bits=stale;bits;bits&=bits-1u){
                unsigned b,e,j;m=frost_ovl_low(bits);b=frost_ovl_plan_cache.at[m];e=b+frost_ovl_span(m);
                for(j=kept;j<k;++j)if(b<hi[j] && lo[j]<e){stale&=~(UINT64_C(1)<<m);break;}
            }
            frost_ovl_plan_cache.placed=used|stale;
        }
        frost_ovl_plan_cache.copy_mask=fresh;
        for(m=0,rest=used;rest;++m,rest>>=1){
            const FrostOvlModule *o;uint8_t *at_pos;unsigned n;
            if(!(rest&1u))continue;
            o=&frost_ovl_plan_cache.modules[m];n=(unsigned)(o->end-o->start);at_pos=frost_ovl_at(frost_ovl_plan_cache.at[m]);
            if(n && ((fresh>>m)&1u) && frost_ovl_plan_cache.first==FROST_OVL_MODULE_COUNT)frost_ovl_plan_cache.first=m;
            frost_ovl_kernel[o->type]=(FrostOvlKernel)(uintptr_t)(at_pos+((uintptr_t)o->entry-(uintptr_t)o->start));
            if(o->type==FROST_DELUXE)for(i=FROST_TWIN;i<=FROST_5150;++i)frost_ovl_kernel[i]=frost_ovl_kernel[o->type];
            if(o->type==FROST_DELUXE)frost_amphead_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_amphead_block-(uintptr_t)o->start));
            if(o->type==FROST_BASS){   /* the bass family: one module, an entry per type */
                frost_ovl_kernel[FROST_BASSAMP]=(FrostOvlKernel)(uintptr_t)(at_pos+((uintptr_t)frost_bassamp_sample-(uintptr_t)o->start));
                frost_ovl_kernel[FROST_SUBOCT]=(FrostOvlKernel)(uintptr_t)(at_pos+((uintptr_t)frost_suboct_sample-(uintptr_t)o->start));
                frost_ovl_kernel[FROST_BASSWAH]=(FrostOvlKernel)(uintptr_t)(at_pos+((uintptr_t)frost_basswah_sample-(uintptr_t)o->start));
            }
            if(o->type==FROST_FCM)frost_fcm_block_kernel=(FrostFcmBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_fcm_block-(uintptr_t)o->start));
            if(o->type==FROST_SL100)frost_sl100_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_sl100_block-(uintptr_t)o->start));
            n=frost_ovl_plan_cache.at[m]+((n+7u)&~7u);if(n>top)top=n;
        }
    }
    frost_ovl_loaded_bytes=top;
    frost_ovl_map_blocks();frost_ovl_copy_start();
    __asm__ volatile("dsb\nisb" ::: "memory");
}
