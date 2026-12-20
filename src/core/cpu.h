#ifndef CPU_H
#define CPU_H

#include <stdbool.h>

// Runtime CPU feature detection. The game is built for a generic x86-64
// baseline, so every optional instruction set (AVX2, AVX-512, VNNI, ...) must
// be probed at runtime before use. Cpu_Init is idempotent and safe to call
// from any subsystem; the result is cached.
typedef struct {
    bool initialized;
    bool sse2;
    bool sse41;
    bool avx;
    bool avx2;
    bool fma;
    bool avx512f;
    bool avx512bw;
    bool avx512vl;
    bool avx512vnni;
    char features[160];  // compact human-readable list, e.g. "AVX2 FMA AVX-512F ..."
} CpuInfo;

void Cpu_Init(void);
const CpuInfo* Cpu_Get(void);

bool Cpu_HasAVX2(void);
bool Cpu_HasAVX512F(void);
bool Cpu_HasAVX512VNNI(void);

// Feature summary for logs / the settings screen ("AVX2 FMA AVX-512F VNNI").
const char* Cpu_FeatureSummary(void);

#endif
