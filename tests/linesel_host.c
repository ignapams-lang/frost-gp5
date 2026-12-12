/* LINESEL through the real chain and fw_process (tests/test_linesel.py). */
#include "line_host.c"
API int ls_configure(const unsigned *types){line_init();return protocol_configure(types,FROST_SLOTS);}
API int ls_enable(unsigned slot,unsigned on){return frost_chain_enable(&frost_chain,slot,on);}
API int ls_set(unsigned slot,unsigned p,float v){return frost_chain_set(&frost_chain,slot,p,v);}
API int ls_route(const unsigned *types)
{unsigned order[FROST_SLOTS],k;for(k=0;k<FROST_SLOTS;++k)order[k]=k;return frost_chain_request_route(&frost_chain,types,order,FROST_SLOTS);}
API unsigned ls_transition(void){return frost_chain.transition;}
API unsigned ls_faults(void){return frost_chain.faults;}
API unsigned ls_used(void){return frost_line_used;}
/* RAINSEL (tests/test_rainsel.py) */
API float ls_wet(unsigned slot){return frost_chain.slots[slot].wet;}
API void ls_stereo(unsigned on){if(on)frost_global_mode|=1u;else frost_global_mode&=~1u;frost_stereo_output=on;}
API unsigned ls_side_ok(void){return frost_side_route_ok;}
API unsigned ls_side_used(void){return frost_side_used;}
