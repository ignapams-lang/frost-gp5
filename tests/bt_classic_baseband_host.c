/* Bluetooth Classic spike, milestone A: exposes firmware/controller/bt_classic_baseband.h to the host test. */
#include <stdint.h>
#include "firmware/controller/bt_classic_baseband.h"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
API uint64_t btb_sync(uint32_t lap){return frost_btc_sync_word(lap);}
API void btb_fhs(uint8_t *out,const uint8_t *bd,uint32_t cod,unsigned lt,uint32_t clk,unsigned eir,unsigned sr)
{frost_btc_fhs(out,bd,cod,lt,clk,eir,sr);}
API unsigned btb_eir(uint8_t *out,unsigned size,const char *name){return frost_btc_eir(out,size,name);}
