#ifndef FROST_CHAIN_VIEW_H
#define FROST_CHAIN_VIEW_H
/* Home-screen signal chain in three sizes (GLOBAL SETTINGS -> DISPLAY ->
 * SIGNAL CHAIN). SMALL: every block in a 3x3 grid. MEDIUM: the 2x3 grid,
 * one page of six blocks at a time (PARA selection scrolls the pages). LARGE:
 * the selected block large in the centre, its neighbours either side, page
 * dots below. All blocks have rounded corners. Works for any block count up
 * to FROST_CHAIN_VIEW_MAX. Needs pixel/rect/line/text/length (draw.h), the
 * colours BG/INK/FOCUS/WIRE/MUTED, effect_color() and the control catalog. */
enum { FROST_CHAIN_SMALL, FROST_CHAIN_MEDIUM, FROST_CHAIN_LARGE, FROST_CHAIN_SIZES };
#define FROST_CHAIN_VIEW_MAX 9u
typedef struct {
    const uint8_t *types,*enabled,*order;   /* per stable slot id; order[position] = slot id */
    unsigned count,selected;                 /* blocks, selected slot id */
    unsigned head;                           /* LARGE: the preset (the block before the first effect) is selected */
    const char *preset,*dsp;                 /* LARGE: the preset's name and the DSP load ("DSP 42%"), 0 = none */
    unsigned only;                           /* LARGE: a mask of the slots shown (CTL mode: the CTL blocks), 0 = all */
} FrostChainShow;
static void text_big(int x,int y,const char *str,uint16_t color,int scale)
{
    for(;*str;++str,x+=6*scale){unsigned c=(unsigned char)*str,col,row;int a,b;if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row))
            for(a=0;a<scale;++a)for(b=0;b<scale;++b)pixel(x+(int)col*scale+a,y+(int)row*scale+b,color);}
}
static void text_bold(int x,int y,const char *str,uint16_t color)
{
    for(;*str;++str,x+=7){unsigned c=(unsigned char)*str,col,row;
        if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row)){
            pixel(x+(int)col,y+(int)row,color);pixel(x+(int)col+1,y+(int)row,color);
        }
    }
}
/* Corner inset of row j (0 = the edge row) for radius r: a quarter circle. */
static int chain_inset(int j,int r)
{int d=2*(r-j)-1,s=0;if(j>=r)return 0;while(4*(s+1)*(s+1)<=4*r*r-d*d)++s;return r-s;}
static void round_fill(int x,int y,int w,int h,int r,uint16_t color)
{int j;for(j=0;j<h;++j){int k=chain_inset(j<h-1-j?j:h-1-j,r);rect(x+k,y+j,w-2*k,1,color);}}
/* A rounded box: edge colour, then the fill inside it (edge one pixel wide). */
static void round_box(int x,int y,int w,int h,int r,uint16_t fill,uint16_t edge)
{round_fill(x,y,w,h,r,edge);round_fill(x+1,y+1,w-2,h-2,r>1?r-1:0,fill);}
static uint16_t chain_dim(uint16_t c)   /* half brightness, either RGB565 byte order */
{
#ifdef UI_PANEL
    c=(uint16_t)((c>>8)|(c<<8));
#endif
    c=(uint16_t)((c>>1)&0x7befu);
#ifdef UI_PANEL
    c=(uint16_t)((c>>8)|(c<<8));
#endif
    return c;
}
#define CHAIN_DOT COLOR(58,72,92)
static unsigned chain_position(const FrostChainShow *v,unsigned slot)
{unsigned i;for(i=0;i<v->count;++i)if(v->order[i]==slot)return i;return 0;}
/* The block's label on the chain says what the block does, not which model it is (the footer has the model's full
 * name): OD, DST, DLY, REV, MOD, AMP, IR, EQ, CMP... at most 4 letters, drawn twice as big. By category, with the
 * effects whose job differs from their category's (a compressor in DYNAMICS, a wah in MODULATION...) named here.
 * An empty block shows "+". */
/* A category's tag (the effect picker's blocks; an effect without a tag of its own shows its category's). */
static const char *const chain_category_tags[FROST_CATEGORIES]={"OD","DST","DLY","REV","MOD","DYN","UTL","AMP","PIT"};
static const char *chain_tag(unsigned type)
{
    const char *const *by_category=chain_category_tags;
    static const struct { uint8_t type; char tag[5]; } tags[]={
        {0,"VOL"},{1,"GATE"},{2,"EQ"},{3,"IR"},{37,"HPF"},{38,"LPF"},{44,"ACO"},            /* utility */
        {29,"CMP"},{30,"CMP"},{36,"CMP"},{31,"EQ"},{59,"EQ"},{32,"NR"},{35,"NR"},{58,"SWL"},  /* dynamics */
        {40,"BST"},{57,"BST"},                                                              /* boosts among the overdrives */
        {43,"FUZ"},{56,"FUZ"},{65,"FUZ"},{54,"BIT"},                                         /* fuzzes, bit crusher */
        {39,"WAH"},{67,"WAH"},{27,"TRM"},{55,"TRM"},{52,"ROT"},{53,"RING"},                  /* modulation */
        {33,"NAM"},{28,"OCT"},{34,"DROP"},{66,"BASS"}};
    unsigned i;
    if(type==FROST_EMPTY)return "+";
    for(i=0;i<sizeof tags/sizeof tags[0];++i)if(tags[i].type==type)return tags[i].tag;
    return type==FROST_IR?"IR":by_category[frost_type_category(type)];
}
/* effects/split: a RAINSEL is the JOIN of the paths when a SPLIT before it is still open (the DSP joins them at the first
 * RAINSEL after a SPLIT: engine/effect.c frost_split_join). chain_split_open: 1 when the block at slot `slot` comes after
 * a SPLIT that no RAINSEL has joined yet, whatever the block itself is. */
static unsigned chain_split_open(const uint8_t *types,const uint8_t *order,unsigned count,unsigned slot)
{
    unsigned i,open=0u,t;
    for(i=0;i<count;++i){if(order[i]==slot)return open;t=types[order[i]];if(t==FROST_SPLIT)open=1u;else if(t==FROST_RAINSEL)open=0u;}
    return 0u;
}
static unsigned chain_joins(const FrostChainShow *v,unsigned slot)
{return v->types[slot]==FROST_RAINSEL && chain_split_open(v->types,v->order,v->count,slot);}
/* The tag of a block on the chain: a RAINSEL that joins a SPLIT's two paths reads A+B. */
static const char *chain_slot_tag(const FrostChainShow *v,unsigned slot)
{return chain_joins(v,slot)?"A+B":chain_tag(v->types[slot]);}
/* An effect's name in the lists (effect picker), at most 11 letters so it fits one row of the big font beside the
 * star: the catalog's names shortened by hand (overdrives lose their "OD"). The website keeps the full names. */
static const char *screen_name(unsigned type)
{
    static const char *const names[]={
        "INPUT GAIN","NOISE GATE","3-BAND EQ","CAB IR","OVER DRIVE","MONO DELAY","MONO CHORUS","MONO FLANGE",
        "MONO REVERB","SCREAM MID","BLUE CRUNCH","GOLD HORSE","BRIT BREAK","OBSESS","ORANGE BOX","MOUSE DIST",
        "PLUS DIST","DIGI DELAY","BBD DELAY","SPACE VERB","TUBE SPRING","SCRIPT PHSR","WARM CHORUS","ELEC LADY",
        "JET FLANGE","PHOTO VIBE","WARBLE VIB","TREM","POLY OCTAVE","SQUASH COMP","BLEND COMP","9-BAND EQ",
        "NOISE SUPP","NAM","DROP TUNE","ADAPT SUPP","3-BAND COMP","HIGH PASS","LOW PASS","AUTO WAH",
        "TREB RANGER","FOXY PHASER","TAPE ECHO","ROUND FACE","ACOUST SIM","US DELUXE","US DOUBLE","BRIT CHIME",
        "JAZZ 120","BRIT 800","CALI HIGH","BROWN SOUND","ROTARY SPKR","RING MOD","BIT CRUSH","HARM TREM",
        "BIG FUZZ","CLEAN BOOST","VOL SWELL","CALI EQ","PING PONG","SUPER LEAD","SUPR YELLOW","MEGA METAL",
        "SWEDE SAW","BLAST FUZZ","BASS SIM","FOOT WAH","SHIM CLOUD","TAPE SAT","FREEZE PAD","REVRS VERB",
        "LOFI TAPE","VERBTY 2","DUCK VERB","CLEAR COAT","CLIP DIST","DOUBLER","LINE SEL","RAIN / JOIN","DUAL ECHO","OCTA FUZZ","SLICER","OPTO COMP","SPLIT","BASS AMP","SUB OCT","BASS WAH","CLEAR DRIVE","DE-ESS","EXCITE","STUTTR","TAPE STOP","GLITCH","WAVE FOLD","AUTO PAN","PITCH DLY","PITCH DIVE","FILTER RAMP","HAVOC","BASS DRIVE","FREQ OUT","PICK SHAPER","FILTER GATE","POWER SAG","NASTY PITCH","ENSEMBLE","TAPE FLUTTER","VOWEL FILTER","ANT DELAY","STEP FILTER","MONO SYNTH","PEDAL PITCH","GRAIN DELAY","SYNTH PAD","HARMONIZER","BASS EQ"};   /* 2026-12-10: 69..75 had only the catalog's long names (7-8 letter lines, a smaller font) */
    if(type==FROST_EMPTY)return "EMPTY";
    return type<sizeof names/sizeof names[0]?names[type]:frost_control_find(type)->name;   /* a new effect: list_row cuts it */
}
/* Twice-size letters, 1 px apart at that size (11 px a letter): four fit a 48 px block with a margin. */
static void text_tag(int x,int y,const char *str,uint16_t color)
{
    for(;*str;++str,x+=11){unsigned c=(unsigned char)*str,col,row;if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row))rect(x+(int)col*2,y+(int)row*2,2,2,color);}
}
/* One block in a grid: rounded box, focus ring when selected, its 4-letter tag (tall, big or bold by block height). */
static void chain_grid_block(const FrostChainShow *v,unsigned slot,int x,int y,int w,int h)
{
    unsigned type=v->types[slot],empty=type==FROST_EMPTY,on=!empty && v->enabled[slot];
    uint16_t color=empty?WIRE:effect_color(type),ink=on?effect_ink(type):empty?MUTED:INK;const char *name=chain_slot_tag(v,slot);   /* off: white tag in the outline */
    int n=(int)length(name);
    if(slot==v->selected){round_fill(x-3,y-3,w+6,h+6,5,effect_focus(type));round_fill(x-1,y-1,w+2,h+2,4,BG);}
    round_box(x,y,w,h,3,on?color:BG,color);
    if(h>=22){   /* SMALL and MEDIUM: the heavy double font (thicker strokes, as STOMP's); four letters 1 px closer to fit */
        /* MEDIUM: up to three letters two and a half times the font (18 px tall, 14 px a letter); else twice it */
        /* four letters (GATE, RING, DROP, BASS): strokes 2 px wide instead of 3, 11 px a letter, so the word is 43 px
         * and sits in the middle of the 48 px block with a margin on both sides (2026-12-05: GATE touched the edges) */
        /* 2026-12-10: in MEDIUM the four-letter tags take the big font's rows too (18 px tall, like VOL / EQ / IR), only
         * their columns stay narrow, so GATE no longer looks smaller and lighter than its neighbours */
        int big=n<=3 && h>=28,narrow=!big && n*13-1>44,tall=big || (narrow && h>=28),adv=big?14:narrow?11:13,lh=tall?18:15;const char *s=name;
        int gw=big?13:narrow?10:11,tx=x+(w-((n-1)*adv+gw))/2,ty=y+(h-lh)/2;
        for(;*s;++s,tx+=adv){unsigned c=(unsigned char)*s,col,row;if(c<32 || c>90)continue;
            for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row)){
                int x0=big?(int)col*5/2:(int)col*2,x1=big?((int)col+1)*5/2:(int)col*2+2,y0=tall?(int)row*5/2:(int)row*2,y1=tall?((int)row+1)*5/2:(int)row*2+2;
                rect(tx+x0,ty+y0,x1-x0+(narrow?0:1),y1-y0+1,ink);}}
    }
    else if(h>=18)   /* the double-size font, as wide as it is tall (the lists use it too), centred in the block */
        text_tag(x+(w-(n*11-1)+1)/2,y+(h-14)/2,name,ink);
    else text_bold(x+(w-n*7+1)/2,y+(h-7)/2,name,ink);
}
static void chain_small(const FrostChainShow *v)
{
    /* All nine blocks: 48 x 22, 4 px apart, rows 3..24, 29..50, 55..76 (no title bar). Snake order: row 0 left to
     * right, row 1 right to left, row 2 left to right. */
    static const int xs[3]={3,56,109},ys[3]={3,29,55};unsigned i;
    for(i=0;i<v->count && i<9u;++i){
        unsigned row=i/3u,col=row&1u?2u-i%3u:i%3u;int x=xs[col],y=ys[row];
        if(i+1u<v->count && i%3u!=2u){if(row&1u)arrow(x-1,y+11,x-5,y+11);else arrow(x+48,y+11,x+52,y+11);}
        if(i+1u<v->count && i%3u==2u)line(x+24,y+22,x+24,y+25,WIRE);
        chain_grid_block(v,v->order[i],x,y,48,22);
    }
}
static void chain_medium(const FrostChainShow *v)
{
    /* 48 x 33 blocks, no title bar: as big as the room allows with the focus ring (3 px) clear of the screen edges.
     * Rows 4..36 and 43..75; the page is the selected block's. */
    static const int xy[6][2]={{3,4},{56,4},{109,4},{109,43},{56,43},{3,43}};
    unsigned first=chain_position(v,v->selected)/6u*6u,i;
    for(i=0;i<6u && first+i<v->count;++i){
        unsigned last=first+i+1u>=v->count;
        if(!last){
            if(i==0)arrow(51,20,55,20);else if(i==1)arrow(104,20,108,20);else if(i==2)arrow(133,38,133,42);
            else if(i==3)arrow(108,59,104,59);else if(i==4)arrow(55,59,51,59);
        }
        chain_grid_block(v,v->order[first+i],xy[i][0],xy[i][1],48,33);
    }
}
/* A name cut to `max` letters (the screen's own names; the preset's too). */
static void chain_cut(const char *name,char *out,unsigned max){unsigned k;for(k=0;k<max && name[k];++k)out[k]=name[k];out[k]=0;}
/* Tall letters: the font with every row doubled (14 px high); bold (7 px a letter) up to 7 letters in a 50 px block,
 * the plain font (6 px) for 8. */
static void text_tall_w(int cx,int y,const char *str,uint16_t color,int bold)
{
    int n=(int)length(str),adv=bold?7:6,x=cx-(n*adv-1)/2;
    for(;*str;++str,x+=adv){unsigned c=(unsigned char)*str,col,row;if(c>='a' && c<='z')c-=32;if(c<32 || c>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[c-32][col]&(1u<<row))rect(x+(int)col,y+(int)row*2,bold?2:1,2,color);}
}
/* A name on up to two lines of at most 8 letters, split at the space that keeps both lines shortest. Up to 7 letters
 * stay one line; 8 with a space (JAZZ 120, RING MOD) split too, so every line fits the tall bold font. */
static void chain_two_lines(const char *name,char l1[10],char l2[10])
{
    int m=(int)length(name),k,cut=-1,best=99;
    if(m<=7){chain_cut(name,l1,8u);l2[0]=0;return;}
    for(k=0;k<m;++k)if(name[k]==' '){int a=k,b=m-k-1,w=a>b?a:b;if(w<best){best=w;cut=k;}}
    if(cut<0 && m<=8){chain_cut(name,l1,8u);l2[0]=0;return;}
    if(cut<0){chain_cut(name,l1,8u);chain_cut(name+8,l2,8u);return;}
    {int i;for(i=0;i<cut && i<8;++i)l1[i]=name[i];l1[i]=0;}
    chain_cut(name+cut+1,l2,8u);
}
/* The pictogram (48 x 48) drawn smaller, `size` x `size`, every pixel sampled from the big one. */
static void fx_icon_sized(int x,int y,unsigned type,uint16_t color,unsigned size)
{
    unsigned r,c;if(type>=sizeof frost_fx_icons/sizeof frost_fx_icons[0])return;
    for(r=0;r<size;++r)for(c=0;c<size;++c){unsigned sr=r*FROST_FX_ICON_SIZE/size,sc=c*FROST_FX_ICON_SIZE/size;
        if(frost_fx_icons[type][sr*6u+(sc>>3)]&(0x80u>>(sc&7u)))pixel(x+(int)c,y+(int)r,color);}
}
/* The three-across screens (LARGE home chain, effect picker): 50 x 74 blocks at x 2, 55 and 108, y 3..76. */
static const int big_xs[3]={2,55,108};
static void big_ring(int x,uint16_t ring){round_fill(x-2,1,54,78,6,ring);round_fill(x,3,50,74,4,BG);}
/* A word as a block (the effect picker's categories): big heavy letters in the middle. */
static void big_word(int x,const char *word,uint16_t fill,uint16_t edge,uint16_t ink)
{
    int n=(int)length(word),tw=n*13-1;
    round_box(x,3,50,74,4,fill,edge);
    if(tw<=46)text_heavy(x+25-tw/2,32,word,ink,2);else {tw=n*11-1;text_tag(x+25-tw/2,33,word,ink);}
}
/* A word as big as it fits `w` px, centred on cx with its top at y: heavy double (13 px a letter), the double font
 * (11), tall bold (7) or plain; `big` allows the heavy triple (19 px a letter) first. The font is chosen for `fit`
 * letters when that is more than the word has, so words drawn together share one font. Returns its height. */
static int fit_word_n(int cx,int y,const char *s,uint16_t c,int w,int big,int fit)
{
    int n=(int)length(s),m=fit>n?fit:n;
    if(big && m*19-1<=w){text_heavy(cx-(n*19-1)/2,y,s,c,3);return 21;}
    if(m*13-1<=w){text_heavy(cx-(n*13-1)/2,y,s,c,2);return 14;}
    if(m*12-1<=w){text_heavy_adv(cx-(n*12-1)/2,y,s,c,2,12);return 14;}   /* the same heavy letters 1 px closer: six fit 72 px */
    if(m*11-1<=w){text_tag(cx-(n*11-1)/2,y,s,c);return 14;}
    if(m*7-1<=w){text_tall_w(cx,y,s,c,1);return 14;}
    text(cx-(n*6-1)/2,y+3,s,c);return 7;
}
static int fit_word(int cx,int y,const char *s,uint16_t c,int w,int big){return fit_word_n(cx,y,s,c,w,big,0);}
/* The longest line of a name as chain_two_lines splits it. */
/* The effect names' lines (2026-12-06, every name in the heavy font): one line when it fits `w` px heavy, else split
 * at the space that keeps both lines shortest (no word is over six letters). */
static void name_lines(const char *name,int w,char l1[10],char l2[10])
{
    int m=(int)length(name),k,cut=-1,best=99;
    for(k=0;k<m;++k)if(name[k]==' '){int a=k,b=m-k-1,x=a>b?a:b;if(x<best){best=x;cut=k;}}
    if(cut<0){chain_two_lines(name,l1,l2);return;}
    if(m*12-1<=w){chain_cut(name,l1,9u);l2[0]=0;return;}
    {int i;for(i=0;i<cut && i<9;++i)l1[i]=name[i];l1[i]=0;}
    chain_cut(name+cut+1,l2,9u);
}
static int name_fit(const char *name,int w)
{char l1[10],l2[10];unsigned a,b;name_lines(name,w,l1,l2);a=length(l1);b=length(l2);return (int)(a>b?a:b);}
/* A name on one or two lines, centred on (cx, cy), both lines in one font: the biggest that fits `w` px for `fit`
 * letters (0: this name's longest line; the effect picker passes its category's longest, so all its names match). */
static void fit_name(int cx,int cy,const char *name,uint16_t c,int w,int big,int fit)
{
    char l1[10],l2[10];int m=name_fit(name,w);name_lines(name,w,l1,l2);if(fit>m)m=fit;
    if(!l2[0]){int h=big && m*19-1<=w?21:m*7-1<=w?14:7;fit_word_n(cx,cy-h/2,l1,c,w,big,m);}
    else {fit_word_n(cx,cy-16,l1,c,w,0,m);fit_word_n(cx,cy+2,l2,c,w,0,m);}
}
/* Two across (the effect picker): 76 x 74 blocks at x 2 and 82. */
static const int two_xs[2]={2,82};
static void two_ring(int x,uint16_t ring){round_fill(x-2,1,80,78,6,ring);round_fill(x,3,76,74,4,BG);}
/* The effect picker's names (2026-12-05): one bold font and one size for every effect of every category, heavy like
 * text_heavy (strokes about 3 px) but 9 px a letter and 1 px apart, so the longest lines (7 letters: CRUSHER,
 * FLANGER...) fit the 72 px. Letters 15 px tall. */
static void __attribute__((unused)) bold_line(int cx,int y,const char *s,uint16_t c)
{
    int n=(int)length(s),x=cx-(n*10-1)/2;
    for(;*s;++s,x+=10){unsigned ch=(unsigned char)*s,col,row;if(ch>='a' && ch<='z')ch-=32;if(ch<32 || ch>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[ch-32][col]&(1u<<row)){
            int x0=(int)col*8/5,x1=((int)col+1)*8/5+1;rect(x+x0,y+(int)row*2,x1-x0,3,c);}}
}
static void two_pedal(int x,unsigned type,unsigned lit)
{
    uint16_t color=effect_color(type),ink=lit?effect_ink(type):INK;char l1[10],l2[10];
    round_box(x,3,76,74,4,lit?color:BG,color);
    (void)l1;(void)l2;
    fit_name(x+38,40,screen_name(type),ink,72,0,0);   /* 2026-12-06: no pictogram; every name in the heavy font, as in the block editor */
}
static void two_word(int x,const char *word,uint16_t fill,uint16_t edge,uint16_t ink)
{round_box(x,3,76,74,4,fill,edge);fit_word(x+38,33,word,ink,72,0);}
/* One across (LARGE chain, CTL mode with a single CTL block): the whole screen, the pictogram at full size on the
 * left and the name as big as it fits on the right. */
static void wide_pedal(unsigned type,unsigned lit,unsigned ringed)
{
    uint16_t color=effect_color(type),ink=lit?effect_ink(type):INK;
    if(ringed){round_fill(0,1,160,78,6,effect_focus(type));round_fill(2,3,156,74,4,BG);}
    round_box(2,3,156,74,4,lit?color:BG,color);
    fx_icon_sized(8,16,type,ink,48u);
    fit_name(108,40,screen_name(type),ink,92,0,0);
}
/* A tag stretched to fill (x, y, w, h): every font column and row scaled to the box, each dot grown by about a
 * column and half a row so the strokes are heavy (as text_heavy); letters 2 px apart, at most 16 px wide (EQ or IR
 * do not go fat), centred. */
static void __attribute__((unused)) tag_fill(int x,int y,int w,int h,const char *s,uint16_t c)
{
    int n=(int)length(s),gap=2,lw,tx,ty,i;if(n<1)return;
    gap=3;lw=(w-(n-1)*gap)*5/(6*n);if(lw>13)lw=13;tx=lw/5;ty=h/14;   /* a letter is lw+tx wide */
    x+=(w-(n*(lw+tx)+(n-1)*gap))/2;h-=ty;
    for(i=0;i<n;++i,x+=lw+tx+gap){unsigned ch=(unsigned char)s[i],col,row;if(ch>='a' && ch<='z')ch-=32;if(ch<32 || ch>90)continue;
        for(col=0;col<5;++col)for(row=0;row<7;++row)if(frost_font[ch-32][col]&(1u<<row)){
            int x0=(int)col*lw/5,x1=((int)col+1)*lw/5+tx,y0=(int)row*h/7,y1=((int)row+1)*h/7+ty;rect(x+x0,y+y0,x1-x0,y1-y0,c);}}
}
/* LARGE chain: each block its tag only, centred in the heavy font at its normal proportions (2026-12-06: the
 * stretched letters were too tall); every tag of up to three letters the same size; lit (filled) or an outline. */
static void tag_pedal(int x,unsigned type,unsigned lit,const char *tag)
{
    unsigned empty=type==FROST_EMPTY;uint16_t color=empty?WIRE:effect_color(type),ink=lit && !empty?effect_ink(type):empty?MUTED:INK;
    round_box(x,3,50,74,4,lit && !empty?color:BG,color);
    if(empty){text_heavy(x+25-(13-1)/2,33,"+",ink,2);return;}
    fit_word_n(x+25,33,tag,ink,46,0,3);
}
/* The window of two over `total` keeping `pos` on the right where it can (on the left at the start). */
static unsigned two_first(unsigned pos,unsigned total){return total<=2u || pos==0u?0u:pos-1u;}
/* The window of three over `total` positions keeping `pos` in the middle where it can. */
static unsigned big_first(unsigned pos,unsigned total){return total<=3u || pos==0u?0u:pos+1u>=total?total-3u:pos-1u;}
static void chain_large(const FrostChainShow *v)
{
    /* No title bar: three pedals at a time across the screen, the selected one ringed and kept in the middle where it
     * can be (the preset is the LIST screen, a PARA stop before block 1). */
    unsigned list[FROST_CHAIN_VIEW_MAX],total=0,pos=0,first,i;
    for(i=0;i<v->count && total<FROST_CHAIN_VIEW_MAX;++i)if(!v->only || (v->only>>v->order[i])&1u){if(v->order[i]==v->selected)pos=total;list[total++]=v->order[i];}
    if(v->only && total==1u){wide_pedal(v->types[list[0]],v->enabled[list[0]],list[0]==v->selected);return;}   /* CTL: one block, full screen */
    if(v->only && total==2u){                                                                                   /* two: half and half */
        for(i=0;i<2u;++i){if(list[i]==v->selected)two_ring(two_xs[i],effect_focus(v->types[list[i]]));two_pedal(two_xs[i],v->types[list[i]],v->enabled[list[i]]);}
        return;
    }
    first=big_first(pos,total);
    for(i=0;i<3u && first+i<total;++i){
        unsigned at=first+i,slot=list[at];int x=big_xs[i];
        if(slot==v->selected)big_ring(x,effect_focus(v->types[slot]));
        tag_pedal(x,v->types[slot],v->types[slot]!=FROST_EMPTY && v->enabled[slot],chain_slot_tag(v,slot));
    }
}
/* Draws the chain area (rows 13..79); the caller draws the title row. No size has a footer any more. */
static void chain_view_draw(const FrostChainShow *v,unsigned size)
{
    if(size==FROST_CHAIN_SMALL)chain_small(v);
    else if(size==FROST_CHAIN_LARGE)chain_large(v);
    else chain_medium(v);
}
#endif
