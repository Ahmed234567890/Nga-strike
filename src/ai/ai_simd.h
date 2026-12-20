#ifndef AI_SIMD_H
#define AI_SIMD_H

#include <stdbool.h>
#include <stdint.h>

// Vectorised bot-brain scoring.
//
// Every bot ranks its possible targets with a small integer dot product: eight
// unsigned features (distance bucket, visibility, view cone, wound level,
// target motion, air state, ...) against per-role signed weights. That is
// exactly the shape AVX-512 VNNI's vpdpbusd instruction accelerates, and AVX2
// can do the same with vpmaddubsw + vpmaddwd. The kernels are selected at
// runtime from src/core/cpu.c; a scalar reference implementation is always
// present and is used by the tests to verify bit-exact results.

#define AI_SIMD_FEATURES 8
#define AI_SIMD_MAX_TARGETS 64

typedef enum {
    AI_SIMD_SCALAR = 0,
    AI_SIMD_AVX2,
    AI_SIMD_AVX512_VNNI,
    AI_SIMD_PATH_COUNT
} AISimdPath;

void AI_SimdInit(void);
AISimdPath AI_SimdBestPath(void);
bool AI_SimdPathAvailable(AISimdPath path);
const char* AI_SimdPathName(AISimdPath path);

// Scores `count` feature vectors. `features[i]` holds AI_SIMD_FEATURES unsigned
// bytes, `weights` the signed per-feature weights. Writes one int32 score per
// target and returns the number written. Falls back to scalar for unsupported
// paths. Set NGA_FORCE_SCALAR=1 to force the reference path.
int AI_ScoreTargets(const uint8_t features[][AI_SIMD_FEATURES], int count,
                    const int8_t weights[AI_SIMD_FEATURES], int32_t* scores);

int AI_ScoreTargetsWithPath(AISimdPath path,
                           const uint8_t features[][AI_SIMD_FEATURES], int count,
                           const int8_t weights[AI_SIMD_FEATURES], int32_t* scores);

#endif
