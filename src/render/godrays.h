#ifndef GODRAYS_H
#define GODRAYS_H

#include "common.h"
#include "render/shadows.h"
#include "world/daynight.h"

// Screen-space volumetric sun shafts.
//
// The world still renders straight to the default (MSAA) framebuffer so the
// existing forward + shadow-map pipeline and 4x MSAA are untouched. After the
// 3D world pass we resolve just the default depth buffer into a single-sample
// depth texture (GL blit), ray-march that view depth through the live sun
// shadow map at half resolution, radially blur the resulting light mask toward
// the sun in a second half-res target, then additively composite it at full
// resolution before the viewmodel/HUD are drawn. When anything is unavailable
// (old driver, shader failure, allocation failure) the game simply keeps the
// old direct draw path.
typedef struct {
    bool available;      // shader programs + GL entry points loaded
    bool targetsOk;      // FBOs match width/height
    bool targetsFailed;  // allocation failed for failW x failH; avoid retry spam
    int  failW, failH;
    int  width, height;
    int  maskW, maskH;

    // Depth-resolve target (GL_DEPTH_COMPONENT24 texture + dummy colour)
    unsigned int depthFbo;
    unsigned int depthTex;
    unsigned int depthDummyTex;

    // Half-resolution ray-march target (RGBA8 colour)
    unsigned int maskFbo;
    unsigned int maskTex;

    // Half-resolution radial-blur target (RGBA8 colour)
    unsigned int blurFbo;
    unsigned int blurTex;

    unsigned int maskProg;
    unsigned int blurProg;
    unsigned int compProg;
    int maskLocs[32];
    int blurLocs[32];
    int compLocs[32];

    int uMaskSceneDepth;
    int uMaskSunShadow;
    int uMaskSunMatrix;
    int uMaskSunDepthRange;
    int uMaskCamPos;
    int uMaskCamFwd;
    int uMaskCamRight;
    int uMaskCamUp;
    int uMaskTanHalf;
    int uMaskAspect;
    int uMaskNear;
    int uMaskFar;
    int uMaskMaskRes;
    int uMaskSteps;
    int uMaskMarchDist;

    int uBlurMask;
    int uBlurRes;
    int uBlurSunUV;

    int uCompMask;
    int uCompRes;
    int uCompIntensity;
    int uCompSunDir;
    int uCompSunColor;
    int uCompCamFwd;
    int uCompCamRight;
    int uCompCamUp;
    int uCompTanHalf;
    int uCompAspect;

    // Raw GL entry points loaded through rlGetProcAddress. We need true
    // 24-bit depth textures (raylib's default depth texture is unsized on
    // desktop GL) and glBlitFramebuffer for the MSAA depth resolve.
    void* glBlitFramebuffer;
    void* glGenTextures;
    void* glBindTexture;
    void* glTexImage2D;
    void* glTexParameteri;
} GodRays;

void GodRays_Init(GodRays* gr);
void GodRays_Unload(GodRays* gr);

// Draws the additive god-ray overlay into the currently bound framebuffer.
// Call after EndMode3D of the world pass and before the viewmodel/HUD.
// enabled carries the persisted setting; quality is the SHADOWS tier (0..3).
bool GodRays_Draw(GodRays* gr, const ShadowMap* shadow, Camera3D camera,
                  const DayNightLighting* sky, int quality, bool enabled,
                  float nearPlane, float farPlane);

#endif
