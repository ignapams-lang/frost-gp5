/* Overlay route planning, kept after all existing code/state for stable layout.
 * No planner flash-descriptor reads: immutable descriptors and the type
 * index are cached once at boot. Module order and loader overflow rules match
 * the original descriptor/slot scan exactly. */
FrostOvlPlanCache frost_ovl_plan_cache FROST_RAM_TAIL_APPEND;
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD __attribute__((aligned(8))) void frost_ovl_plan_init(void)
{
    unsigned i;
    for(i=0;i<FROST_EFFECTS;++i){frost_ovl_bytes[i]=0;frost_ovl_plan_cache.index[i]=0;}
    for(i=0;i<FROST_OVL_MODULE_COUNT;++i){
        const volatile FrostOvlModule *src=&frost_ovl_modules[i];
        FrostOvlModule *dst=&frost_ovl_plan_cache.modules[i];
        dst->type=src->type;dst->start=src->start;dst->end=src->end;dst->entry=src->entry;
        frost_ovl_plan_cache.index[dst->type]=(uint8_t)(i+1u);
        frost_ovl_bytes[dst->type]=(uint16_t)(((unsigned)(dst->end-dst->start)+7u)&~7u);
    }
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
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD void frost_ovl_plan_load(const void *chain)
{
    const FrostChain *c=(const FrostChain *)chain;
    uint8_t *pos=(uint8_t *)frost_ovl_pool,*end=pos+FROST_OVL_POOL;
    unsigned i,m,n;uint64_t want=0,rest;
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
     * original packed loader (module order, overflow rule): never stricter. */
    {
        /* Intervals of the wanted modules in the pool (at most one per slot). Each
         * new module goes to the lowest free candidate: offset 0 or a module end. */
        uint64_t used=frost_ovl_plan_cache.placed&want,fresh=0,bits;
        unsigned lo[FROST_SLOTS],hi[FROST_SLOTS],k=0,kept,full=0;
        for(bits=used;bits;bits&=bits-1u){m=frost_ovl_low(bits);lo[k]=frost_ovl_plan_cache.at[m];hi[k]=lo[k]+frost_ovl_span(m);++k;}
        kept=k;
        for(bits=want&~used;bits && !full;bits&=bits-1u){
            unsigned size,best=FROST_OVL_POOL,j,q;
            m=frost_ovl_low(bits);size=frost_ovl_span(m);
            for(q=0;q<=k;++q){
                unsigned at=q<k?hi[q]:0u,clear=1;
                if(at>=best || size>FROST_OVL_POOL-at)continue;
                for(j=0;j<k;++j)if(at<hi[j] && lo[j]<at+size){clear=0;break;}
                if(clear)best=at;
            }
            if(best>=FROST_OVL_POOL || k>=FROST_SLOTS){full=1;break;}
            frost_ovl_plan_cache.at[m]=(uint16_t)best;lo[k]=best;hi[k]=best+size;++k;
            used|=UINT64_C(1)<<m;fresh|=UINT64_C(1)<<m;
        }
        if(full){   /* packed fallback: the original loader, rewrites the pool */
            used=0;fresh=0;pos=(uint8_t *)frost_ovl_pool;
            for(m=0,rest=want;rest;++m,rest>>=1){
                if(!(rest&1u))continue;
                n=(unsigned)(frost_ovl_plan_cache.modules[m].end-frost_ovl_plan_cache.modules[m].start);
                if(n>(unsigned)(end-pos)){++frost_ovl_overflows;continue;}
                frost_ovl_plan_cache.at[m]=(uint16_t)(pos-(uint8_t *)frost_ovl_pool);used|=UINT64_C(1)<<m;fresh|=UINT64_C(1)<<m;
                pos+=(n+7u)&~7u;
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
        frost_ovl_plan_cache.copy_mask=fresh;pos=(uint8_t *)frost_ovl_pool;
        for(m=0,rest=used;rest;++m,rest>>=1){
            const FrostOvlModule *o;uint8_t *at_pos;
            if(!(rest&1u))continue;
            o=&frost_ovl_plan_cache.modules[m];n=(unsigned)(o->end-o->start);at_pos=(uint8_t *)frost_ovl_pool+frost_ovl_plan_cache.at[m];
            if(n && ((fresh>>m)&1u) && frost_ovl_plan_cache.first==FROST_OVL_MODULE_COUNT)frost_ovl_plan_cache.first=m;
            frost_ovl_kernel[o->type]=(FrostOvlKernel)(uintptr_t)(at_pos+((uintptr_t)o->entry-(uintptr_t)o->start));
            if(o->type==FROST_DELUXE)for(i=FROST_TWIN;i<=FROST_5150;++i)frost_ovl_kernel[i]=frost_ovl_kernel[o->type];
            if(o->type==FROST_DELUXE)frost_amphead_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_amphead_block-(uintptr_t)o->start));
            if(o->type==FROST_FCM)frost_fcm_block_kernel=(FrostFcmBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_fcm_block-(uintptr_t)o->start));
            if(o->type==FROST_SL100)frost_sl100_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_sl100_block-(uintptr_t)o->start));
            if(at_pos+((n+7u)&~7u)>pos)pos=at_pos+((n+7u)&~7u);
        }
    }
    frost_ovl_loaded_bytes=(uint32_t)(pos-(uint8_t *)frost_ovl_pool);
    frost_ovl_map_blocks();frost_ovl_copy_start();
    __asm__ volatile("dsb\nisb" ::: "memory");
}
