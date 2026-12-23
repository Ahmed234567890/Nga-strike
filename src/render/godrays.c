#include "render/godrays.h"

#include <string.h>

// ---------------------------------------------------------------------------
// GL constants (avoid linking libGL directly; rlGetProcAddress hands us the
// functions we need from the active GL context)
// ---------------------------------------------------------------------------
#define GR_GL_TEXTURE_2D          0x0DE1
#define GR_GL_TEXTURE_MIN_FILTER  0x2801
#define GR_GL_TEXTURE_MAG_FILTER  0x2800
#define GR_GL_TEXTURE_WRAP_S      0x2802
#define GR_GL_TEXTURE_WRAP_T      0x2803
#define GR_GL_NEAREST             0x2600
#define GR_GL_CLAMP_TO_EDGE       0x812F
#define GR_GL_DEPTH_COMPONENT     0x1902
#define GR_GL_UNSIGNED_INT        0x1405
#define GR_GL_DEPTH_COMPONENT24   0x81A6
#define GR_GL_DEPTH_BUFFER_BIT    0x00000100
#define GR_GL_READ_FRAMEBUFFER    0x8CA8
#define GR_GL_DRAW_FRAMEBUFFER    0x8CA9
#define GR_GL_FRAMEBUFFER         0x8D40

typedef void (*GrBlitFn)(int, int, int, int, int, int, int, int,
                         unsigned int, unsigned int);
typedef void (*GrGenTexFn)(int, unsigned int*);
typedef void (*GrBindTexFn)(unsigned int, unsigned int);
typedef void (*GrTexImage2DFn)(unsigned int, int, int, int, int, int,
                               unsigned int, unsigned int, const void*);
typedef void (*GrTexParamFn)(unsigned int, unsigned int, int);

// ---------------------------------------------------------------------------
// Shaders
// ---------------------------------------------------------------------------
// All three passes draw a full-screen quad whose vertices are already in clip
// space; mvp is the identity uploaded by rlgl. Keeping vertexPosition as the
// only attribute and every other location at -1 matches the shadow-map pass's
// safe batch conventions.
static const char* kGodRayVS =
"#version 330\n"
"layout(location = 0) in vec3 vertexPosition;\n"
"uniform mat4 mvp;\n"
"void main() { gl_Position = mvp*vec4(vertexPosition.xy, 0.0, 1.0); }\n";

// Ray-march each half-resolution pixel's view ray through the sun shadow map.
// Every sample is an air point in world space; when the shadow map says a
// caster is closer to the sun, that point is in shadow. Integrating the lit
// fraction with exponential transmittance gives the visible airlight along the
// eye ray. The integral stops at the stored scene depth so geometry blocks the
// air behind it and near surfaces receive only the short air column in front.
// Phase and sun colour are applied in the composite on the *destination*
// pixel's view direction: the radial blur would otherwise smear the bright
// peak around the sun across the whole screen and wash out the shafts.
static const char* kMaskFS =
"#version 330\n"
"uniform sampler2D sceneDepth;\n"
"uniform sampler2D sunShadowTex;\n"
"uniform mat4 sunMatrix;\n"
"uniform float sunDepthRange;\n"
"uniform vec3 camPos;\n"
"uniform vec3 camFwd;\n"
"uniform vec3 camRight;\n"
"uniform vec3 camUp;\n"
"uniform float tanHalfFov;\n"
"uniform float aspect;\n"
"uniform float nearPlane;\n"
"uniform float farPlane;\n"
"uniform vec2 maskRes;\n"
"uniform int stepCount;\n"
"uniform float marchDist;\n"
"out vec4 fragColor;\n"
"float ign(vec2 p) {\n"
"  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));\n"
"}\n"
"float sunVisAt(vec3 wp) {\n"
"  vec4 lp = sunMatrix*vec4(wp, 1.0);\n"
"  if (lp.w <= 0.0001) return 1.0;\n"
"  vec3 sc = lp.xyz/lp.w*0.5 + 0.5;\n"
"  if (sc.x < 0.0015 || sc.x > 0.9985 || sc.y < 0.0015 ||\n"
"      sc.y > 0.9985 || sc.z <= 0.0 || sc.z >= 1.0) return 1.0;\n"
"  float d = texture(sunShadowTex, sc.xy).r;\n"
"  // Small world-space bias (~0.12 m) so an air sample sitting right on the\n"
"  // surface that casts the shadow does not self-occlude.\n"
"  float bias = 0.12/max(sunDepthRange, 1.0);\n"
"  return (sc.z - bias > d) ? 0.0 : 1.0;\n"
"}\n"
"void main() {\n"
"  vec2 uv = gl_FragCoord.xy/maskRes;\n"
"  float depth = texture(sceneDepth, uv).r;\n"
"  float ndcX = uv.x*2.0 - 1.0;\n"
"  float ndcY = uv.y*2.0 - 1.0;\n"
"  vec3 rayRaw = camFwd + camRight*(ndcX*tanHalfFov*aspect)\n"
"                      + camUp*(ndcY*tanHalfFov);\n"
"  float rayLen = length(rayRaw);\n"
"  // linearZ is the eye-space distance along camFwd, i.e. the parameter t on\n"
"  // rayRaw (whose camFwd component is exactly 1).\n"
"  float ndcZ = depth*2.0 - 1.0;\n"
"  float linearZ = (2.0*nearPlane*farPlane)/\n"
"                  (farPlane + nearPlane - ndcZ*(farPlane - nearPlane));\n"
"  float maxDist = (depth >= 0.99999) ? marchDist\n"
"                                     : min(linearZ, marchDist);\n"
"  maxDist = max(maxDist, 0.05);\n"
"  int nsteps = clamp(stepCount, 1, 32);\n"
"  float dt = maxDist/float(nsteps);\n"
"  float jitter = ign(gl_FragCoord.xy);\n"
"  const float density = 0.018;\n"
"  float air = 0.0;\n"
"  for (int i = 0; i < 32; i++) {\n"
"    if (i >= nsteps) break;\n"
"    float t = (float(i) + jitter)*dt;\n"
"    vec3 wp = camPos + rayRaw*t;\n"
"    float vis = sunVisAt(wp);\n"
"    float s = t*rayLen;\n"
"    // In-scattered fraction: integral of density*T(s)*visibility ds.\n"
"    air += vis * exp(-s*density) * density * dt * rayLen;\n"
"  }\n"
"  // Open sky approaches 1-exp(-density*marchDist) (~0.80); a near surface\n"
"  // only gets its short air column in front.\n"
"  float v = clamp(air, 0.0, 1.0);\n"
"  fragColor = vec4(v, v, v, 1.0);\n"
"}\n";

// Radial blur of the airlight mask toward the sun's screen position. Mask
// values darken along the segment to the sun when a silhouette/occluder lies
// between the destination pixel and the sun, producing soft shafts that fan
// outward from every object. Runs at half resolution and writes a second
// target so the full-res composite only needs one texture fetch per pixel.
static const char* kBlurFS =
"#version 330\n"
"uniform sampler2D maskTex;\n"
"uniform vec2 resolution;\n"
"uniform vec2 sunUV;\n"
"out vec4 fragColor;\n"
"float ign(vec2 p) {\n"
"  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));\n"
"}\n"
"void main() {\n"
"  vec2 uv = gl_FragCoord.xy/resolution;\n"
"  vec2 sun = clamp(sunUV, vec2(0.0), vec2(1.0));\n"
"  vec2 toSun = sun - uv;\n"
"  float jitter = ign(gl_FragCoord.xy + vec2(11.0, 23.0));\n"
"  const int N = 16;\n"
"  float acc = 0.0;\n"
"  float wsum = 0.0;\n"
"  for (int i = 0; i < N; i++) {\n"
"    float f = (float(i) + jitter)/float(N);\n"
"    vec2 p = clamp(uv + toSun*f, vec2(0.001), vec2(0.999));\n"
"    float w = 1.0 - 0.25*f;\n"
"    acc += texture(maskTex, p).r*w;\n"
"    wsum += w;\n"
"  }\n"
"  float v = acc/wsum;\n"
"  fragColor = vec4(v, v, v, 1.0);\n"
"}\n";

// Additive composite. A soft forward-scattering lobe keeps a warm halo close
// to the sun, while its broad isotropic tail leaves the blurred shafts
// readable across the rest of the sky without clipping it to white.
static const char* kCompFS =
"#version 330\n"
"uniform sampler2D maskTex;\n"
"uniform vec2 resolution;\n"
"uniform float intensity;\n"
"uniform vec3 sunDir;\n"
"uniform vec3 sunColor;\n"
"uniform vec3 camFwd;\n"
"uniform vec3 camRight;\n"
"uniform vec3 camUp;\n"
"uniform float tanHalfFov;\n"
"uniform float aspect;\n"
"out vec4 fragColor;\n"
"float ign(vec2 p) {\n"
"  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));\n"
"}\n"
"void main() {\n"
"  vec2 uv = gl_FragCoord.xy/resolution;\n"
"  float air = texture(maskTex, uv).r;\n"
"  float ndcX = uv.x*2.0 - 1.0;\n"
"  float ndcY = uv.y*2.0 - 1.0;\n"
"  vec3 rd = normalize(camFwd + camRight*(ndcX*tanHalfFov*aspect)\n"
"                             + camUp*(ndcY*tanHalfFov));\n"
"  float cosT = clamp(dot(rd, sunDir), -1.0, 1.0);\n"
"  float g = 0.62;\n"
"  float g2 = g*g;\n"
"  float hg = (1.0 - g2)/\n"
"             (4.0*3.14159265*pow(max(1.0 + g2 - 2.0*g*cosT, 0.0001), 1.5));\n"
"  float phase = 0.10 + hg;\n"
"  vec3 col = sunColor * (air*phase*intensity);\n"
"  float d = (ign(gl_FragCoord.xy*1.7) - 0.5)/255.0;\n"
"  fragColor = vec4(max(col + vec3(d), vec3(0.0)), 1.0);\n"
"}\n";

// ---------------------------------------------------------------------------
// Small uniform helpers (program must be active)
// ---------------------------------------------------------------------------
static void SetFloat(int loc, float v) {
    if (loc >= 0) rlSetUniform(loc, &v, RL_SHADER_UNIFORM_FLOAT, 1);
}

static void SetInt(int loc, int v) {
    if (loc >= 0) rlSetUniform(loc, &v, RL_SHADER_UNIFORM_INT, 1);
}

static void SetVec2(int loc, float x, float y) {
    if (loc >= 0) {
        float v[2] = { x, y };
        rlSetUniform(loc, v, RL_SHADER_UNIFORM_VEC2, 1);
    }
}

static void SetVec3(int loc, Vector3 v) {
    if (loc >= 0) {
        float f[3] = { v.x, v.y, v.z };
        rlSetUniform(loc, f, RL_SHADER_UNIFORM_VEC3, 1);
    }
}

static void SetMat4(int loc, Matrix m) {
    if (loc >= 0) rlSetUniformMatrix(loc, m);
}

static void InitLocs(int* locs, unsigned int prog) {
    for (int i = 0; i < 32; i++) locs[i] = -1;
    locs[RL_SHADER_LOC_VERTEX_POSITION] = 0;
    locs[RL_SHADER_LOC_MATRIX_MVP] = rlGetLocationUniform(prog, "mvp");
}

static bool ProgramMvpOk(const int* locs) {
    return locs[RL_SHADER_LOC_MATRIX_MVP] >= 0;
}

static void DrawFullscreenQuad(void) {
    rlBegin(RL_QUADS);
        rlColor4ub(255, 255, 255, 255);
        rlVertex3f(-1.0f, -1.0f, 0.0f);
        rlVertex3f( 1.0f, -1.0f, 0.0f);
        rlVertex3f( 1.0f,  1.0f, 0.0f);
        rlVertex3f(-1.0f,  1.0f, 0.0f);
    rlEnd();
    rlDrawRenderBatchActive();
}

// ---------------------------------------------------------------------------
// Targets
// ---------------------------------------------------------------------------
static void DestroyTargets(GodRays* gr) {
    unsigned int prevFbo = rlGetActiveFramebuffer();
    // rlUnloadFramebuffer deletes the attached depth texture/renderbuffer
    // itself; colour attachments are released explicitly after their FBO.
    if (gr->blurFbo) { rlUnloadFramebuffer(gr->blurFbo); gr->blurFbo = 0; }
    if (gr->blurTex) { rlUnloadTexture(gr->blurTex); gr->blurTex = 0; }
    if (gr->maskFbo) { rlUnloadFramebuffer(gr->maskFbo); gr->maskFbo = 0; }
    if (gr->maskTex) { rlUnloadTexture(gr->maskTex); gr->maskTex = 0; }
    if (gr->depthFbo) { rlUnloadFramebuffer(gr->depthFbo); gr->depthFbo = 0; }
    gr->depthTex = 0; // deleted with depthFbo
    if (gr->depthDummyTex) {
        rlUnloadTexture(gr->depthDummyTex);
        gr->depthDummyTex = 0;
    }
    rlBindFramebuffer(GR_GL_FRAMEBUFFER, prevFbo);
    rlActiveTextureSlot(0);
    gr->targetsOk = false;
    gr->width = gr->height = 0;
    gr->maskW = gr->maskH = 0;
}

static bool CreateColorTarget(int w, int h, unsigned int* outFbo,
                              unsigned int* outTex) {
    *outFbo = 0;
    *outTex = 0;
    unsigned int tex = rlLoadTexture(NULL, w, h,
                                     RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    if (!tex) return false;
    rlTextureParameters(tex, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlTextureParameters(tex, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlTextureParameters(tex, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
    rlTextureParameters(tex, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
    unsigned int fbo = rlLoadFramebuffer();
    if (!fbo) {
        rlUnloadTexture(tex);
        return false;
    }
    rlFramebufferAttach(fbo, tex, RL_ATTACHMENT_COLOR_CHANNEL0,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(fbo)) {
        rlUnloadFramebuffer(fbo);
        rlUnloadTexture(tex);
        return false;
    }
    *outFbo = fbo;
    *outTex = tex;
    return true;
}

static bool CreateDepthTarget(GodRays* gr, int w, int h) {
    GrGenTexFn genTex = (GrGenTexFn)gr->glGenTextures;
    GrBindTexFn bindTex = (GrBindTexFn)gr->glBindTexture;
    GrTexImage2DFn texImage2D = (GrTexImage2DFn)gr->glTexImage2D;
    GrTexParamFn texParam = (GrTexParamFn)gr->glTexParameteri;
    if (!genTex || !bindTex || !texImage2D || !texParam) return false;

    unsigned int depthTex = 0;
    genTex(1, &depthTex);
    if (!depthTex) return false;
    bindTex(GR_GL_TEXTURE_2D, depthTex);
    // Explicit DEPTH_COMPONENT24: raylib's rlLoadTextureDepth uses unsized
    // GL_DEPTH_COMPONENT on desktop, which this driver could not blit into /
    // read back as a sampleable depth attachment.
    texImage2D(GR_GL_TEXTURE_2D, 0, GR_GL_DEPTH_COMPONENT24, w, h, 0,
               GR_GL_DEPTH_COMPONENT, GR_GL_UNSIGNED_INT, NULL);
    texParam(GR_GL_TEXTURE_2D, GR_GL_TEXTURE_MIN_FILTER, GR_GL_NEAREST);
    texParam(GR_GL_TEXTURE_2D, GR_GL_TEXTURE_MAG_FILTER, GR_GL_NEAREST);
    texParam(GR_GL_TEXTURE_2D, GR_GL_TEXTURE_WRAP_S, GR_GL_CLAMP_TO_EDGE);
    texParam(GR_GL_TEXTURE_2D, GR_GL_TEXTURE_WRAP_T, GR_GL_CLAMP_TO_EDGE);
    bindTex(GR_GL_TEXTURE_2D, 0);

    unsigned int dummy = rlLoadTexture(NULL, w, h,
                                       RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    if (!dummy) {
        rlUnloadTexture(depthTex);
        return false;
    }
    unsigned int fbo = rlLoadFramebuffer();
    if (!fbo) {
        rlUnloadTexture(dummy);
        rlUnloadTexture(depthTex);
        return false;
    }
    rlFramebufferAttach(fbo, dummy, RL_ATTACHMENT_COLOR_CHANNEL0,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferAttach(fbo, depthTex, RL_ATTACHMENT_DEPTH,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(fbo)) {
        // depthTex is attached and therefore deleted by rlUnloadFramebuffer.
        rlUnloadFramebuffer(fbo);
        rlUnloadTexture(dummy);
        return false;
    }
    gr->depthFbo = fbo;
    gr->depthTex = depthTex;
    gr->depthDummyTex = dummy;
    return true;
}

static bool EnsureTargets(GodRays* gr, int w, int h) {
    if (gr->targetsOk && gr->width == w && gr->height == h) return true;
    if (gr->targetsFailed && gr->failW == w && gr->failH == h) return false;
    if (gr->width != w || gr->height != h) DestroyTargets(gr);
    if (gr->targetsOk) return true;

    int mw = w/2; if (mw < 1) mw = 1;
    int mh = h/2; if (mh < 1) mh = 1;
    unsigned int prevFbo = rlGetActiveFramebuffer();

    // The world batch should already be flushed by EndMode3D, but make sure no
    // pending default-shader draw can run with our raw texture bindings.
    rlDrawRenderBatchActive();
    rlActiveTextureSlot(0);

    bool depthOk = CreateDepthTarget(gr, w, h);
    bool maskOk = CreateColorTarget(mw, mh, &gr->maskFbo, &gr->maskTex);
    bool blurOk = CreateColorTarget(mw, mh, &gr->blurFbo, &gr->blurTex);

    rlBindFramebuffer(GR_GL_FRAMEBUFFER, prevFbo);
    rlActiveTextureSlot(0);

    if (!depthOk || !maskOk || !blurOk) {
        DestroyTargets(gr);
        gr->targetsFailed = true;
        gr->failW = w;
        gr->failH = h;
        TraceLog(LOG_WARNING, "God rays: render targets unavailable (%dx%d)",
                 w, h);
        return false;
    }

    gr->maskW = mw;
    gr->maskH = mh;
    gr->width = w;
    gr->height = h;
    gr->targetsOk = true;
    gr->targetsFailed = false;
    TraceLog(LOG_INFO, "God rays targets ready: %dx%d depth, %dx%d mask",
             w, h, mw, mh);
    return true;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
void GodRays_Init(GodRays* gr) {
    memset(gr, 0, sizeof(*gr));
    gr->available = false;

    gr->glBlitFramebuffer = rlGetProcAddress("glBlitFramebuffer");
    gr->glGenTextures = rlGetProcAddress("glGenTextures");
    gr->glBindTexture = rlGetProcAddress("glBindTexture");
    gr->glTexImage2D = rlGetProcAddress("glTexImage2D");
    gr->glTexParameteri = rlGetProcAddress("glTexParameteri");
    if (!gr->glBlitFramebuffer || !gr->glGenTextures || !gr->glBindTexture ||
        !gr->glTexImage2D || !gr->glTexParameteri) {
        TraceLog(LOG_WARNING, "God rays disabled: GL entry points unavailable");
        return;
    }

    gr->maskProg = rlLoadShaderProgram(kGodRayVS, kMaskFS);
    gr->blurProg = rlLoadShaderProgram(kGodRayVS, kBlurFS);
    gr->compProg = rlLoadShaderProgram(kGodRayVS, kCompFS);
    if (!gr->maskProg || !gr->blurProg || !gr->compProg) {
        TraceLog(LOG_WARNING, "God rays disabled: shader load failed");
        GodRays_Unload(gr);
        return;
    }
    InitLocs(gr->maskLocs, gr->maskProg);
    InitLocs(gr->blurLocs, gr->blurProg);
    InitLocs(gr->compLocs, gr->compProg);
    if (!ProgramMvpOk(gr->maskLocs) || !ProgramMvpOk(gr->blurLocs) ||
        !ProgramMvpOk(gr->compLocs)) {
        TraceLog(LOG_WARNING, "God rays disabled: vertex uniform missing");
        GodRays_Unload(gr);
        return;
    }

    gr->uMaskSceneDepth = rlGetLocationUniform(gr->maskProg, "sceneDepth");
    gr->uMaskSunShadow = rlGetLocationUniform(gr->maskProg, "sunShadowTex");
    gr->uMaskSunMatrix = rlGetLocationUniform(gr->maskProg, "sunMatrix");
    gr->uMaskSunDepthRange = rlGetLocationUniform(gr->maskProg, "sunDepthRange");
    gr->uMaskCamPos = rlGetLocationUniform(gr->maskProg, "camPos");
    gr->uMaskCamFwd = rlGetLocationUniform(gr->maskProg, "camFwd");
    gr->uMaskCamRight = rlGetLocationUniform(gr->maskProg, "camRight");
    gr->uMaskCamUp = rlGetLocationUniform(gr->maskProg, "camUp");
    gr->uMaskTanHalf = rlGetLocationUniform(gr->maskProg, "tanHalfFov");
    gr->uMaskAspect = rlGetLocationUniform(gr->maskProg, "aspect");
    gr->uMaskNear = rlGetLocationUniform(gr->maskProg, "nearPlane");
    gr->uMaskFar = rlGetLocationUniform(gr->maskProg, "farPlane");
    gr->uMaskMaskRes = rlGetLocationUniform(gr->maskProg, "maskRes");
    gr->uMaskSteps = rlGetLocationUniform(gr->maskProg, "stepCount");
    gr->uMaskMarchDist = rlGetLocationUniform(gr->maskProg, "marchDist");

    gr->uBlurMask = rlGetLocationUniform(gr->blurProg, "maskTex");
    gr->uBlurRes = rlGetLocationUniform(gr->blurProg, "resolution");
    gr->uBlurSunUV = rlGetLocationUniform(gr->blurProg, "sunUV");

    gr->uCompMask = rlGetLocationUniform(gr->compProg, "maskTex");
    gr->uCompRes = rlGetLocationUniform(gr->compProg, "resolution");
    gr->uCompIntensity = rlGetLocationUniform(gr->compProg, "intensity");
    gr->uCompSunDir = rlGetLocationUniform(gr->compProg, "sunDir");
    gr->uCompSunColor = rlGetLocationUniform(gr->compProg, "sunColor");
    gr->uCompCamFwd = rlGetLocationUniform(gr->compProg, "camFwd");
    gr->uCompCamRight = rlGetLocationUniform(gr->compProg, "camRight");
    gr->uCompCamUp = rlGetLocationUniform(gr->compProg, "camUp");
    gr->uCompTanHalf = rlGetLocationUniform(gr->compProg, "tanHalfFov");
    gr->uCompAspect = rlGetLocationUniform(gr->compProg, "aspect");

    if (gr->uMaskSceneDepth < 0 || gr->uMaskSunShadow < 0 ||
        gr->uMaskSunMatrix < 0 || gr->uMaskSunDepthRange < 0 ||
        gr->uMaskCamPos < 0 || gr->uMaskCamFwd < 0 ||
        gr->uMaskCamRight < 0 || gr->uMaskCamUp < 0 ||
        gr->uMaskTanHalf < 0 || gr->uMaskAspect < 0 ||
        gr->uMaskNear < 0 || gr->uMaskFar < 0 ||
        gr->uMaskMaskRes < 0 || gr->uMaskSteps < 0 ||
        gr->uMaskMarchDist < 0 ||
        gr->uBlurMask < 0 || gr->uBlurRes < 0 || gr->uBlurSunUV < 0 ||
        gr->uCompMask < 0 || gr->uCompRes < 0 ||
        gr->uCompIntensity < 0 || gr->uCompSunDir < 0 ||
        gr->uCompSunColor < 0 || gr->uCompCamFwd < 0 ||
        gr->uCompCamRight < 0 || gr->uCompCamUp < 0 ||
        gr->uCompTanHalf < 0 || gr->uCompAspect < 0) {
        TraceLog(LOG_WARNING, "God rays disabled: shader uniforms missing");
        GodRays_Unload(gr);
        return;
    }

    gr->available = true;
    TraceLog(LOG_INFO, "God rays ready: half-res sun-shadow raymarch + radial blur");
}

void GodRays_Unload(GodRays* gr) {
    if (!gr) return;
    DestroyTargets(gr);
    if (gr->maskProg) { rlUnloadShaderProgram(gr->maskProg); gr->maskProg = 0; }
    if (gr->blurProg) { rlUnloadShaderProgram(gr->blurProg); gr->blurProg = 0; }
    if (gr->compProg) { rlUnloadShaderProgram(gr->compProg); gr->compProg = 0; }
    gr->available = false;
}

bool GodRays_Draw(GodRays* gr, const ShadowMap* shadow, Camera3D camera,
                  const DayNightLighting* sky, int quality, bool enabled,
                  float nearPlane, float farPlane) {
    if (!gr || !gr->available || !enabled) return false;
    if (!shadow || !shadow->sunAvailable || !shadow->sunDepthTex) return false;
    if (!sky || sky->moon) return false;

    int w = GetScreenWidth(), h = GetScreenHeight();
    if (w < 8 || h < 8) return false;

    Vector3 fwd = Vector3Subtract(camera.target, camera.position);
    if (Vector3LengthSqr(fwd) < 1e-8f) return false;
    fwd = Vector3Normalize(fwd);
    Vector3 right = Vector3CrossProduct(fwd, camera.up);
    if (Vector3LengthSqr(right) < 1e-8f) right = (Vector3){ 1, 0, 0 };
    right = Vector3Normalize(right);
    Vector3 up = Vector3CrossProduct(right, fwd);

    // Fade out at night (the active light is the moon), when the real sun is
    // below the horizon, and when looking away from it. Warm low sun gets the
    // strongest shafts through the sunGlow term.
    float facingDot = Vector3DotProduct(fwd, sky->glowDir);
    float facing = ClampF((facingDot - 0.02f) / 0.45f, 0.0f, 1.0f);
    if (facing <= 0.001f) return false;
    float day = 1.0f - ClampF(sky->night * 1.15f, 0.0f, 1.0f);
    float above = ClampF((sky->glowDir.y + 0.04f) * 9.0f, 0.0f, 1.0f);
    float fade = day * day * above * (0.40f + 0.60f * sky->sunGlow);
    fade *= facing;
    if (fade <= 0.002f) return false;

    float aspect = (float)w / (float)h;
    float tanHalf = tanf(camera.fovy * 0.5f * DEG2RAD);
    if (tanHalf < 0.05f) tanHalf = 0.05f;
    float nearP = nearPlane > 0.001f ? nearPlane : 0.08f;
    float farP = farPlane > nearP * 2.0f ? farPlane : 400.0f;

    float sunUVx = 0.5f, sunUVy = 0.5f;
    float zf = Vector3DotProduct(sky->glowDir, fwd);
    if (zf > 0.001f) {
        float nx = Vector3DotProduct(sky->glowDir, right) /
                   (zf * tanHalf * aspect);
        float ny = Vector3DotProduct(sky->glowDir, up) / (zf * tanHalf);
        sunUVx = nx * 0.5f + 0.5f;
        sunUVy = ny * 0.5f + 0.5f;
    }
    // Keep the fan attached to a visible sun; fade a halo from a sun well
    // outside the frame so the screen edge does not light up by itself.
    float edgeX = sunUVx < 1.0f - sunUVx ? sunUVx : 1.0f - sunUVx;
    float edgeY = sunUVy < 1.0f - sunUVy ? sunUVy : 1.0f - sunUVy;
    float edgeMargin = edgeX < edgeY ? edgeX : edgeY;
    float edgeFade = ClampF((edgeMargin + 0.18f) / 0.20f, 0.0f, 1.0f);
    fade *= edgeFade;
    if (fade <= 0.002f) return false;

    if (!EnsureTargets(gr, w, h)) return false;

    unsigned int prevFbo = rlGetActiveFramebuffer();
    Matrix oldView = rlGetMatrixModelview();
    Matrix oldProj = rlGetMatrixProjection();
    int q = quality;
    if (q < 0) q = 0;
    if (q > 3) q = 3;
    int steps = 12 + q * 2; // LOW 14, HIGH 16, ULTRA 18 with jitter + blur

    GrBlitFn blit = (GrBlitFn)gr->glBlitFramebuffer;

    // Make sure every queued world draw has executed before reading depth.
    rlDrawRenderBatchActive();
    rlBindFramebuffer(GR_GL_READ_FRAMEBUFFER, prevFbo);
    rlBindFramebuffer(GR_GL_DRAW_FRAMEBUFFER, gr->depthFbo);
    blit(0, 0, w, h, 0, 0, w, h, GR_GL_DEPTH_BUFFER_BIT, GR_GL_NEAREST);
    rlBindFramebuffer(GR_GL_FRAMEBUFFER, prevFbo);

    rlSetMatrixModelview(MatrixIdentity());
    rlSetMatrixProjection(MatrixIdentity());
    rlDisableDepthTest();
    rlDisableDepthMask();
    rlDisableColorBlend();

    // ---- half-res ray march ----
    rlEnableFramebuffer(gr->maskFbo);
    rlViewport(0, 0, gr->maskW, gr->maskH);
    rlClearColor(0, 0, 0, 0);
    rlClearScreenBuffers();
    rlSetShader(gr->maskProg, gr->maskLocs);
    rlEnableShader(gr->maskProg);
    SetMat4(gr->uMaskSunMatrix, shadow->sunVP);
    SetFloat(gr->uMaskSunDepthRange, shadow->sunDepthRange);
    SetVec3(gr->uMaskCamPos, camera.position);
    SetVec3(gr->uMaskCamFwd, fwd);
    SetVec3(gr->uMaskCamRight, right);
    SetVec3(gr->uMaskCamUp, up);
    SetFloat(gr->uMaskTanHalf, tanHalf);
    SetFloat(gr->uMaskAspect, aspect);
    SetFloat(gr->uMaskNear, nearP);
    SetFloat(gr->uMaskFar, farP);
    SetVec2(gr->uMaskMaskRes, (float)gr->maskW, (float)gr->maskH);
    SetInt(gr->uMaskSteps, steps);
    SetFloat(gr->uMaskMarchDist, 90.0f);
    rlSetUniformSampler(gr->uMaskSceneDepth, gr->depthTex);
    rlSetUniformSampler(gr->uMaskSunShadow, shadow->sunDepthTex);
    DrawFullscreenQuad();

    // ---- half-res radial blur toward the sun ----
    rlEnableFramebuffer(gr->blurFbo);
    rlViewport(0, 0, gr->maskW, gr->maskH);
    rlSetShader(gr->blurProg, gr->blurLocs);
    rlEnableShader(gr->blurProg);
    SetVec2(gr->uBlurRes, (float)gr->maskW, (float)gr->maskH);
    SetVec2(gr->uBlurSunUV, sunUVx, sunUVy);
    rlSetUniformSampler(gr->uBlurMask, gr->maskTex);
    DrawFullscreenQuad();

    // ---- full-res additive composite ----
    rlEnableFramebuffer(prevFbo);
    rlViewport(0, 0, w, h);
    rlEnableColorBlend();
    rlSetBlendMode(RL_BLEND_ADDITIVE);
    rlSetShader(gr->compProg, gr->compLocs);
    rlEnableShader(gr->compProg);
    SetVec2(gr->uCompRes, (float)w, (float)h);
    SetFloat(gr->uCompIntensity, 0.24f * fade);
    SetVec3(gr->uCompSunDir, sky->glowDir);
    SetVec3(gr->uCompSunColor, sky->sunColor);
    SetVec3(gr->uCompCamFwd, fwd);
    SetVec3(gr->uCompCamRight, right);
    SetVec3(gr->uCompCamUp, up);
    SetFloat(gr->uCompTanHalf, tanHalf);
    SetFloat(gr->uCompAspect, aspect);
    rlSetUniformSampler(gr->uCompMask, gr->blurTex);
    DrawFullscreenQuad();

    // Restore raylib's default 2D/3D state for the viewmodel and HUD.
    rlDisableShader();
    rlSetShader(rlGetShaderIdDefault(), rlGetShaderLocsDefault());
    rlActiveTextureSlot(0);
    rlEnableFramebuffer(prevFbo);
    rlViewport(0, 0, w, h);
    rlEnableColorBlend();
    rlSetBlendMode(RL_BLEND_ALPHA);
    rlEnableDepthMask();
    rlDisableDepthTest();
    rlSetMatrixModelview(oldView);
    rlSetMatrixProjection(oldProj);
    return true;
}
