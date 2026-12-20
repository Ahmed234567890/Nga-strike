#include "core/cpu.h"

#include <stdio.h>
#include <string.h>

// The binary targets baseline x86-64, so nothing here may execute an
// instruction set that the running CPU does not advertise. GCC/Clang expose
// __builtin_cpu_supports, which also accounts for OS support (XSAVE state) and
// therefore matches what the AVX-512 code paths can actually execute.
#if (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#define CPU_X86_BUILTINS 1
#else
#define CPU_X86_BUILTINS 0
#endif

static CpuInfo g_cpu;

static void Cpu_AddFeature(CpuInfo* c, bool present, const char* name) {
    if (!present) return;
    if (c->features[0]) strncat(c->features, " ", sizeof(c->features) - strlen(c->features) - 1);
    strncat(c->features, name, sizeof(c->features) - strlen(c->features) - 1);
}

void Cpu_Init(void) {
    if (g_cpu.initialized) return;
    memset(&g_cpu, 0, sizeof(g_cpu));
#if CPU_X86_BUILTINS
    __builtin_cpu_init();
    g_cpu.sse2      = __builtin_cpu_supports("sse2") != 0;
    g_cpu.sse41     = __builtin_cpu_supports("sse4.1") != 0;
    g_cpu.avx       = __builtin_cpu_supports("avx") != 0;
    g_cpu.avx2      = __builtin_cpu_supports("avx2") != 0;
    g_cpu.fma       = __builtin_cpu_supports("fma") != 0;
    g_cpu.avx512f   = __builtin_cpu_supports("avx512f") != 0;
    g_cpu.avx512bw  = __builtin_cpu_supports("avx512bw") != 0;
    g_cpu.avx512vl  = __builtin_cpu_supports("avx512vl") != 0;
    g_cpu.avx512vnni = __builtin_cpu_supports("avx512vnni") != 0;
#endif
    Cpu_AddFeature(&g_cpu, g_cpu.sse2, "SSE2");
    Cpu_AddFeature(&g_cpu, g_cpu.sse41, "SSE4.1");
    Cpu_AddFeature(&g_cpu, g_cpu.avx, "AVX");
    Cpu_AddFeature(&g_cpu, g_cpu.avx2, "AVX2");
    Cpu_AddFeature(&g_cpu, g_cpu.fma, "FMA");
    Cpu_AddFeature(&g_cpu, g_cpu.avx512f, "AVX-512F");
    Cpu_AddFeature(&g_cpu, g_cpu.avx512bw, "AVX-512BW");
    Cpu_AddFeature(&g_cpu, g_cpu.avx512vl, "AVX-512VL");
    Cpu_AddFeature(&g_cpu, g_cpu.avx512vnni, "AVX-512VNNI");
    if (!g_cpu.features[0]) snprintf(g_cpu.features, sizeof(g_cpu.features), "baseline");
    g_cpu.initialized = true;
}

const CpuInfo* Cpu_Get(void) {
    Cpu_Init();
    return &g_cpu;
}

bool Cpu_HasAVX2(void) { return Cpu_Get()->avx2; }
bool Cpu_HasAVX512F(void) { return Cpu_Get()->avx512f; }
bool Cpu_HasAVX512VNNI(void) { return Cpu_Get()->avx512vnni; }
const char* Cpu_FeatureSummary(void) { return Cpu_Get()->features; }
