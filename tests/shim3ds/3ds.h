// Host-side mock of the few libctru DSP calls src/ctr/audio.cpp uses, so the audio logic can be tested on a PC (tests/ctr_audio.cpp).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
typedef int16_t s16; typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t Result;
#define R_FAILED(x) ((x) < 0)
enum { NDSP_WBUF_FREE=0, NDSP_WBUF_QUEUED=1, NDSP_WBUF_PLAYING=2, NDSP_WBUF_DONE=3 };
enum { NDSP_OUTPUT_MONO=0 }; enum { NDSP_INTERP_LINEAR=1 }; enum { NDSP_FORMAT_MONO_PCM16=1 };
struct ndspWaveBuf { union { s16* data_pcm16; const void* data_vaddr; }; u32 nsamples; void* adpcm_data; u32 offset; bool looping; u8 status; u16 sequence_id; ndspWaveBuf* next; };
extern ndspWaveBuf* gq[64]; extern int gqn; extern unsigned gUnderrunSamples;
inline Result ndspInit(){return 0;} inline void ndspExit(){}
inline void* linearAlloc(size_t n){return malloc(n);} inline void linearFree(void*p){free(p);}
inline void ndspSetOutputMode(int){} inline void ndspChnReset(int){} inline void ndspChnSetInterp(int,int){} inline void ndspChnSetRate(int,float){} inline void ndspChnSetFormat(int,u16){} inline void ndspChnSetMix(int,float*){}
inline void DSP_FlushDataCache(const void*,u32){}
inline void ndspChnWaveBufAdd(int, ndspWaveBuf* b){ b->status=NDSP_WBUF_QUEUED; gq[gqn++]=b; }
inline void ndspChnWaveBufClear(int){ for(int i=0;i<gqn;i++) gq[i]->status=NDSP_WBUF_DONE; gqn=0; }
