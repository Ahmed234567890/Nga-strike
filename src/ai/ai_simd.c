#include "ai/ai_simd.h"
#include "core/cpu.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#if (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#define AI_SIMD_X86 1
#include <immintrin.h>
#else
#define AI_SIMD_X86 0
#endif

// One SIMD iteration scores 16 targets: four feature bytes per target fill one
// 512-bit register (16 dwords), and a matching register repeats the four
// weights. vpdpbusd then performs 64 byte MACs at once.
#define AI_CHUNK 16
#define AI_PLANE_BYTES (AI_CHUNK * 4)

static AISimdPath g_best = AI_SIMD_SCALAR;
static bool g_ready = false;

void AI_SimdInit(void) {
    if (g_ready) return;
    Cpu_Init();
    g_best = AI_SIMD_SCALAR;
#if AI_SIMD_X86
    if (Cpu_HasAVX2()) g_best = AI_SIMD_AVX2;
    if (Cpu_HasAVX512F() && Cpu_HasAVX512VNNI()) g_best = AI_SIMD_AVX512_VNNI;
#endif
    const char* force = getenv("NGA_FORCE_SCALAR");
    if (force && force[0] && force[0] != '0') g_best = AI_SIMD_SCALAR;
    g_ready = true;
}

AISimdPath AI_SimdBestPath(void) {
    AI_SimdInit();
    return g_best;
}

bool AI_SimdPathAvailable(AISimdPath path) {
    AI_SimdInit();
    switch (path) {
    case AI_SIMD_SCALAR: return true;
    case AI_SIMD_AVX2: return g_best >= AI_SIMD_AVX2;
    case AI_SIMD_AVX512_VNNI: return g_best == AI_SIMD_AVX512_VNNI;
    default: return false;
    }
}

const char* AI_SimdPathName(AISimdPath path) {
    switch (path) {
    case AI_SIMD_AVX2: return "AVX2";
    case AI_SIMD_AVX512_VNNI: return "AVX-512 VNNI";
    default: return "scalar";
    }
}

// ---- shared plane packing ------------------------------------------------
// The kernels consume feature planes: plane A is feature 0..3 of every target,
// plane B feature 4..7, four bytes per target. Packing is scalar work shared by
// every path so the results are comparable (and bit-exact).
static void pack_chunk(const uint8_t features[][AI_SIMD_FEATURES], int count, int base,
                       uint8_t* pa, uint8_t* pb) {
    memset(pa, 0, AI_PLANE_BYTES);
    memset(pb, 0, AI_PLANE_BYTES);
    int n = count - base;
    if (n > AI_CHUNK) n = AI_CHUNK;
    for (int t = 0; t < n; t++) {
        const uint8_t* f = features[base + t];
        memcpy(pa + t * 4, f, 4);
        memcpy(pb + t * 4, f + 4, 4);
    }
}

static void pack_weights(const int8_t weights[AI_SIMD_FEATURES],
                         int8_t* wa, int8_t* wb) {
    for (int t = 0; t < AI_CHUNK; t++) {
        memcpy(wa + t * 4, weights, 4);
        memcpy(wb + t * 4, weights + 4, 4);
    }
}

// ---- scalar reference ----------------------------------------------------
static int score_scalar(const uint8_t features[][AI_SIMD_FEATURES], int count,
                        const int8_t weights[AI_SIMD_FEATURES], int32_t* scores) {
    for (int i = 0; i < count; i++) {
        int32_t s = 0;
        for (int k = 0; k < AI_SIMD_FEATURES; k++)
            s += (int32_t)features[i][k] * (int32_t)weights[k];
        scores[i] = s;
    }
    return count;
}

#if AI_SIMD_X86

// ---- AVX2: vpmaddubsw (u8 x s8 pair sums) + vpmaddwd ------------------------
// vpmaddubsw saturates its 16-bit pair sums, so each weight is split in halves
// (w = hi + lo, both in [-64, 63]) and the two partial dots are widened and
// added in 32-bit. That keeps the AVX2 path bit-exact for every int8 weight.
static void pack_weights_split(const int8_t weights[AI_SIMD_FEATURES],
                               int8_t* ha, int8_t* la, int8_t* hb, int8_t* lb) {
    int8_t wh[AI_SIMD_FEATURES], wl[AI_SIMD_FEATURES];
    for (int k = 0; k < AI_SIMD_FEATURES; k++) {
        wh[k] = (int8_t)(weights[k] / 2);
        wl[k] = (int8_t)(weights[k] - wh[k]);
    }
    for (int t = 0; t < AI_CHUNK; t++) {
        memcpy(ha + t * 4, wh, 4);
        memcpy(la + t * 4, wl, 4);
        memcpy(hb + t * 4, wh + 4, 4);
        memcpy(lb + t * 4, wl + 4, 4);
    }
}

__attribute__((target("avx2")))
static int score_avx2(const uint8_t features[][AI_SIMD_FEATURES], int count,
                      const int8_t weights[AI_SIMD_FEATURES], int32_t* scores) {
    uint8_t pa[AI_PLANE_BYTES] __attribute__((aligned(32)));
    uint8_t pb[AI_PLANE_BYTES] __attribute__((aligned(32)));
    int8_t ha[AI_PLANE_BYTES] __attribute__((aligned(32)));
    int8_t la[AI_PLANE_BYTES] __attribute__((aligned(32)));
    int8_t hb[AI_PLANE_BYTES] __attribute__((aligned(32)));
    int8_t lb[AI_PLANE_BYTES] __attribute__((aligned(32)));
    pack_weights_split(weights, ha, la, hb, lb);
    const __m256i ones = _mm256_set1_epi16(1);
    for (int base = 0; base < count; base += AI_CHUNK) {
        pack_chunk(features, count, base, pa, pb);
        int n = count - base;
        if (n > AI_CHUNK) n = AI_CHUNK;
        for (int half = 0; half < 2; half++) {
            int off = half * 32;
            __m256i fa = _mm256_load_si256((const __m256i*)(pa + off));
            __m256i fb = _mm256_load_si256((const __m256i*)(pb + off));
            __m256i vha = _mm256_load_si256((const __m256i*)(ha + off));
            __m256i vla = _mm256_load_si256((const __m256i*)(la + off));
            __m256i vhb = _mm256_load_si256((const __m256i*)(hb + off));
            __m256i vlb = _mm256_load_si256((const __m256i*)(lb + off));
            __m256i s = _mm256_add_epi32(
                _mm256_madd_epi16(_mm256_maddubs_epi16(fa, vha), ones),
                _mm256_madd_epi16(_mm256_maddubs_epi16(fa, vla), ones));
            s = _mm256_add_epi32(s, _mm256_add_epi32(
                _mm256_madd_epi16(_mm256_maddubs_epi16(fb, vhb), ones),
                _mm256_madd_epi16(_mm256_maddubs_epi16(fb, vlb), ones)));
            int rem = n - half * 8;
            if (rem > 0) {
                if (rem >= 8) {
                    _mm256_storeu_si256((__m256i*)(scores + base + half * 8), s);
                } else {
                    int32_t tmp[8];
                    _mm256_storeu_si256((__m256i*)tmp, s);
                    memcpy(scores + base + half * 8, tmp, (size_t)rem * sizeof(int32_t));
                }
            }
        }
    }
    return count;
}

// ---- AVX-512 VNNI: vpdpbusd accumulates 4 byte products per dword ----------
__attribute__((target("avx512f,avx512bw,avx512vl,avx512vnni")))
static int score_vnni(const uint8_t features[][AI_SIMD_FEATURES], int count,
                      const int8_t weights[AI_SIMD_FEATURES], int32_t* scores) {
    uint8_t pa[AI_PLANE_BYTES] __attribute__((aligned(64)));
    uint8_t pb[AI_PLANE_BYTES] __attribute__((aligned(64)));
    int8_t wa[AI_PLANE_BYTES] __attribute__((aligned(64)));
    int8_t wb[AI_PLANE_BYTES] __attribute__((aligned(64)));
    pack_weights(weights, wa, wb);
    __m512i va = _mm512_load_si512((const void*)wa);
    __m512i vb = _mm512_load_si512((const void*)wb);
    for (int base = 0; base < count; base += AI_CHUNK) {
        pack_chunk(features, count, base, pa, pb);
        __m512i acc = _mm512_setzero_si512();
        acc = _mm512_dpbusd_epi32(acc, _mm512_load_si512((const void*)pa), va);
        acc = _mm512_dpbusd_epi32(acc, _mm512_load_si512((const void*)pb), vb);
        int n = count - base;
        if (n >= AI_CHUNK) {
            _mm512_storeu_si512((void*)(scores + base), acc);
        } else {
            int32_t tmp[AI_CHUNK] __attribute__((aligned(64)));
            _mm512_store_si512((void*)tmp, acc);
            memcpy(scores + base, tmp, (size_t)n * sizeof(int32_t));
        }
    }
    return count;
}

#endif // AI_SIMD_X86

int AI_ScoreTargetsWithPath(AISimdPath path,
                            const uint8_t features[][AI_SIMD_FEATURES], int count,
                            const int8_t weights[AI_SIMD_FEATURES], int32_t* scores) {
    if (count <= 0) return 0;
    if (!features || !weights || !scores) return 0;
    AI_SimdInit();
#if AI_SIMD_X86
    if (path == AI_SIMD_AVX512_VNNI && AI_SimdPathAvailable(AI_SIMD_AVX512_VNNI))
        return score_vnni(features, count, weights, scores);
    if (path == AI_SIMD_AVX2 && AI_SimdPathAvailable(AI_SIMD_AVX2))
        return score_avx2(features, count, weights, scores);
#else
    (void)path;
#endif
    return score_scalar(features, count, weights, scores);
}

int AI_ScoreTargets(const uint8_t features[][AI_SIMD_FEATURES], int count,
                    const int8_t weights[AI_SIMD_FEATURES], int32_t* scores) {
    return AI_ScoreTargetsWithPath(AI_SimdBestPath(), features, count, weights, scores);
}
