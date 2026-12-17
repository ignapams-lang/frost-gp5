/* Overlay route planning, kept after all existing code/state for stable layout.
 * No planner flash-descriptor reads: immutable descriptors and the type
 * index are cached once at boot. Module order and loader overflow rules match
 * the original descriptor/slot scan exactly. */
FrostOvlPlanCache frost_ovl_plan_cache FROST_RAM_TAIL_APPEND;
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD __attribute__((aligned(8))) void frost_ovl_plan_init(void)
{
    unsigned i;
    for(i=0;i<FROST_EFFECTS;++i)frost_ovl_plan_cache.index[i]=0;
    for(i=0;i<FROST_OVL_MODULE_COUNT;++i){
        const volatile FrostOvlModule *src=&frost_ovl_modules[i];
        FrostOvlRow *dst=&frost_ovl_plan_cache.modules[i];
        uintptr_t start=(uintptr_t)src->start;
        dst->type=(uint8_t)src->type;dst->start8=(uint16_t)(start>>3);dst->size=(uint16_t)(((uintptr_t)src->end-start+7u)&~7u);
        dst->entry=(uint16_t)((uintptr_t)src->entry-start);
        frost_ovl_plan_cache.index[dst->type]=(uint8_t)(i+1u);
    }
    /* the clean amp heads share DELUXE's module, the lead ones JCM800's (frost_ovl_type) */
    for(i=FROST_TWIN;i<=FROST_JC120;++i)frost_ovl_plan_cache.index[i]=frost_ovl_plan_cache.index[FROST_DELUXE];
    for(i=FROST_RECTIFIER;i<=FROST_5150;++i)frost_ovl_plan_cache.index[i]=frost_ovl_plan_cache.index[FROST_JCM800];
    frost_ovl_plan_cache.first=FROST_OVL_MODULE_COUNT;
#if defined(FROST_LOAD_ADMIT) && defined(__arm__) && defined(GP5_FIRMWARE)
    /* Retain the original flash tables and their addresses. */
    for(i=0;i<FROST_EFFECTS;++i)frost_load_cost_ram[i]=(uint16_t)FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_cost)[i]);
    for(i=0;i<4u;++i)frost_load_rv6_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_rv6_mode)[i]);
    for(i=0;i<2u;++i)frost_load_fcm_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_fcm_quality)[i]);
    for(i=0;i<2u;++i)frost_load_shimmer_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_shimmer_quality)[i]);
    for(i=0;i<2u;++i)frost_load_reverb_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_reverb_quality)[i]);
    for(i=0;i<2u;++i)frost_load_reverse_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_reverse_quality)[i]);
    for(i=0;i<2u;++i)frost_load_tape_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_tape_quality)[i]);
    for(i=0;i<2u;++i)frost_load_verbity2_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_verbity2_quality)[i]);
    for(i=0;i<2u;++i)frost_load_lofi_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_lofi_quality)[i]);
    for(i=0;i<2u;++i)frost_load_clearcoat_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_clearcoat_quality)[i]);
    for(i=0;i<2u;++i)frost_load_dualecho_ram[i]=FROST_LOAD_HUNDREDS(((const volatile uint32_t *)frost_load_dualecho_quality)[i]);
#endif
    frost_ovl_loaded_inv=0;
    for(i=0;i<FROST_OVL_MASK_WORDS-2u;++i)frost_ovl_plan_cache.loaded_inv_high[i]=0;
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
/* Each module m of the set (expr: one word of it, w_), lowest first. `break` only leaves one word. */
#define FROST_OVL_EACH(m,expr) for(unsigned w_=0;w_<FROST_OVL_MASK_WORDS;++w_)for(uint32_t bits_=(expr);bits_ && ((m)=32u*w_+(unsigned)__builtin_ctz(bits_),1);bits_&=bits_-1u)
static inline __attribute__((always_inline)) unsigned frost_ovl_span(unsigned m)
{return frost_ovl_plan_cache.modules[m].size;}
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
    unsigned i,n=0;FrostOvlSet seen={{0}};uint16_t size[FROST_SLOTS];
    for(i=0;i<FROST_SLOTS;++i){
        unsigned t=types[i],m=t<FROST_EFFECTS?frost_ovl_plan_cache.index[t]:0u;
        if(!m || FROST_OVL_HAS(seen,m-1u))continue;
        FROST_OVL_ADD(seen,m-1u);size[n++]=(uint16_t)frost_ovl_span(m-1u);
    }
    return frost_ovl_split(size,n)!=~0u;
}
FROST_XCODE_TAIL FROST_NOINLINE FROST_COLD void frost_ovl_plan_load(const void *chain)
{
    const FrostChain *c=(const FrostChain *)chain;
    unsigned i,m,top=0;FrostOvlSet want={{0}};
    for(i=0;i<FROST_SLOTS;++i){
        unsigned t=frost_ovl_type(c->slots[i].type),index;
        if(t<FROST_EFFECTS && (index=frost_ovl_plan_cache.index[t])!=0u)
            FROST_OVL_ADD(want,index-1u);
    }
    {
        uint64_t low=~(want.w[0]|(uint64_t)want.w[1]<<32);uint32_t other=0;
        for(i=2;i<FROST_OVL_MASK_WORDS;++i){other|=frost_ovl_plan_cache.loaded_inv_high[i-2u]^~want.w[i];frost_ovl_plan_cache.loaded_inv_high[i-2u]=~want.w[i];}
        if(frost_ovl_loaded_inv==low && !other)return;
        frost_ovl_loaded_inv=low;
    }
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
        FrostOvlSet used,fresh={{0}};
        unsigned lo[FROST_SLOTS],hi[FROST_SLOTS],k=0,kept,full=0;
        for(i=0;i<FROST_OVL_MASK_WORDS;++i)used.w[i]=frost_ovl_plan_cache.placed.w[i]&want.w[i];
        FROST_OVL_EACH(m,used.w[w_]){lo[k]=frost_ovl_plan_cache.at[m];hi[k]=lo[k]+frost_ovl_span(m);++k;}
        kept=k;
        FROST_OVL_EACH(m,want.w[w_]&~used.w[w_]){   /* the body only adds the module at hand to `used` */
            unsigned size,best=FROST_OVL_POOL+FROST_OVL_POOL2,j,q;
            if(full)break;
            size=frost_ovl_span(m);
            for(q=0;q<=k+1u;++q){
                unsigned at=q<k?hi[q]:q==k?0u:FROST_OVL_POOL,clear=1;
                if(at>=best || size>(at<FROST_OVL_POOL?FROST_OVL_POOL:FROST_OVL_POOL+FROST_OVL_POOL2)-at)continue;
                for(j=0;j<k;++j)if(at<hi[j] && lo[j]<at+size){clear=0;break;}
                if(clear)best=at;
            }
            if(best>=FROST_OVL_POOL+FROST_OVL_POOL2 || k>=FROST_SLOTS){full=1;break;}
            frost_ovl_plan_cache.at[m]=(uint16_t)best;lo[k]=best;hi[k]=best+size;++k;
            FROST_OVL_ADD(used,m);FROST_OVL_ADD(fresh,m);
        }
        if(full){   /* packed fallback: rewrites the pools */
            uint16_t size[FROST_SLOTS];unsigned n=0,second,next[2]={0u,FROST_OVL_POOL};
            FROST_OVL_EACH(m,want.w[w_])size[n++]=(uint16_t)frost_ovl_span(m);   /* at most one per slot */
            second=frost_ovl_split(size,n);
            for(i=0;i<FROST_OVL_MASK_WORDS;++i)used.w[i]=fresh.w[i]=0;
            n=0;
            FROST_OVL_EACH(m,want.w[w_]){
                /* no split (a chain admission refuses): the first pool, then the second, and what is left overflows */
                unsigned p=second!=~0u?(second>>n)&1u:size[n]>FROST_OVL_POOL-next[0]?1u:0u;
                if(size[n]>(p?FROST_OVL_POOL+FROST_OVL_POOL2:FROST_OVL_POOL)-next[p]){++frost_ovl_overflows;++n;continue;}
                frost_ovl_plan_cache.at[m]=(uint16_t)next[p];FROST_OVL_ADD(used,m);FROST_OVL_ADD(fresh,m);
                next[p]+=size[n++];
            }
            frost_ovl_plan_cache.placed=used;
        }else{   /* modules no longer wanted stay usable unless a new one overlaps them */
            FrostOvlSet stale;
            for(i=0;i<FROST_OVL_MASK_WORDS;++i)stale.w[i]=frost_ovl_plan_cache.placed.w[i]&~want.w[i];
            FROST_OVL_EACH(m,stale.w[w_]){
                unsigned b,e,j;b=frost_ovl_plan_cache.at[m];e=b+frost_ovl_span(m);
                for(j=kept;j<k;++j)if(b<hi[j] && lo[j]<e){stale.w[m>>5]&=~(UINT32_C(1)<<(m&31u));break;}
            }
            for(i=0;i<FROST_OVL_MASK_WORDS;++i)frost_ovl_plan_cache.placed.w[i]=used.w[i]|stale.w[i];
        }
        frost_ovl_plan_cache.copy_mask=fresh;
        FROST_OVL_EACH(m,used.w[w_]){
            const FrostOvlRow *o;uint8_t *at_pos;uintptr_t start;unsigned n;
            o=&frost_ovl_plan_cache.modules[m];n=o->size;start=(uintptr_t)o->start8<<3;at_pos=frost_ovl_at(frost_ovl_plan_cache.at[m]);
            if(n && FROST_OVL_HAS(fresh,m) && frost_ovl_plan_cache.first==FROST_OVL_MODULE_COUNT)frost_ovl_plan_cache.first=m;
            frost_ovl_kernel[o->type]=(FrostOvlKernel)(uintptr_t)(at_pos+o->entry);
            if(o->type==FROST_DELUXE)for(i=FROST_TWIN;i<=FROST_JC120;++i)frost_ovl_kernel[i]=frost_ovl_kernel[o->type];
            if(o->type==FROST_JCM800)for(i=FROST_RECTIFIER;i<=FROST_5150;++i)frost_ovl_kernel[i]=frost_ovl_kernel[o->type];
            /* one amp block pointer: the clean block if ampheads is loaded (it hands lead voices to ampleads), else the lead block */
            if(o->type==FROST_DELUXE)frost_amphead_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_amphead_block-start));
            if(o->type==FROST_JCM800 && !FROST_OVL_HAS(want,frost_ovl_plan_cache.index[FROST_DELUXE]-1u))frost_amphead_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_amplead_block-start));
            if(o->type==FROST_FCM)frost_fcm_block_kernel=(FrostFcmBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_fcm_block-start));
            if(o->type==FROST_SL100)frost_sl100_block_kernel=(FrostBlockFn)(uintptr_t)(at_pos+((uintptr_t)frost_sl100_block-start));
            n+=frost_ovl_plan_cache.at[m];if(n>top)top=n;
        }
    }
    frost_ovl_loaded_bytes=top;
    frost_ovl_map_blocks();frost_ovl_copy_start();
    __asm__ volatile("dsb\nisb" ::: "memory");
}
