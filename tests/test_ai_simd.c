#include "ai/ai_simd.h"
#include "core/cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Verifies that every SIMD scoring path is bit-exact with the scalar reference
// and reports the runtime dispatch decision. Runs on any x86-64 CPU: paths the
// hardware does not support are skipped, the scalar path is always tested.

static int failures;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static unsigned rngState = 0x12345678u;
static unsigned Rng(void) {
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return rngState;
}

static void TestDispatch(void) {
    Cpu_Init();
    AI_SimdInit();
    AISimdPath best = AI_SimdBestPath();
    const char* force = getenv("NGA_FORCE_SCALAR");
    bool forced = force && force[0] && force[0] != '0';
    printf("test_ai_simd: cpu features: %s\n", Cpu_FeatureSummary());
    printf("test_ai_simd: best scoring path: %s%s\n", AI_SimdPathName(best),
           forced ? " (forced)" : "");
    CHECK(Cpu_FeatureSummary()[0] != '\0', "empty CPU feature summary");
    CHECK(AI_SimdPathAvailable(AI_SIMD_SCALAR), "scalar path must always exist");
    CHECK(best >= AI_SIMD_SCALAR && best < AI_SIMD_PATH_COUNT, "bad best path");
    if (forced) CHECK(best == AI_SIMD_SCALAR, "NGA_FORCE_SCALAR did not force scalar");
    else if (Cpu_HasAVX512VNNI()) CHECK(best == AI_SIMD_AVX512_VNNI,
                                      "VNNI CPU did not select the VNNI path");
    else if (Cpu_HasAVX2()) CHECK(best == AI_SIMD_AVX2,
                                 "AVX2 CPU did not select the AVX2 path");
}

static void TestAgainstScalar(void) {
    static uint8_t features[96][AI_SIMD_FEATURES];
    static int32_t ref[96], got[96];
    int8_t weights[AI_SIMD_FEATURES];
    const int counts[] = { 0, 1, 3, 7, 8, 15, 16, 17, 31, 33, 64, 65, 96 };
    for (unsigned c = 0; c < sizeof(counts) / sizeof(counts[0]); c++) {
        int n = counts[c];
        for (int i = 0; i < 96; i++)
            for (int k = 0; k < AI_SIMD_FEATURES; k++)
                features[i][k] = (uint8_t)(Rng() & 0xff);
        for (int k = 0; k < AI_SIMD_FEATURES; k++)
            weights[k] = (int8_t)((int)(Rng() % 201) - 100);

        int rn = AI_ScoreTargetsWithPath(AI_SIMD_SCALAR, features, n, weights, ref);
        CHECK(rn == n, "scalar scored %d of %d", rn, n);
        for (int p = 0; p < AI_SIMD_PATH_COUNT; p++) {
            if (!AI_SimdPathAvailable((AISimdPath)p)) continue;
            memset(got, 0x5a, sizeof(got));
            int gn = AI_ScoreTargetsWithPath((AISimdPath)p, features, n, weights, got);
            CHECK(gn == n, "%s scored %d of %d", AI_SimdPathName((AISimdPath)p), gn, n);
            for (int i = 0; i < n; i++)
                CHECK(got[i] == ref[i], "%s mismatch at n=%d i=%d: %d != %d",
                      AI_SimdPathName((AISimdPath)p), n, i, got[i], ref[i]);
        }
    }
    printf("test_ai_simd: all available paths match the scalar reference\n");
}

static void TestEdgeCases(void) {
    int8_t w[AI_SIMD_FEATURES] = { 0 };
    uint8_t f[2][AI_SIMD_FEATURES] = { { 0 } };
    int32_t s[2] = { 7, 7 };
    CHECK(AI_ScoreTargets(f, 0, w, s) == 0, "zero targets should score nothing");
    CHECK(AI_ScoreTargets(f, -5, w, s) == 0, "negative count should score nothing");
    CHECK(AI_ScoreTargets(NULL, 2, w, s) == 0, "null features should be rejected");
    CHECK(AI_ScoreTargets(f, 2, NULL, s) == 0, "null weights should be rejected");
    CHECK(AI_ScoreTargets(f, 2, w, NULL) == 0, "null output should be rejected");
    int8_t wneg[AI_SIMD_FEATURES] = { -128, -128, -128, -128, -128, -128, -128, -128 };
    uint8_t fmax[1][AI_SIMD_FEATURES] = { { 255, 255, 255, 255, 255, 255, 255, 255 } };
    AI_ScoreTargets(fmax, 1, wneg, s);
    CHECK(s[0] == 8 * 255 * -128, "extreme weights overflowed: %d", s[0]);
    printf("test_ai_simd: edge cases (empty, null, extreme weights) OK\n");
}

static double NowSeconds(void) {
    return (double)clock() / (double)CLOCKS_PER_SEC;
}

static void Benchmark(void) {
    enum { N = 1 << 18 };
    static uint8_t features[N][AI_SIMD_FEATURES];
    static int32_t scores[N];
    int8_t weights[AI_SIMD_FEATURES] = { -2, 100, 20, 8, -6, -10, 0, 0 };
    for (int i = 0; i < N; i++)
        for (int k = 0; k < AI_SIMD_FEATURES; k++)
            features[i][k] = (uint8_t)(Rng() & 0xff);

    AISimdPath best = AI_SimdBestPath();
    double t0 = NowSeconds();
    for (int rep = 0; rep < 8; rep++) AI_ScoreTargetsWithPath(AI_SIMD_SCALAR, features, N, weights, scores);
    double t1 = NowSeconds();
    for (int rep = 0; rep < 8; rep++) AI_ScoreTargetsWithPath(best, features, N, weights, scores);
    double t2 = NowSeconds();
    double scalarMt = (8.0 * N) / ((t1 - t0) * 1e6);
    double bestMt = (8.0 * N) / ((t2 - t1) * 1e6);
    printf("test_ai_simd: throughput scalar %.1f Mt/s, %s %.1f Mt/s (%.2fx)\n",
           scalarMt, AI_SimdPathName(best), bestMt,
           scalarMt > 0.0 ? bestMt / scalarMt : 0.0);
}

int main(void) {
    TestDispatch();
    TestAgainstScalar();
    TestEdgeCases();
    Benchmark();
    if (failures) {
        fprintf(stderr, "test_ai_simd: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_ai_simd: runtime dispatch and bit-exact SIMD scoring OK\n");
    return 0;
}
