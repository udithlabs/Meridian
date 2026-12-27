// Purpose: Incense Focus blind-focus mode with verbatim zlollo/realistic-webgl-smoke GPU smoke and Direct2D stick/UI.
// Owns: dynamic OpenGL 3.3 offscreen smoke FBO, PBO readback to gfx::Bitmap, stick/ember/ash/UI drawing, and singing-bowl chime.
// Depends on: scene.h (App, gfx::Gfx), Windows GDI/WGL (loaded dynamically from opengl32.dll), winmm.
// Do not put here: Focus Studio UI, settings.ini serialization, or global window message routing.
// Credits: zlollo/realistic-webgl-smoke (MIT, Lorenzo Fatto Offidani) and ashima/webgl-noise (MIT, Ashima Arts / Stefan Gustavson).
#pragma once
#include "scene.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <mmsystem.h>
#endif

namespace app {

namespace incense_detail {

using namespace gfx;

constexpr float kPi = 3.14159265358979323846f;

template <typename T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstepF(float e0, float e1, float x) {
    float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.f - 2.f * t);
}
inline float easeOutCubic(float t) { t = clamp01(t); float u = 1.f - t; return 1.f - u * u * u; }

inline uint32_t hashU32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
inline float hashF(uint32_t x) { return (float)(hashU32(x) & 0x00FFFFFFu) / 16777215.f; }

// Exact Mulberry32 PRNG from zlollo/realistic-webgl-smoke
struct Mulberry32 {
    uint32_t state = 23817u;
    explicit Mulberry32(uint32_t s = 23817u) : state(s) {}
    float next() {
        state += 0x6d2b79f5u;
        uint32_t v = state;
        v = (v ^ (v >> 15)) * (v | 1u);
        v ^= v + (v ^ (v >> 7)) * (v | 61u);
        return (float)(v ^ (v >> 14)) / 4294967296.f;
    }
};

struct PresetChip { const wchar_t* label; int seconds; };
static constexpr PresetChip kPresets[] = {
    {L"30s",  30},
    {L"1m",   60},
    {L"5m",   5 * 60},
    {L"15m",  15 * 60},
    {L"25m",  25 * 60},
    {L"45m",  45 * 60},
    {L"60m",  60 * 60},
};
static constexpr int kPresetCount = (int)(sizeof(kPresets) / sizeof(kPresets[0]));

inline std::wstring formatDurationW(int secs) {
    secs = std::max(0, secs);
    const int h = secs / 3600, m = (secs % 3600) / 60, s = secs % 60;
    wchar_t buf[32];
    if (h > 0) swprintf(buf, 32, L"%d:%02d:%02d", h, m, s);
    else swprintf(buf, 32, L"%02d:%02d", m, s);
    return buf;
}

inline void stickGeometry(int W, int H, float& xL, float& xR, float& yMid, float& thickness) {
    const float span = clampv((float)W * 0.495f, 240.f, (float)W * 0.72f);
    xL = ((float)W - span) * 0.5f;
    xR = xL + span;
    yMid = (float)H * 0.50f;
    thickness = clampv((float)H * 0.0074f, 4.4f, 7.2f);
}

struct AshParticle {
    float x = 0, y = 0, vx = 0, vy = 0, life = 0, maxLife = 1, sz = 1.0f;
};

struct DragImpulse {
    float x = 0, y = 0;       // simulation NDC coordinates
    float vx = 0, vy = 0;     // simulation velocity
    float spin = 0;           // swirl vorticity
    float rad = 0.16f;
    float age = 0.f;
    float maxAge = 0.80f;
};

enum class Phase { Setup, Burning, Paused, Extinguished };

inline Phase derivePhase(const App& a) {
    if (a.focus.finished) return Phase::Extinguished;
    if (a.focus.running) return Phase::Burning;
    if (a.focus.pausedRemaining < a.focus.durationSec - 0.5) return Phase::Paused;
    return Phase::Setup;
}

inline float focusProgress01(const App& a, Phase ph) {
    if (ph == Phase::Setup) return 0.f;
    if (ph == Phase::Extinguished) return 1.f;
    const double dur = std::max(1.0, a.focus.durationSec);
    const double rem = a.focusRemaining();
    return clamp01(1.f - (float)(rem / dur));
}

#ifdef _WIN32

// ============================================================================
//  Dynamic OpenGL 3.3 + WGL Loader (loaded lazily from opengl32.dll — zero link flags)
// ============================================================================
typedef unsigned int   GLenum;
typedef unsigned char  GLboolean;
typedef unsigned int   GLbitfield;
typedef int            GLint;
typedef int            GLsizei;
typedef unsigned int   GLuint;
typedef float          GLfloat;
typedef char           GLchar;
typedef ptrdiff_t      GLsizeiptr;

constexpr GLenum     kGL_POINTS               = 0x0000;
constexpr GLenum     kGL_TRIANGLE_STRIP       = 0x0005;
constexpr GLenum     kGL_ONE                  = 1;
constexpr GLenum     kGL_ONE_MINUS_SRC_ALPHA  = 0x0303;
constexpr GLenum     kGL_BLEND                = 0x0BE2;
constexpr GLenum     kGL_PACK_ALIGNMENT       = 0x0D05;
constexpr GLenum     kGL_TEXTURE_2D           = 0x0DE1;
constexpr GLenum     kGL_UNSIGNED_BYTE        = 0x1401;
constexpr GLenum     kGL_FLOAT                = 0x1406;
constexpr GLenum     kGL_RGBA                 = 0x1908;
constexpr GLenum     kGL_NEAREST              = 0x2600;
constexpr GLenum     kGL_LINEAR               = 0x2601;
constexpr GLenum     kGL_TEXTURE_MAG_FILTER   = 0x2800;
constexpr GLenum     kGL_TEXTURE_MIN_FILTER   = 0x2801;
constexpr GLenum     kGL_TEXTURE_WRAP_S       = 0x2802;
constexpr GLenum     kGL_TEXTURE_WRAP_T       = 0x2803;
constexpr GLbitfield kGL_COLOR_BUFFER_BIT     = 0x00004000;
constexpr GLenum     kGL_FUNC_ADD             = 0x8006;
constexpr GLenum     kGL_RGBA8                = 0x8058;
constexpr GLenum     kGL_BGRA                 = 0x80E1;
constexpr GLenum     kGL_CLAMP_TO_EDGE        = 0x812F;
constexpr GLenum     kGL_TEXTURE0             = 0x84C0;
constexpr GLenum     kGL_ALIASED_POINT_SIZE_RANGE = 0x846D;
constexpr GLenum     kGL_PROGRAM_POINT_SIZE   = 0x8642;
constexpr GLenum     kGL_RGBA32F              = 0x8814;
constexpr GLenum     kGL_POINT_SPRITE         = 0x8861;
constexpr GLenum     kGL_ARRAY_BUFFER         = 0x8892;
constexpr GLenum     kGL_READ_ONLY            = 0x88B8;
constexpr GLenum     kGL_STREAM_READ          = 0x88E1;
constexpr GLenum     kGL_STATIC_DRAW          = 0x88E4;
constexpr GLenum     kGL_PIXEL_PACK_BUFFER    = 0x88EB;
constexpr GLenum     kGL_FRAGMENT_SHADER      = 0x8B30;
constexpr GLenum     kGL_VERTEX_SHADER        = 0x8B31;
constexpr GLenum     kGL_COMPILE_STATUS       = 0x8B81;
constexpr GLenum     kGL_LINK_STATUS          = 0x8B82;
constexpr GLenum     kGL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GLenum     kGL_COLOR_ATTACHMENT0    = 0x8CE0;
constexpr GLenum     kGL_FRAMEBUFFER          = 0x8D40;
constexpr int        kWGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
constexpr int        kWGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
constexpr int        kWGL_CONTEXT_PROFILE_MASK_ARB  = 0x9126;
constexpr int        kWGL_CONTEXT_COMPAT_BIT_ARB    = 0x00000002;

struct DynGL {
    HMODULE mod = nullptr;

    // WGL (from opengl32.dll)
    HGLRC (WINAPI* wglCreateContext)(HDC) = nullptr;
    BOOL  (WINAPI* wglDeleteContext)(HGLRC) = nullptr;
    BOOL  (WINAPI* wglMakeCurrent)(HDC, HGLRC) = nullptr;
    PROC  (WINAPI* wglGetProcAddress)(LPCSTR) = nullptr;
    HGLRC (WINAPI* wglGetCurrentContext)(void) = nullptr;
    HGLRC (WINAPI* wglCreateContextAttribsARB)(HDC, HGLRC, const int*) = nullptr;

    // GL 1.1 core (from opengl32.dll)
    void (APIENTRY* Viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void (APIENTRY* ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (APIENTRY* Clear)(GLbitfield) = nullptr;
    void (APIENTRY* Enable)(GLenum) = nullptr;
    void (APIENTRY* Disable)(GLenum) = nullptr;
    void (APIENTRY* BlendFunc)(GLenum, GLenum) = nullptr;
    void (APIENTRY* GenTextures)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* DeleteTextures)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* BindTexture)(GLenum, GLuint) = nullptr;
    void (APIENTRY* TexParameteri)(GLenum, GLenum, GLint) = nullptr;
    void (APIENTRY* TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
    void (APIENTRY* DrawArrays)(GLenum, GLint, GLsizei) = nullptr;
    void (APIENTRY* GetFloatv)(GLenum, GLfloat*) = nullptr;
    void (APIENTRY* ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
    void (APIENTRY* PixelStorei)(GLenum, GLint) = nullptr;

    // GL 3.3 extensions (via wglGetProcAddress)
    void   (APIENTRY* ActiveTexture)(GLenum) = nullptr;
    void   (APIENTRY* GenBuffers)(GLsizei, GLuint*) = nullptr;
    void   (APIENTRY* DeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void   (APIENTRY* BindBuffer)(GLenum, GLuint) = nullptr;
    void   (APIENTRY* BufferData)(GLenum, GLsizeiptr, const void*, GLenum) = nullptr;
    void*  (APIENTRY* MapBuffer)(GLenum, GLenum) = nullptr;
    GLboolean (APIENTRY* UnmapBuffer)(GLenum) = nullptr;
    void   (APIENTRY* GenVertexArrays)(GLsizei, GLuint*) = nullptr;
    void   (APIENTRY* DeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
    void   (APIENTRY* BindVertexArray)(GLuint) = nullptr;
    void   (APIENTRY* EnableVertexAttribArray)(GLuint) = nullptr;
    void   (APIENTRY* VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;
    GLuint (APIENTRY* CreateShader)(GLenum) = nullptr;
    void   (APIENTRY* DeleteShader)(GLuint) = nullptr;
    void   (APIENTRY* ShaderSource)(GLuint, GLsizei, const GLchar* const*, const GLint*) = nullptr;
    void   (APIENTRY* CompileShader)(GLuint) = nullptr;
    void   (APIENTRY* GetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    GLuint (APIENTRY* CreateProgram)(void) = nullptr;
    void   (APIENTRY* DeleteProgram)(GLuint) = nullptr;
    void   (APIENTRY* AttachShader)(GLuint, GLuint) = nullptr;
    void   (APIENTRY* LinkProgram)(GLuint) = nullptr;
    void   (APIENTRY* GetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void   (APIENTRY* UseProgram)(GLuint) = nullptr;
    GLint  (APIENTRY* GetUniformLocation)(GLuint, const GLchar*) = nullptr;
    void   (APIENTRY* Uniform1i)(GLint, GLint) = nullptr;
    void   (APIENTRY* Uniform1f)(GLint, GLfloat) = nullptr;
    void   (APIENTRY* Uniform2f)(GLint, GLfloat, GLfloat) = nullptr;
    void   (APIENTRY* Uniform3f)(GLint, GLfloat, GLfloat, GLfloat) = nullptr;
    void   (APIENTRY* Uniform1fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void   (APIENTRY* Uniform4fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void   (APIENTRY* GenFramebuffers)(GLsizei, GLuint*) = nullptr;
    void   (APIENTRY* DeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    void   (APIENTRY* BindFramebuffer)(GLenum, GLuint) = nullptr;
    void   (APIENTRY* FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    GLenum (APIENTRY* CheckFramebufferStatus)(GLenum) = nullptr;
    void   (APIENTRY* BlendEquation)(GLenum) = nullptr;

    template <typename T>
    bool loadDll(T& fn, const char* name) {
        fn = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(mod, name)));
        return fn != nullptr;
    }

    template <typename T>
    bool loadExt(T& fn, const char* name) {
        void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
        if (!p || p == reinterpret_cast<void*>(1) || p == reinterpret_cast<void*>(2) ||
            p == reinterpret_cast<void*>(3) || p == reinterpret_cast<void*>(-1)) {
            p = reinterpret_cast<void*>(GetProcAddress(mod, name));
        }
        fn = reinterpret_cast<T>(p);
        return fn != nullptr;
    }

    bool loadBase() {
        if (!mod) {
            mod = LoadLibraryExW(L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!mod && GetLastError() == ERROR_INVALID_PARAMETER) {
                wchar_t sysDir[MAX_PATH]{};
                const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
                if (n > 0 && n < MAX_PATH) {
                    const std::wstring full = std::wstring(sysDir, n) + L"\\opengl32.dll";
                    mod = LoadLibraryW(full.c_str());
                }
            }
        }
        if (!mod) return false;
        bool ok = true;
        ok &= loadDll(wglCreateContext,     "wglCreateContext");
        ok &= loadDll(wglDeleteContext,     "wglDeleteContext");
        ok &= loadDll(wglMakeCurrent,       "wglMakeCurrent");
        ok &= loadDll(wglGetProcAddress,    "wglGetProcAddress");
        ok &= loadDll(wglGetCurrentContext, "wglGetCurrentContext");
        ok &= loadDll(Viewport,             "glViewport");
        ok &= loadDll(ClearColor,           "glClearColor");
        ok &= loadDll(Clear,                "glClear");
        ok &= loadDll(Enable,               "glEnable");
        ok &= loadDll(Disable,              "glDisable");
        ok &= loadDll(BlendFunc,            "glBlendFunc");
        ok &= loadDll(GenTextures,          "glGenTextures");
        ok &= loadDll(DeleteTextures,       "glDeleteTextures");
        ok &= loadDll(BindTexture,          "glBindTexture");
        ok &= loadDll(TexParameteri,        "glTexParameteri");
        ok &= loadDll(TexImage2D,           "glTexImage2D");
        ok &= loadDll(DrawArrays,           "glDrawArrays");
        ok &= loadDll(GetFloatv,            "glGetFloatv");
        ok &= loadDll(ReadPixels,           "glReadPixels");
        ok &= loadDll(PixelStorei,          "glPixelStorei");
        return ok;
    }

    bool loadModern() {
        bool ok = true;
        ok &= loadExt(ActiveTexture,           "glActiveTexture");
        ok &= loadExt(GenBuffers,              "glGenBuffers");
        ok &= loadExt(DeleteBuffers,           "glDeleteBuffers");
        ok &= loadExt(BindBuffer,              "glBindBuffer");
        ok &= loadExt(BufferData,              "glBufferData");
        loadExt(MapBuffer,                     "glMapBuffer");
        loadExt(UnmapBuffer,                   "glUnmapBuffer");
        ok &= loadExt(GenVertexArrays,         "glGenVertexArrays");
        ok &= loadExt(DeleteVertexArrays,      "glDeleteVertexArrays");
        ok &= loadExt(BindVertexArray,         "glBindVertexArray");
        ok &= loadExt(EnableVertexAttribArray, "glEnableVertexAttribArray");
        ok &= loadExt(VertexAttribPointer,     "glVertexAttribPointer");
        ok &= loadExt(CreateShader,            "glCreateShader");
        ok &= loadExt(DeleteShader,            "glDeleteShader");
        ok &= loadExt(ShaderSource,            "glShaderSource");
        ok &= loadExt(CompileShader,           "glCompileShader");
        ok &= loadExt(GetShaderiv,             "glGetShaderiv");
        ok &= loadExt(CreateProgram,           "glCreateProgram");
        ok &= loadExt(DeleteProgram,           "glDeleteProgram");
        ok &= loadExt(AttachShader,            "glAttachShader");
        ok &= loadExt(LinkProgram,             "glLinkProgram");
        ok &= loadExt(GetProgramiv,            "glGetProgramiv");
        ok &= loadExt(UseProgram,              "glUseProgram");
        ok &= loadExt(GetUniformLocation,      "glGetUniformLocation");
        ok &= loadExt(Uniform1i,               "glUniform1i");
        ok &= loadExt(Uniform1f,               "glUniform1f");
        ok &= loadExt(Uniform2f,               "glUniform2f");
        ok &= loadExt(Uniform3f,               "glUniform3f");
        ok &= loadExt(Uniform1fv,              "glUniform1fv");
        ok &= loadExt(Uniform4fv,              "glUniform4fv");
        ok &= loadExt(GenFramebuffers,         "glGenFramebuffers");
        ok &= loadExt(DeleteFramebuffers,      "glDeleteFramebuffers");
        ok &= loadExt(BindFramebuffer,         "glBindFramebuffer");
        ok &= loadExt(FramebufferTexture2D,    "glFramebufferTexture2D");
        ok &= loadExt(CheckFramebufferStatus,  "glCheckFramebufferStatus");
        ok &= loadExt(BlendEquation,           "glBlendEquation");
        return ok;
    }

    void unload() {
        if (mod) { FreeLibrary(mod); mod = nullptr; }
    }
};

// ============================================================================
//  GLSL 330 Shaders (100% Verbatim zlollo/realistic-webgl-smoke + Drag Wake)
// ============================================================================
static const char* kUpdateVert = R"GLSL(
#version 330 core
layout(location = 0) in vec2 a_position;
out vec2 v_uv;
void main() {
    v_uv = a_position * 0.5 + 0.5;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
)GLSL";

static const char* kUpdateFrag = R"GLSL(
#version 330 core

uniform sampler2D u_stateTex;
uniform float u_time;
uniform float u_dt;
uniform float u_originX;
uniform float u_originY;
uniform float u_originJitter;
uniform float u_wispCount;
uniform float u_wispSpread;
uniform float u_upwardSpeed;
uniform float u_upwardVariation;
uniform float u_minimumUpwardSpeed;
uniform float u_laminarHeight;
uniform float u_turbulentHeight;
uniform float u_turbulenceEndHeight;
uniform float u_turbulenceStrength;
uniform float u_curlScale;
uniform float u_curlSampleDistance;
uniform float u_noiseTravelSpeed;
uniform float u_noiseEvolutionSpeed;
uniform float u_swayFrequency;
uniform float u_swaySpeed;
uniform float u_swayAmplitude;
uniform float u_outwardDrift;
uniform float u_lifespans[8];
uniform float u_emitting;

// Strictly drag-only mouse wake impulses (in simulation NDC coords)
uniform int   u_dragCount;
uniform vec4  u_dragPosRad[16];  // xy = sim pos, z = radius, w = fade (0..1)
uniform vec4  u_dragVelSpin[16]; // xy = velocity, z = swirl spin, w = unused

in vec2 v_uv;
out vec4 outColor;

// Array and textureless GLSL 3D simplex noise (Ashima Arts, MIT License)
vec3 mod289(vec3 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
vec4 mod289(vec4 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
vec4 permute(vec4 x) { return mod289(((x * 34.0) + 1.0) * x); }
vec4 taylorInvSqrt(vec4 r) { return 1.79284291400159 - 0.85373472095314 * r; }

float snoise(vec3 v) {
    const vec2 C = vec2(1.0 / 6.0, 1.0 / 3.0);
    const vec4 D = vec4(0.0, 0.5, 1.0, 2.0);
    vec3 i  = floor(v + dot(v, C.yyy));
    vec3 x0 = v - i + dot(i, C.xxx);
    vec3 g  = step(x0.yzx, x0.xyz);
    vec3 l  = 1.0 - g;
    vec3 i1 = min(g.xyz, l.zxy);
    vec3 i2 = max(g.xyz, l.zxy);
    vec3 x1 = x0 - i1 + C.xxx;
    vec3 x2 = x0 - i2 + C.yyy;
    vec3 x3 = x0 - D.yyy;
    i = mod289(i);
    vec4 p = permute(
        permute(
            permute(i.z + vec4(0.0, i1.z, i2.z, 1.0))
            + i.y + vec4(0.0, i1.y, i2.y, 1.0)
        )
        + i.x + vec4(0.0, i1.x, i2.x, 1.0)
    );
    float n_ = 0.142857142857;
    vec3 ns = n_ * D.wyz - D.xzx;
    vec4 j  = p - 49.0 * floor(p * ns.z * ns.z);
    vec4 x_ = floor(j * ns.z);
    vec4 y_ = floor(j - 7.0 * x_);
    vec4 x  = x_ * ns.x + ns.yyyy;
    vec4 y  = y_ * ns.x + ns.yyyy;
    vec4 h  = 1.0 - abs(x) - abs(y);
    vec4 b0 = vec4(x.xy, y.xy);
    vec4 b1 = vec4(x.zw, y.zw);
    vec4 s0 = floor(b0) * 2.0 + 1.0;
    vec4 s1 = floor(b1) * 2.0 + 1.0;
    vec4 sh = -step(h, vec4(0.0));
    vec4 a0 = b0.xzyw + s0.xzyw * sh.xxyy;
    vec4 a1 = b1.xzyw + s1.xzyw * sh.zzww;
    vec3 p0 = vec3(a0.xy, h.x);
    vec3 p1 = vec3(a0.zw, h.y);
    vec3 p2 = vec3(a1.xy, h.z);
    vec3 p3 = vec3(a1.zw, h.w);
    vec4 norm = taylorInvSqrt(vec4(dot(p0,p0), dot(p1,p1), dot(p2,p2), dot(p3,p3)));
    p0 *= norm.x; p1 *= norm.y; p2 *= norm.z; p3 *= norm.w;
    vec4 m = max(0.6 - vec4(dot(x0,x0), dot(x1,x1), dot(x2,x2), dot(x3,x3)), 0.0);
    m *= m;
    return 42.0 * dot(m * m, vec4(dot(p0,x0), dot(p1,x1), dot(p2,x2), dot(p3,x3)));
}

float rand(vec2 co) {
    return fract(sin(dot(co.xy, vec2(12.9898, 78.233))) * 43758.5453);
}

void main() {
    vec4 state = texture(u_stateTex, v_uv);
    vec2 pos = state.xy;
    float age = state.z;

    float packedMetadata = floor(state.w);
    float wispIndex = mod(packedMetadata, 64.0);
    int lifeIndex = clamp(int(floor(packedMetadata / 64.0)), 0, 7);
    float randomSeed = fract(state.w);
    float particleLifespan = u_lifespans[lifeIndex];

    // Pre-birth staggered queue so lighting fresh incense grows smoothly from zero
    if (age < 0.0) {
        if (u_emitting > 0.5) {
            age += u_dt / particleLifespan;
            if (age >= 0.0) {
                pos.x = u_originX + (rand(v_uv + u_time) - 0.5) * u_originJitter;
                float speedVariation = mix(1.0 - u_upwardVariation, 1.0 + u_upwardVariation, randomSeed);
                float localUpward = u_upwardSpeed * speedVariation;
                pos.y = u_originY + rand(v_uv + u_time + 1.0) * u_dt * localUpward;
            }
        }
        outColor = vec4(pos, age, state.w);
        return;
    }

    // Retired after extinguishing
    if (age >= 1.5) {
        if (u_emitting > 0.5) {
            age = -rand(v_uv + u_time);
        }
        outColor = vec4(pos, age, state.w);
        return;
    }

    age += u_dt / particleLifespan;

    if (age >= 1.0) {
        if (u_emitting > 0.5) {
            age = 0.0;
            pos.x = u_originX + (rand(v_uv + u_time) - 0.5) * u_originJitter;
            float speedVariation = mix(1.0 - u_upwardVariation, 1.0 + u_upwardVariation, randomSeed);
            float localUpward = u_upwardSpeed * speedVariation;
            float subFrameOffset = rand(v_uv + u_time + 1.0) * u_dt * localUpward;
            pos.y = u_originY + subFrameOffset;
        } else {
            age = 2.0;
        }
    } else {
        float height = pos.y;
        float speedVariation = mix(1.0 - u_upwardVariation, 1.0 + u_upwardVariation, randomSeed);
        float localUpward = u_upwardSpeed * speedVariation;
        vec2 velocity = vec2(0.0, localUpward);

        float swayFactor = smoothstep(u_laminarHeight, u_turbulentHeight, height);
        float turbulenceFactor = smoothstep(u_turbulentHeight, u_turbulenceEndHeight, height);

        float wispCenter = (u_wispCount - 1.0) * 0.5;
        float splitDirection = wispIndex - wispCenter;
        velocity.x += splitDirection * u_wispSpread * swayFactor * (1.0 - turbulenceFactor * 0.5);

        float phaseOffset = wispIndex * 6.28318530718 / max(u_wispCount, 1.0);
        float swayStrength = u_swayAmplitude * swayFactor * (1.0 - turbulenceFactor * 0.2);
        velocity.x += sin(height * u_swayFrequency - u_time * u_swaySpeed + phaseOffset) * swayStrength;

        vec3 noisePosition = vec3(
            pos.x * u_curlScale,
            (pos.y - u_time * u_noiseTravelSpeed) * u_curlScale,
            u_time * u_noiseEvolutionSpeed
        );
        float epsilon = u_curlSampleDistance;
        float north = snoise(noisePosition + vec3(0.0, epsilon, 0.0));
        float south = snoise(noisePosition - vec3(0.0, epsilon, 0.0));
        float east  = snoise(noisePosition + vec3(epsilon, 0.0, 0.0));
        float west  = snoise(noisePosition - vec3(epsilon, 0.0, 0.0));
        vec2 curl = vec2(north - south, -(east - west)) / (2.0 * epsilon);

        velocity.x += curl.x * u_turbulenceStrength * turbulenceFactor;
        velocity.y += curl.y * u_turbulenceStrength * 0.5 * turbulenceFactor;
        velocity.y = max(velocity.y, u_minimumUpwardSpeed);

        float distanceFromOrigin = pos.x - u_originX;
        velocity.x += distanceFromOrigin * age * u_outwardDrift * turbulenceFactor;

        if (u_dragCount > 0) {
            float rootLock = smoothstep(-0.98, -0.58, pos.y);
            if (rootLock > 0.001) {
                float dragVar = mix(0.75, 1.35, randomSeed);
                float swirlVar = mix(0.65, 1.45, fract(randomSeed * 37.13));
                for (int i = 0; i < 16; ++i) {
                    if (i >= u_dragCount) break;
                    vec4 pr = u_dragPosRad[i];
                    vec4 vs = u_dragVelSpin[i];
                    vec2 d = pos - pr.xy;
                    float r2 = dot(d, d);
                    float rad = max(pr.z, 0.01);
                    if (r2 < rad * rad * 3.4) {
                        float g = exp(-r2 / (rad * rad)) * pr.w * rootLock;
                        float len = sqrt(r2) + 0.035;
                        vec2 swirl = vec2(-d.y, d.x) / len * vs.z * swirlVar;
                        velocity += (vs.xy * dragVar + swirl) * g;
                    }
                }
            }
        }

        pos += velocity * u_dt;
    }

    outColor = vec4(pos, age, state.w);
}
)GLSL";

static const char* kRenderVert = R"GLSL(
#version 330 core

uniform sampler2D u_stateTex;
uniform vec2  u_stateSize;
uniform vec2  u_cssResolution;
uniform float u_pixelRatio;
uniform float u_pointSizeLimit;
uniform float u_originX;
uniform float u_emberNdcY;
uniform float u_preserveAspectRatio;
uniform float u_sharpParticleFraction;
uniform float u_minBlur;
uniform float u_maxBlur;
uniform float u_blurStartHeight;
uniform float u_blurEndHeight;
uniform float u_initialPointSize;
uniform float u_sharpPointSize;
uniform float u_softPointSize;
uniform float u_blurSizeBoost;
uniform float u_sizeExpansionPower;
uniform float u_sizeReferenceHeight;
uniform float u_maxSizeScale;
uniform float u_fadeInStart;
uniform float u_fadeInEnd;
uniform float u_fadeOutAgeStart;
uniform float u_fadeOutAgeEnd;

out float v_age;
out float v_opacity;
out float v_blur;
out float v_seed;

void main() {
    int textureWidth = int(u_stateSize.x);
    int x = gl_VertexID % textureWidth;
    int y = gl_VertexID / textureWidth;
    vec2 uv = (vec2(float(x) + 0.5, float(y) + 0.5) / u_stateSize);

    vec4 state = texture(u_stateTex, uv);
    vec2 pos = state.xy;
    float age = state.z;
    v_seed = fract(state.w);

    if (age < 0.0 || age >= 1.0) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        gl_PointSize = 0.0;
        v_age = age;
        v_opacity = 0.0;
        v_blur = 0.0;
        return;
    }

    float aspectScale = u_cssResolution.y / max(u_cssResolution.x, 1.0);
    float aspectCorrectedX = u_originX + (pos.x - u_originX) * aspectScale;
    float displayX = mix(pos.x, aspectCorrectedX, u_preserveAspectRatio);
    // Map zlollo's exact [-1.0 .. +1.0] plume cleanly onto [u_emberNdcY .. +1.0] inside the offscreen smoke FBO
    float displayY = u_emberNdcY + (pos.y + 1.0) * 0.5 * (1.0 - u_emberNdcY);
    gl_Position = vec4(displayX, displayY, 0.0, 1.0);

    float blurSeed = fract(v_seed * 89.123);
    float maxParticleBlur = 0.0;
    if (blurSeed >= u_sharpParticleFraction) {
        float blurRangePosition = (blurSeed - u_sharpParticleFraction) / max(1.0 - u_sharpParticleFraction, 0.0001);
        maxParticleBlur = mix(u_minBlur, u_maxBlur, blurRangePosition);
    }

    float heightBlur = smoothstep(u_blurStartHeight, u_blurEndHeight, pos.y);
    v_blur = heightBlur * maxParticleBlur;

    float expansion = pow(max(0.0, age), u_sizeExpansionPower);
    float targetSize = mix(u_sharpPointSize, u_softPointSize, maxParticleBlur);
    float size = mix(u_initialPointSize, targetSize, expansion) + v_blur * u_blurSizeBoost;
    float viewportScale = min(u_maxSizeScale, u_cssResolution.y / u_sizeReferenceHeight);
    gl_PointSize = min(size * viewportScale * u_pixelRatio, u_pointSizeLimit);

    v_age = age;
    float alphaIn = smoothstep(u_fadeInStart, u_fadeInEnd, pos.y);
    float alphaOut = 1.0 - smoothstep(u_fadeOutAgeStart, u_fadeOutAgeEnd, age);
    v_opacity = alphaIn * alphaOut;
}
)GLSL";

static const char* kRenderFrag = R"GLSL(
#version 330 core

in float v_age;
in float v_opacity;
in float v_blur;
in float v_seed;

uniform float u_density;
uniform vec3  u_hotColor;
uniform vec3  u_coolColor;
uniform float u_colorShiftAgeMin;
uniform float u_colorShiftAgeMax;
uniform float u_colorShiftDuration;
uniform float u_textureDarkness;
uniform float u_textureBrightness;
uniform float u_sharpProfile;
uniform float u_softProfile;
uniform float u_blurredOpacity;

out vec4 fragColor;

void main() {
    if (v_age < 0.0 || v_age >= 1.0 || v_opacity <= 0.0) {
        discard;
    }

    vec2 pointCoordinate = gl_PointCoord - 0.5;
    float distanceSquared = dot(pointCoordinate, pointCoordinate);
    if (distanceSquared > 0.25) {
        discard;
    }

    float sharpProfile = exp(-distanceSquared * u_sharpProfile);
    float softProfile  = exp(-distanceSquared * u_softProfile);
    float profile = mix(sharpProfile, softProfile, v_blur);
    float expansionFade = mix(1.0, u_blurredOpacity, v_blur);
    float alpha = profile * v_opacity * u_density * expansionFade;

    float graySeed = fract(v_seed * 43.758);
    float colorShiftStart = mix(u_colorShiftAgeMin, u_colorShiftAgeMax, graySeed);
    float colorBlend = smoothstep(colorShiftStart, colorShiftStart + u_colorShiftDuration, v_age);
    vec3 baseColor = mix(u_hotColor, u_coolColor, colorBlend);
    baseColor *= mix(u_textureDarkness, u_textureBrightness, v_seed);

    fragColor = vec4(baseColor * alpha, alpha);
}
)GLSL";

struct GpuSmokeContext {
    static constexpr int kGridW = 512;
    static constexpr int kGridH = 256;
    static constexpr int kParticleCount = kGridW * kGridH;
    static constexpr int kWispCount = 3;

    bool attempted = false;
    bool ready = false;
    HWND dummyHwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    DynGL gl;

    GLuint updateProg = 0, renderProg = 0;
    GLuint updateVao = 0, renderVao = 0, quadVbo = 0;
    GLuint stateTex[2]{0, 0};
    GLuint stateFbo[2]{0, 0};
    GLuint colorTex = 0, colorFbo = 0;
    GLuint pbo[2]{0, 0};
    int fboW = 0, fboH = 0;
    int readIdx = 0;
    int pboIdx = 0;
    bool pboPrimed = false;
    float pointSizeLimit = 128.f;
    float smokeTime = 0.f;

    std::vector<uint8_t> cpuPixels;
    bool hasPixels = false;

    GLint u_uStateTex = -1, u_uTime = -1, u_uDt = -1, u_uOriginX = -1, u_uOriginY = -1, u_uEmitting = -1;
    GLint u_uDragCount = -1, u_uDragPosRad = -1, u_uDragVelSpin = -1;
    GLint u_rStateTex = -1, u_rCssRes = -1, u_rPixelRatio = -1, u_rPointSizeLimit = -1;
    GLint u_rOriginX = -1, u_rEmberNdcY = -1;

    std::vector<DragImpulse> drags;

    bool makeCurrent() {
        if (!ready || !hdc || !hglrc) return false;
        if (gl.wglGetCurrentContext() == hglrc) return true;
        return gl.wglMakeCurrent(hdc, hglrc) != FALSE;
    }

    GLuint compileShader(GLenum type, const char* src) {
        GLuint s = gl.CreateShader(type);
        gl.ShaderSource(s, 1, &src, nullptr);
        gl.CompileShader(s);
        GLint ok = 0;
        gl.GetShaderiv(s, kGL_COMPILE_STATUS, &ok);
        if (!ok) { gl.DeleteShader(s); return 0; }
        return s;
    }

    GLuint linkProgram(const char* vs, const char* fs) {
        GLuint v = compileShader(kGL_VERTEX_SHADER, vs);
        GLuint f = compileShader(kGL_FRAGMENT_SHADER, fs);
        if (!v || !f) { if (v) gl.DeleteShader(v); if (f) gl.DeleteShader(f); return 0; }
        GLuint p = gl.CreateProgram();
        gl.AttachShader(p, v);
        gl.AttachShader(p, f);
        gl.LinkProgram(p);
        gl.DeleteShader(v);
        gl.DeleteShader(f);
        GLint ok = 0;
        gl.GetProgramiv(p, kGL_LINK_STATUS, &ok);
        if (!ok) { gl.DeleteProgram(p); return 0; }
        return p;
    }

    bool ensureInit() {
        if (attempted) return ready;
        attempted = true;
        if (!gl.loadBase()) return false;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"MeridianIncenseGL";
        RegisterClassExW(&wc);

        dummyHwnd = CreateWindowExW(0, L"MeridianIncenseGL", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        if (!dummyHwnd) { shutdown(); return false; }
        hdc = GetDC(dummyHwnd);
        if (!hdc) { shutdown(); return false; }

        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cAlphaBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        int pf = ChoosePixelFormat(hdc, &pfd);
        if (!pf || !SetPixelFormat(hdc, pf, &pfd)) { shutdown(); return false; }

        HGLRC tempCtx = gl.wglCreateContext(hdc);
        if (!tempCtx || !gl.wglMakeCurrent(hdc, tempCtx)) {
            if (tempCtx) gl.wglDeleteContext(tempCtx);
            shutdown();
            return false;
        }

        if (gl.loadExt(gl.wglCreateContextAttribsARB, "wglCreateContextAttribsARB")) {
            const int attribs[] = {
                kWGL_CONTEXT_MAJOR_VERSION_ARB, 3,
                kWGL_CONTEXT_MINOR_VERSION_ARB, 3,
                kWGL_CONTEXT_PROFILE_MASK_ARB,  kWGL_CONTEXT_COMPAT_BIT_ARB,
                0
            };
            HGLRC modern = gl.wglCreateContextAttribsARB(hdc, nullptr, attribs);
            if (modern) {
                gl.wglMakeCurrent(nullptr, nullptr);
                gl.wglDeleteContext(tempCtx);
                hglrc = modern;
                if (!gl.wglMakeCurrent(hdc, hglrc)) { shutdown(); return false; }
            } else {
                hglrc = tempCtx;
            }
        } else {
            hglrc = tempCtx;
        }

        if (!gl.loadModern()) { shutdown(); return false; }

        float ptRange[2] = {1.f, 128.f};
        gl.GetFloatv(kGL_ALIASED_POINT_SIZE_RANGE, ptRange);
        pointSizeLimit = std::max(64.f, ptRange[1]);

        updateProg = linkProgram(kUpdateVert, kUpdateFrag);
        renderProg = linkProgram(kRenderVert, kRenderFrag);
        if (!updateProg || !renderProg) { shutdown(); return false; }

        gl.GenVertexArrays(1, &updateVao);
        gl.GenVertexArrays(1, &renderVao);
        gl.GenBuffers(1, &quadVbo);

        static const float quad[8] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
        gl.BindVertexArray(updateVao);
        gl.BindBuffer(kGL_ARRAY_BUFFER, quadVbo);
        gl.BufferData(kGL_ARRAY_BUFFER, sizeof(quad), quad, kGL_STATIC_DRAW);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 2, kGL_FLOAT, 0, 0, nullptr);
        gl.BindVertexArray(0);
        gl.BindBuffer(kGL_ARRAY_BUFFER, 0);

        gl.GenTextures(2, stateTex);
        gl.GenFramebuffers(2, stateFbo);
        for (int i = 0; i < 2; ++i) {
            gl.BindTexture(kGL_TEXTURE_2D, stateTex[i]);
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MIN_FILTER, (GLint)kGL_NEAREST);
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MAG_FILTER, (GLint)kGL_NEAREST);
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_S, (GLint)kGL_CLAMP_TO_EDGE);
            gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_T, (GLint)kGL_CLAMP_TO_EDGE);
            gl.TexImage2D(kGL_TEXTURE_2D, 0, (GLint)kGL_RGBA32F, kGridW, kGridH, 0, kGL_RGBA, kGL_FLOAT, nullptr);
            gl.BindFramebuffer(kGL_FRAMEBUFFER, stateFbo[i]);
            gl.FramebufferTexture2D(kGL_FRAMEBUFFER, kGL_COLOR_ATTACHMENT0, kGL_TEXTURE_2D, stateTex[i], 0);
            if (gl.CheckFramebufferStatus(kGL_FRAMEBUFFER) != kGL_FRAMEBUFFER_COMPLETE) { shutdown(); return false; }
        }
        gl.BindFramebuffer(kGL_FRAMEBUFFER, 0);
        gl.BindTexture(kGL_TEXTURE_2D, 0);

        applyStaticUniforms();
        ready = true;
        resetParticles(0.f, -1.05f, true);
        return true;
    }

    void applyStaticUniforms() {
        // 100% VERBATIM DEFAULT_OPTIONS from zlollo/realistic-webgl-smoke (src/realistic-smoke.js)
        gl.UseProgram(updateProg);
        u_uStateTex    = gl.GetUniformLocation(updateProg, "u_stateTex");
        u_uTime        = gl.GetUniformLocation(updateProg, "u_time");
        u_uDt          = gl.GetUniformLocation(updateProg, "u_dt");
        u_uOriginX     = gl.GetUniformLocation(updateProg, "u_originX");
        u_uOriginY     = gl.GetUniformLocation(updateProg, "u_originY");
        u_uEmitting    = gl.GetUniformLocation(updateProg, "u_emitting");
        u_uDragCount   = gl.GetUniformLocation(updateProg, "u_dragCount");
        u_uDragPosRad  = gl.GetUniformLocation(updateProg, "u_dragPosRad");
        u_uDragVelSpin = gl.GetUniformLocation(updateProg, "u_dragVelSpin");

        gl.Uniform1i(u_uStateTex, 0);
        gl.Uniform1f(u_uOriginY, -1.05f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_originJitter"),        0.001f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_wispCount"),           3.0f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_wispSpread"),          0.025f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_upwardSpeed"),         0.12f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_upwardVariation"),     0.10f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_minimumUpwardSpeed"),  0.06f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_laminarHeight"),       -0.8f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_turbulentHeight"),     -0.1f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_turbulenceEndHeight"),  1.0f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_turbulenceStrength"),  0.14f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_curlScale"),           3.2f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_curlSampleDistance"),  0.05f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_noiseTravelSpeed"),    0.05f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_noiseEvolutionSpeed"), 0.08f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_swayFrequency"),       3.2f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_swaySpeed"),           0.5f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_swayAmplitude"),       0.06f);
        gl.Uniform1f(gl.GetUniformLocation(updateProg, "u_outwardDrift"),        0.05f);
        const float lifespans[8] = {16.f, 18.f, 20.f, 22.f, 24.f, 24.f, 24.f, 24.f};
        gl.Uniform1fv(gl.GetUniformLocation(updateProg, "u_lifespans"), 8, lifespans);

        gl.UseProgram(renderProg);
        u_rStateTex       = gl.GetUniformLocation(renderProg, "u_stateTex");
        u_rCssRes         = gl.GetUniformLocation(renderProg, "u_cssResolution");
        u_rPixelRatio     = gl.GetUniformLocation(renderProg, "u_pixelRatio");
        u_rPointSizeLimit = gl.GetUniformLocation(renderProg, "u_pointSizeLimit");
        u_rOriginX        = gl.GetUniformLocation(renderProg, "u_originX");
        u_rEmberNdcY      = gl.GetUniformLocation(renderProg, "u_emberNdcY");

        gl.Uniform1i(u_rStateTex, 0);
        gl.Uniform2f(gl.GetUniformLocation(renderProg, "u_stateSize"), (float)kGridW, (float)kGridH);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_preserveAspectRatio"),   0.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_density"),               0.005f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_sharpParticleFraction"), 0.1f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_minBlur"),               0.2f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_maxBlur"),               1.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_blurStartHeight"),      -0.4f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_blurEndHeight"),         1.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_initialPointSize"),      3.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_sharpPointSize"),        25.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_softPointSize"),         90.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_blurSizeBoost"),         40.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_sizeExpansionPower"),    2.2f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_sizeReferenceHeight"),   800.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_maxSizeScale"),          2.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_fadeInStart"),          -1.05f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_fadeInEnd"),            -1.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_fadeOutAgeStart"),       0.8f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_fadeOutAgeEnd"),         1.0f);
        gl.Uniform3f(gl.GetUniformLocation(renderProg, "u_hotColor"),              0xEB / 255.f, 0xF0 / 255.f, 0xF5 / 255.f);
        gl.Uniform3f(gl.GetUniformLocation(renderProg, "u_coolColor"),             0x99 / 255.f, 0xA1 / 255.f, 0xAD / 255.f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_colorShiftAgeMin"),      0.15f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_colorShiftAgeMax"),      0.7f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_colorShiftDuration"),    0.2f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_textureDarkness"),       0.85f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_textureBrightness"),     1.15f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_sharpProfile"),          28.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_softProfile"),           4.0f);
        gl.Uniform1f(gl.GetUniformLocation(renderProg, "u_blurredOpacity"),        0.4f);
        gl.UseProgram(0);
    }

    bool ensureColorTarget(int w, int h) {
        if (colorFbo && colorTex && fboW == w && fboH == h) return true;
        if (!makeCurrent()) return false;
        if (pbo[0]) { gl.DeleteBuffers(2, pbo); pbo[0] = pbo[1] = 0; }
        if (colorFbo) { gl.DeleteFramebuffers(1, &colorFbo); colorFbo = 0; }
        if (colorTex) { gl.DeleteTextures(1, &colorTex); colorTex = 0; }

        gl.GenTextures(1, &colorTex);
        gl.BindTexture(kGL_TEXTURE_2D, colorTex);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MIN_FILTER, (GLint)kGL_LINEAR);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_MAG_FILTER, (GLint)kGL_LINEAR);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_S, (GLint)kGL_CLAMP_TO_EDGE);
        gl.TexParameteri(kGL_TEXTURE_2D, kGL_TEXTURE_WRAP_T, (GLint)kGL_CLAMP_TO_EDGE);
        gl.TexImage2D(kGL_TEXTURE_2D, 0, (GLint)kGL_RGBA8, w, h, 0, kGL_BGRA, kGL_UNSIGNED_BYTE, nullptr);
        gl.GenFramebuffers(1, &colorFbo);
        gl.BindFramebuffer(kGL_FRAMEBUFFER, colorFbo);
        gl.FramebufferTexture2D(kGL_FRAMEBUFFER, kGL_COLOR_ATTACHMENT0, kGL_TEXTURE_2D, colorTex, 0);
        const bool ok = (gl.CheckFramebufferStatus(kGL_FRAMEBUFFER) == kGL_FRAMEBUFFER_COMPLETE);
        gl.BindFramebuffer(kGL_FRAMEBUFFER, 0);
        gl.BindTexture(kGL_TEXTURE_2D, 0);
        if (!ok) return false;

        fboW = w; fboH = h;
        cpuPixels.assign((size_t)w * (size_t)h * 4u, 0);
        hasPixels = false;
        pboPrimed = false;
        pboIdx = 0;
        if (gl.MapBuffer && gl.UnmapBuffer) {
            gl.GenBuffers(2, pbo);
            for (int i = 0; i < 2; ++i) {
                gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, pbo[i]);
                gl.BufferData(kGL_PIXEL_PACK_BUFFER, (GLsizeiptr)cpuPixels.size(), nullptr, kGL_STREAM_READ);
            }
            gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, 0);
        }
        return true;
    }

    void resetParticles(float originX, float originY, bool staggeredStart) {
        if (!makeCurrent()) return;
        std::vector<float> initData((size_t)kParticleCount * 4u, 0.f);
        Mulberry32 rng(23817u);
        constexpr int lifeCount = 5;
        for (int i = 0; i < kParticleCount; ++i) {
            const int wispIdx = i % kWispCount;
            const int lifeIdx = std::min(lifeCount - 1, (int)(rng.next() * (float)lifeCount));
            const float seed = std::max(rng.next(), 0.000001f);
            const size_t off = (size_t)i * 4u;
            initData[off + 0] = originX;
            initData[off + 1] = originY;
            initData[off + 2] = staggeredStart ? -rng.next() : rng.next();
            initData[off + 3] = (float)(wispIdx + lifeIdx * 64) + seed;
        }
        for (int i = 0; i < 2; ++i) {
            gl.BindTexture(kGL_TEXTURE_2D, stateTex[i]);
            gl.TexImage2D(kGL_TEXTURE_2D, 0, (GLint)kGL_RGBA32F, kGridW, kGridH, 0, kGL_RGBA, kGL_FLOAT, initData.data());
        }
        gl.BindTexture(kGL_TEXTURE_2D, 0);
        readIdx = 0;
        drags.clear();
        hasPixels = false;
        pboPrimed = false;
    }

    void addDragStroke(float x0, float y0, float x1, float y1, float dt, int W, int H) {
        const float dxPx = x1 - x0, dyPx = y1 - y0;
        if (std::hypot(dxPx, dyPx) < 1.5f) return;
        float xL, xR, yMid, th;
        stickGeometry(W, H, xL, xR, yMid, th);
        const float emberScreenY = std::max(16.f, yMid - th * 0.45f);
        const float invDt = 1.f / std::max(0.008f, dt);
        auto toSim = [&](float px, float py, float& sx, float& sy) {
            sx = (px / std::max(1.f, (float)W)) * 2.f - 1.f;
            sy = 1.f - (py / emberScreenY) * 2.f;
        };
        float sx0, sy0, sx1, sy1;
        toSim(x0, y0, sx0, sy0);
        toSim(x1, y1, sx1, sy1);
        const float dvx = clampv((sx1 - sx0) * invDt * 0.42f, -1.5f, 1.5f);
        const float dvy = clampv((sy1 - sy0) * invDt * 0.42f, -1.5f, 1.5f);
        const float spd = std::hypot(dvx, dvy);
        if (spd < 0.02f) return;

        const float segLen = std::max(0.0001f, std::hypot(sx1 - sx0, sy1 - sy0));
        const float nx = (sx1 - sx0) / segLen;
        const float ny = (sy1 - sy0) / segLen;
        const float off = 0.06f;
        const float spin = clampv(spd * 0.30f, 0.06f, 0.40f);
        if (drags.size() >= 15) drags.erase(drags.begin(), drags.begin() + 2);
        drags.push_back({sx1 - ny * off, sy1 + nx * off, dvx, dvy, +spin, 0.16f, 0.f, 0.80f});
        drags.push_back({sx1 + ny * off, sy1 - nx * off, dvx, dvy, -spin, 0.16f, 0.f, 0.80f});
    }

    void step(float dt, float originX, bool emitting) {
        if (!makeCurrent()) return;
        dt = clampv(dt, 0.001f, 0.05f);
        smokeTime += dt;

        for (size_t i = 0; i < drags.size();) {
            drags[i].age += dt;
            if (drags[i].age >= drags[i].maxAge) { drags.erase(drags.begin() + (ptrdiff_t)i); continue; }
            drags[i].x += drags[i].vx * dt * 0.25f;
            drags[i].y += (drags[i].vy * dt * 0.25f + 0.12f * dt);
            drags[i].vx *= std::pow(0.22f, dt);
            drags[i].vy *= std::pow(0.22f, dt);
            ++i;
        }

        float posRad[16 * 4]{};
        float velSpin[16 * 4]{};
        const int dc = std::min(16, (int)drags.size());
        for (int i = 0; i < dc; ++i) {
            const float f = 1.f - drags[i].age / drags[i].maxAge;
            posRad[i * 4 + 0]  = drags[i].x;
            posRad[i * 4 + 1]  = drags[i].y;
            posRad[i * 4 + 2]  = drags[i].rad;
            posRad[i * 4 + 3]  = f * f;
            velSpin[i * 4 + 0] = drags[i].vx;
            velSpin[i * 4 + 1] = drags[i].vy;
            velSpin[i * 4 + 2] = drags[i].spin;
            velSpin[i * 4 + 3] = 0.f;
        }

        gl.Disable(kGL_BLEND);
        gl.UseProgram(updateProg);
        gl.BindFramebuffer(kGL_FRAMEBUFFER, stateFbo[1 - readIdx]);
        gl.Viewport(0, 0, kGridW, kGridH);
        gl.ActiveTexture(kGL_TEXTURE0);
        gl.BindTexture(kGL_TEXTURE_2D, stateTex[readIdx]);
        gl.Uniform1f(u_uTime, smokeTime);
        gl.Uniform1f(u_uDt, dt);
        gl.Uniform1f(u_uOriginX, originX);
        gl.Uniform1f(u_uOriginY, -1.05f);
        gl.Uniform1f(u_uEmitting, emitting ? 1.f : 0.f);
        gl.Uniform1i(u_uDragCount, dc);
        if (dc > 0) {
            gl.Uniform4fv(u_uDragPosRad, dc, posRad);
            gl.Uniform4fv(u_uDragVelSpin, dc, velSpin);
        }
        gl.BindVertexArray(updateVao);
        gl.DrawArrays(kGL_TRIANGLE_STRIP, 0, 4);
        gl.BindVertexArray(0);
        gl.BindFramebuffer(kGL_FRAMEBUFFER, 0);
        readIdx = 1 - readIdx;
    }

    bool renderAndReadback(int W, int H, int smokeRegionH, float originX, float emberScreenY, bool syncRead) {
        const int targetW = std::max(64, std::min(W, 1600));
        const int targetH = std::max(64, (int)std::lround((double)targetW * (double)smokeRegionH / std::max(1.0, (double)W)));
        if (!ensureColorTarget(targetW, targetH)) return false;
        if (!makeCurrent()) return false;

        gl.BindFramebuffer(kGL_FRAMEBUFFER, colorFbo);
        gl.Viewport(0, 0, fboW, fboH);
        gl.ClearColor(0.f, 0.f, 0.f, 0.f);
        gl.Clear(kGL_COLOR_BUFFER_BIT);

        gl.Enable(kGL_BLEND);
        gl.BlendEquation(kGL_FUNC_ADD);
        gl.BlendFunc(kGL_ONE, kGL_ONE_MINUS_SRC_ALPHA);
        gl.Enable(kGL_PROGRAM_POINT_SIZE);
        gl.Enable(kGL_POINT_SPRITE);

        gl.UseProgram(renderProg);
        gl.ActiveTexture(kGL_TEXTURE0);
        gl.BindTexture(kGL_TEXTURE_2D, stateTex[readIdx]);

        const float emberFboNdcY = 1.f - 2.f * (emberScreenY / std::max(1.f, (float)smokeRegionH));
        const float plumeH = std::max(1.f, emberScreenY);
        const float pxRatio = (float)fboW / std::max(1.f, (float)W);
        gl.Uniform2f(u_rCssRes, (float)W, plumeH * 1.15f);
        gl.Uniform1f(u_rPixelRatio, pxRatio);
        gl.Uniform1f(u_rPointSizeLimit, pointSizeLimit);
        gl.Uniform1f(u_rOriginX, originX);
        gl.Uniform1f(u_rEmberNdcY, emberFboNdcY);

        gl.BindVertexArray(renderVao);
        gl.DrawArrays(kGL_POINTS, 0, kParticleCount);
        gl.BindVertexArray(0);
        gl.Disable(kGL_BLEND);
        gl.UseProgram(0);

        gl.PixelStorei(kGL_PACK_ALIGNMENT, 4);
        if (syncRead || !pbo[0] || !gl.MapBuffer || !gl.UnmapBuffer || !pboPrimed) {
            gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, 0);
            gl.ReadPixels(0, 0, fboW, fboH, kGL_BGRA, kGL_UNSIGNED_BYTE, cpuPixels.data());
            hasPixels = true;
            if (!syncRead && pbo[0]) {
                gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, pbo[pboIdx]);
                gl.ReadPixels(0, 0, fboW, fboH, kGL_BGRA, kGL_UNSIGNED_BYTE, nullptr);
                gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, 0);
                pboPrimed = true;
                pboIdx = 1 - pboIdx;
            }
        } else {
            gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, pbo[pboIdx]);
            gl.ReadPixels(0, 0, fboW, fboH, kGL_BGRA, kGL_UNSIGNED_BYTE, nullptr);
            gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, pbo[1 - pboIdx]);
            void* mapped = gl.MapBuffer(kGL_PIXEL_PACK_BUFFER, kGL_READ_ONLY);
            if (mapped) {
                std::memcpy(cpuPixels.data(), mapped, cpuPixels.size());
                gl.UnmapBuffer(kGL_PIXEL_PACK_BUFFER);
                hasPixels = true;
            }
            gl.BindBuffer(kGL_PIXEL_PACK_BUFFER, 0);
            pboIdx = 1 - pboIdx;
        }
        gl.BindFramebuffer(kGL_FRAMEBUFFER, 0);
        return hasPixels;
    }

    void shutdown() {
        if (hglrc && hdc && gl.wglMakeCurrent) {
            gl.wglMakeCurrent(hdc, hglrc);
            if (pbo[0] && gl.DeleteBuffers) { gl.DeleteBuffers(2, pbo); pbo[0] = pbo[1] = 0; }
            if (colorFbo && gl.DeleteFramebuffers) { gl.DeleteFramebuffers(1, &colorFbo); colorFbo = 0; }
            if (colorTex && gl.DeleteTextures) { gl.DeleteTextures(1, &colorTex); colorTex = 0; }
            if (stateTex[0] && gl.DeleteTextures) { gl.DeleteTextures(2, stateTex); stateTex[0] = stateTex[1] = 0; }
            if (stateFbo[0] && gl.DeleteFramebuffers) { gl.DeleteFramebuffers(2, stateFbo); stateFbo[0] = stateFbo[1] = 0; }
            if (quadVbo && gl.DeleteBuffers) { gl.DeleteBuffers(1, &quadVbo); quadVbo = 0; }
            if (updateVao && gl.DeleteVertexArrays) { gl.DeleteVertexArrays(1, &updateVao); updateVao = 0; }
            if (renderVao && gl.DeleteVertexArrays) { gl.DeleteVertexArrays(1, &renderVao); renderVao = 0; }
            if (updateProg && gl.DeleteProgram) { gl.DeleteProgram(updateProg); updateProg = 0; }
            if (renderProg && gl.DeleteProgram) { gl.DeleteProgram(renderProg); renderProg = 0; }
            gl.wglMakeCurrent(nullptr, nullptr);
        }
        if (hglrc && gl.wglDeleteContext) { gl.wglDeleteContext(hglrc); hglrc = nullptr; }
        if (hdc && dummyHwnd) { ReleaseDC(dummyHwnd, hdc); hdc = nullptr; }
        if (dummyHwnd) { DestroyWindow(dummyHwnd); dummyHwnd = nullptr; }
        gl.unload();
        ready = false;
        attempted = false;
        hasPixels = false;
        pboPrimed = false;
        fboW = fboH = 0;
        cpuPixels.clear();
        drags.clear();
    }
};

#endif // _WIN32

struct IncenseRuntime {
#ifdef _WIN32
    GpuSmokeContext gpu;
#endif
    Bitmap smokeBmp;
    std::vector<AshParticle> ash;
    Phase prevPhase = Phase::Setup;
    bool stateInitialized = false;
    bool smokeResetRequested = false;
    bool shotPrewarmed = false;
    float setupAlpha = 1.f;
    float incenseAlpha = 0.14f;
    float emberHeat = 0.f;
    float peekAlpha = 0.f;
    float doneAlpha = 0.f;
    float simTime = 0.f;
    float smokeDrainSec = 0.f;
    float ashSpawnAccum = 0.f;
    uint32_t rng = 0x51A7C0DEu;

    float nextRand() {
        rng = hashU32(rng + 0x9E3779B9u);
        return (float)(rng & 0x00FFFFFFu) / 16777215.f;
    }
};

inline IncenseRuntime& rt() {
    static IncenseRuntime s;
    return s;
}

inline void fillRadialGlow(Gfx& g, float cx, float cy, float rx, float ry, const Color& inner, const Color& mid, const Color& outer) {
    g.radialEllipse(cx, cy, rx, ry, 0.f, 0.f, {{0.00f, inner}, {0.42f, mid}, {1.00f, outer}});
}

inline void drawCenteredText(Gfx& g, FontId f, float size, float x, float y, float w, float h,
                             const std::wstring& s, const Color& col, float tracking = 0.f) {
    if (col.a <= 0.003f || s.empty()) return;
    const float base = y + h * 0.5f + g.capHeight(f, size) * 0.5f;
    g.text(f, size, x + w * 0.5f, base, s, col, Align::Center, tracking);
}

inline void drawIncenseStick(Gfx& g, IncenseRuntime& ir, float xL, float xR, float yMid, float th, float prog) {
    const float vis = ir.incenseAlpha;
    if (vis <= 0.01f) return;
    const float ex = lerpf(xL, xR, prog);
    const float halfTh = th * 0.5f;

    const float pulse = 0.92f + 0.08f * std::sin(ir.simTime * 5.2f) * std::cos(ir.simTime * 2.9f);
    const float heat = ir.emberHeat * pulse;
    if (heat > 0.01f) {
        fillRadialGlow(g, ex, yMid, 48.f, 38.f,
                       Color{1.00f, 0.44f, 0.08f, 0.22f * heat},
                       Color{0.85f, 0.24f, 0.03f, 0.06f * heat},
                       Color{0.0f, 0.0f, 0.0f, 0.f});
    }

    // Unburned right charcoal-sandalwood stick
    if (xR - ex > 1.0f) {
        const float rx0 = ex, rw = xR - ex;
        g.pushRoundRectClip(rx0, yMid - halfTh, rw, th, halfTh);
        g.vGradient3Rect(rx0, yMid - halfTh, rw, th,
                         Color{0.20f, 0.19f, 0.18f, 0.96f * vis},
                         Color{0.11f, 0.105f, 0.10f, 0.98f * vis},
                         Color{0.045f, 0.042f, 0.04f, 0.98f * vis}, 0.46f);
        if (heat > 0.02f) {
            const float litW = std::min(rw, 24.f);
            g.radialEllipse(rx0, yMid, litW, th * 1.15f, 0.f, 0.f,
                            {{0.0f, Color{1.0f, 0.45f, 0.10f, 0.56f * heat}},
                             {1.0f, Color{1.0f, 0.30f, 0.05f, 0.00f}}});
        }
        g.popRoundRectClip();
    }

    // Burned left ash trail (3-pass textured organic wavy ash + tiny specks)
    if (ex - xL > 1.5f) {
        const float ashLen = ex - xL;
        const int segs = std::max(6, (int)(ashLen / 4.5f));
        auto ashY = [&](float px) -> float {
            const float u = (px - xL) / std::max(1.f, xR - xL);
            const float taper = smoothstepF(0.f, 0.04f, (ex - px) / std::max(1.f, xR - xL));
            return yMid + (std::sin(u * 29.f) * 0.65f + std::cos(u * 61.f + 1.2f) * 0.40f + std::sin(u * 13.f) * 0.45f) * taper;
        };
        const Color darkAsh{0.24f, 0.235f, 0.225f, 0.92f * vis};
        for (int i = 0; i < segs; ++i) {
            const float t0 = (float)i / (float)segs, t1 = (float)(i + 1) / (float)segs;
            const float x0 = lerpf(xL, ex, t0), x1 = lerpf(xL, ex, t1);
            const float wSeg = th * (0.82f + 0.18f * hashF((uint32_t)i * 19u + 7u));
            g.line(x0, ashY(x0) + 0.55f, x1, ashY(x1) + 0.55f, darkAsh, wSeg, false);
        }
        for (int i = 0; i < segs; ++i) {
            const float t0 = (float)i / (float)segs, t1 = (float)(i + 1) / (float)segs;
            const float x0 = lerpf(xL, ex, t0), x1 = lerpf(xL, ex, t1);
            const float grain = 0.47f + 0.16f * hashF((uint32_t)i * 37u + 13u);
            const float nearEmber = std::exp(-((ex - x1) * (ex - x1)) / (14.f * 14.f)) * heat;
            const Color midCol{
                lerpf(grain, 0.95f, nearEmber * 0.55f),
                lerpf(grain * 0.99f, 0.54f, nearEmber * 0.55f),
                lerpf(grain * 0.96f, 0.26f, nearEmber * 0.55f),
                0.95f * vis
            };
            const float wSeg = th * (0.74f + 0.18f * hashF((uint32_t)i * 53u + 3u));
            g.line(x0, ashY(x0), x1, ashY(x1), midCol, wSeg, false);
        }
        for (int i = 0; i < segs; ++i) {
            const float t0 = (float)i / (float)segs, t1 = (float)(i + 1) / (float)segs;
            const float x0 = lerpf(xL, ex, t0), x1 = lerpf(xL, ex, t1);
            const float hi = 0.64f + 0.16f * hashF((uint32_t)i * 71u + 5u);
            g.line(x0, ashY(x0) - halfTh * 0.38f, x1, ashY(x1) - halfTh * 0.38f,
                   Color{hi, hi * 0.99f, hi * 0.95f, 0.60f * vis}, std::max(1.f, th * 0.24f), false);

            if (hashF((uint32_t)i * 113u + 29u) > 0.68f) {
                const float cx = lerpf(x0, x1, hashF((uint32_t)i * 97u));
                const float cy = ashY(cx) + halfTh + 1.2f + hashF((uint32_t)i * 41u) * 3.8f;
                const float cr = 0.55f + hashF((uint32_t)i * 83u) * 0.85f;
                g.fillCircle(cx, cy, cr, Color{0.50f, 0.49f, 0.47f, 0.45f * vis});
            }
        }
    }

    // Living glowing ember core
    if (heat > 0.01f) {
        const float hc = clamp01(heat);
        fillRadialGlow(g, ex, yMid, 16.f, 13.f,
                       Color{1.00f, 0.56f, 0.14f, 0.72f * hc},
                       Color{0.92f, 0.28f, 0.04f, 0.24f * hc},
                       Color{0.0f, 0.0f, 0.0f, 0.f});
        const float ew = th * 1.22f, eh = halfTh * 1.15f;
        g.radialEllipse(ex - 0.5f, yMid, ew, eh, 0.f, 0.f,
                        {{0.0f, Color{1.00f, 0.38f, 0.06f, 0.92f * hc}},
                         {0.8f, Color{1.00f, 0.38f, 0.06f, 0.85f * hc}},
                         {1.0f, Color{1.00f, 0.38f, 0.06f, 0.0f}}});
        g.radialEllipse(ex, yMid, ew * 0.68f, eh * 0.78f, 0.f, 0.f,
                        {{0.0f, Color{1.00f, 0.74f, 0.28f, 0.98f * hc}},
                         {0.8f, Color{1.00f, 0.74f, 0.28f, 0.90f * hc}},
                         {1.0f, Color{1.00f, 0.74f, 0.28f, 0.0f}}});
        const float whiteHot = smoothstepF(0.35f, 1.0f, heat);
        if (whiteHot > 0.01f) {
            g.fillCircle(ex + 0.3f, yMid - 0.2f, std::max(1.2f, eh * 0.46f), Color{1.00f, 0.96f, 0.84f, 0.98f * whiteHot});
        }
    }

    // Subtle falling ash specks
    for (const auto& p : ir.ash) {
        const float al = clamp01(p.life / p.maxLife);
        g.fillCircle(p.x, p.y, p.sz, Color{0.56f, 0.55f, 0.52f, al * 0.52f * vis});
    }
}

} // namespace incense_detail

// ============================================================================
//  Public Incense Focus API (declared in scene.h / app.h)
// ============================================================================

bool incenseParseCustomDuration(const std::wstring& s, int& outSeconds) {
    if (s.empty()) return false;
    std::vector<int> parts;
    int cur = 0; bool hasDigit = false;
    for (wchar_t ch : s) {
        if (ch >= L'0' && ch <= L'9') {
            cur = cur * 10 + (int)(ch - L'0');
            if (cur > 100000) return false;
            hasDigit = true;
        } else if (ch == L':') {
            parts.push_back(hasDigit ? cur : 0);
            cur = 0; hasDigit = false;
            if (parts.size() > 2) return false;
        } else return false;
    }
    if (!hasDigit && parts.empty()) return false;
    parts.push_back(hasDigit ? cur : 0);
    int total = 0;
    if (parts.size() == 1) total = parts[0] * 60;
    else if (parts.size() == 2) { if (parts[1] >= 60 && parts[0] > 0) return false; total = parts[0] * 60 + parts[1]; }
    else if (parts.size() == 3) { if (parts[1] >= 60 || parts[2] >= 60) return false; total = parts[0] * 3600 + parts[1] * 60 + parts[2]; }
    if (total < 5 || total > 12 * 3600) return false;
    outSeconds = total;
    return true;
}

void incensePlayChime(bool softIgnite) {
#ifdef _WIN32
    std::thread([softIgnite]() {
        constexpr int sr = 44100;
        const float dur = softIgnite ? 0.65f : 4.2f;
        const int n = (int)(sr * dur);
        std::vector<int16_t> pcm((size_t)n * 2u, 0);
        struct Partial { float f, amp, decay, pan; };
        const Partial pBell[] = {
            {261.63f, 0.34f, 1.05f,  0.00f},
            {263.10f, 0.16f, 1.25f,  0.18f},
            {523.25f, 0.14f, 1.85f, -0.15f},
            {784.00f, 0.08f, 2.60f,  0.22f},
            {1174.6f, 0.04f, 3.80f, -0.18f},
            {1568.0f, 0.02f, 5.20f,  0.10f},
        };
        const Partial pSpark[] = {
            {392.0f, 0.10f, 5.5f,  0.00f},
            {587.3f, 0.06f, 7.2f,  0.12f},
            {880.0f, 0.03f, 9.5f, -0.12f},
        };
        const Partial* parts = softIgnite ? pSpark : pBell;
        const int pc = softIgnite ? 3 : 6;
        for (int i = 0; i < n; ++i) {
            const float t = (float)i / (float)sr;
            const float atk = softIgnite ? incense_detail::smoothstepF(0.f, 0.018f, t) : incense_detail::smoothstepF(0.f, 0.025f, t);
            const float tail = 1.f - incense_detail::smoothstepF(dur - 0.35f, dur, t);
            float L = 0.f, R = 0.f;
            for (int k = 0; k < pc; ++k) {
                const float env = std::exp(-t * parts[k].decay) * atk * tail;
                const float beat = 1.f + 0.08f * std::sin(2.f * incense_detail::kPi * (1.8f + 0.5f * k) * t);
                const float s = std::sin(2.f * incense_detail::kPi * parts[k].f * t) * parts[k].amp * env * beat;
                L += s * (1.f - std::max(0.f, parts[k].pan));
                R += s * (1.f + std::min(0.f, parts[k].pan));
            }
            const float vol = softIgnite ? 0.55f : 0.72f;
            pcm[(size_t)i * 2u]     = (int16_t)incense_detail::clampv((int)std::lround(L * vol * 32767.f), -32767, 32767);
            pcm[(size_t)i * 2u + 1] = (int16_t)incense_detail::clampv((int)std::lround(R * vol * 32767.f), -32767, 32767);
        }
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 2;
        wf.nSamplesPerSec = sr;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = 4;
        wf.nAvgBytesPerSec = sr * 4;
        HWAVEOUT hwo = nullptr;
        if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !hwo) return;
        WAVEHDR wh{};
        wh.lpData = (LPSTR)pcm.data();
        wh.dwBufferLength = (DWORD)(pcm.size() * sizeof(int16_t));
        if (waveOutPrepareHeader(hwo, &wh, sizeof(wh)) == MMSYSERR_NOERROR) {
            if (waveOutWrite(hwo, &wh, sizeof(wh)) == MMSYSERR_NOERROR) {
                while ((wh.dwFlags & WHDR_DONE) == 0) Sleep(25);
            }
            waveOutUnprepareHeader(hwo, &wh, sizeof(wh));
        }
        waveOutClose(hwo);
    }).detach();
#else
    (void)softIgnite;
#endif
}

bool incenseCommitCustom(App& a) {
    if (!a.incenseCustomEdit) return true;
    int parsed = 0;
    if (incenseParseCustomDuration(a.incenseCustomInput, parsed)) {
        a.focusSetDuration((double)parsed);
        a.incenseCustomEdit = false;
        a.incenseCustomInput.clear();
        return true;
    }
    if (a.incenseCustomInput.empty()) {
        a.incenseCustomEdit = false;
        return true;
    }
    return false;
}

void incenseLight(App& a) {
    if (!incenseCommitCustom(a)) {
        a.setToast(L"Enter 5s \x2013 12h (e.g. 0:45 or 12:30)", 2.8);
        return;
    }
    auto& ir = incense_detail::rt();
    const bool fromFresh = (incense_detail::derivePhase(a) == incense_detail::Phase::Setup || a.focus.finished);
    if (a.focus.finished) a.focusReset();
    if (!a.focus.running) a.focusStartPause();
    a.incensePeek = false;
    a.incenseDrag = false;
    if (fromFresh) {
        ir.smokeResetRequested = true;
        ir.ash.clear();
        ir.doneAlpha = 0.f;
        if (!a.isSaver && !a.incenseShotMode) incensePlayChime(true);
    }
}

void incensePushDrag(const App& a, float x0, float y0, float x1, float y1, int w, int h) {
#ifdef _WIN32
    auto& ir = incense_detail::rt();
    if (!ir.gpu.ready) return;
    const float dt = incense_detail::clampv((float)a.dt, 0.008f, 0.05f);
    ir.gpu.addDragStroke(x0, y0, x1, y1, dt, w, h);
#else
    (void)a; (void)x0; (void)y0; (void)x1; (void)y1; (void)w; (void)h;
#endif
}

bool incenseHasActiveSmoke() {
    const auto& ir = incense_detail::rt();
    return ir.emberHeat > 0.01f || ir.smokeDrainSec > 0.05f;
}

bool incenseNeedsAnim(const App& a) {
    if (a.st.face != FACE_FOCUS || a.st.focusStyle != 1) return false;
    const auto& ir = incense_detail::rt();
    const auto ph = incense_detail::derivePhase(a);
    if (ph == incense_detail::Phase::Burning) return true;
    if (ir.emberHeat > 0.01f || ir.smokeDrainSec > 0.05f) return true;
    if (a.incenseCustomEdit) return true;
    const float tgtSetup = (ph == incense_detail::Phase::Setup) ? 1.f : 0.f;
    const float tgtPeek = ((ph == incense_detail::Phase::Burning && a.incensePeek) || ph == incense_detail::Phase::Paused) ? 1.f : 0.f;
    const float tgtDone = (ph == incense_detail::Phase::Extinguished && ir.emberHeat < 0.25f) ? 1.f : 0.f;
    if (std::fabs(ir.setupAlpha - tgtSetup) > 0.005f) return true;
    if (std::fabs(ir.peekAlpha - tgtPeek) > 0.005f) return true;
    if (std::fabs(ir.doneAlpha - tgtDone) > 0.005f) return true;
    return !ir.ash.empty();
}

void incenseRelease(gfx::Gfx& g) {
    g.freeBitmap(incense_detail::rt().smokeBmp);
}

void incenseShutdown() {
#ifdef _WIN32
    incense_detail::rt().gpu.shutdown();
#endif
}

void renderFocusIncense(App& a, gfx::Gfx& g, int w, int h) {
    using namespace gfx;
    using namespace incense_detail;

    IncenseRuntime& ir = rt();
    const float W = (float)w, H = (float)h;
    const float sc = clampv(std::min(W / 1280.f, H / 720.f), 0.68f, 1.30f);
    const Phase ph = derivePhase(a);
    const float prog = focusProgress01(a, ph);
    const float dt = clampv((float)a.dt, 0.001f, 0.05f);
    ir.simTime += dt;

    // 1. Pitch-obsidian void matching the approved E3 vertical slice (oversized to stay seamless under burn-in pixel shift)
    g.fillRect(-32.f, -32.f, W + 64.f, H + 64.f, rgb(0x050607));

    float xL, xR, yMid, th;
    stickGeometry(w, h, xL, xR, yMid, th);
    const float ex = lerpf(xL, xR, prog);
    const float emberScreenY = yMid - th * 0.45f;
    const float originX = (ex / std::max(1.f, W)) * 2.f - 1.f;

    // 2. Ease transitions (or snap cleanly during headless --shot verification)
    const float tgtSetup = (ph == Phase::Setup) ? 1.f : 0.f;
    const float tgtIncense = (ph == Phase::Setup) ? 0.14f : 1.f;
    const float tgtPeek = ((ph == Phase::Burning && a.incensePeek) || ph == Phase::Paused) ? 1.f : 0.f;
    float tgtHeat = 0.f;
    if (ph == Phase::Burning) tgtHeat = 1.f;
    else if (ph == Phase::Paused) tgtHeat = 0.35f;

    if (a.incenseShotMode) {
        ir.setupAlpha = tgtSetup;
        ir.incenseAlpha = tgtIncense;
        ir.emberHeat = tgtHeat;
        ir.peekAlpha = tgtPeek;
        ir.doneAlpha = (ph == Phase::Extinguished) ? 1.f : 0.f;
        ir.smokeDrainSec = (ph == Phase::Burning || ph == Phase::Paused) ? 25.f : 0.f;
    } else {
        if (!ir.stateInitialized) {
            ir.setupAlpha = tgtSetup;
            ir.incenseAlpha = tgtIncense;
            ir.emberHeat = tgtHeat;
            ir.peekAlpha = tgtPeek;
            ir.doneAlpha = (ph == Phase::Extinguished) ? 1.f : 0.f;
            ir.prevPhase = ph;
            ir.stateInitialized = true;
            if (ph == Phase::Burning) ir.smokeDrainSec = 25.f;
        }
        ir.setupAlpha += (tgtSetup - ir.setupAlpha) * std::min(1.f, dt * (ph == Phase::Setup ? 3.8f : 2.2f));
        ir.incenseAlpha += (tgtIncense - ir.incenseAlpha) * std::min(1.f, dt * 1.9f);
        ir.peekAlpha += (tgtPeek - ir.peekAlpha) * std::min(1.f, dt * 6.5f);
        const float heatRate = (tgtHeat > ir.emberHeat) ? 1.9f : 0.95f;
        ir.emberHeat += (tgtHeat - ir.emberHeat) * std::min(1.f, dt * heatRate);
        if (tgtHeat == 0.f && ir.emberHeat < 0.025f) ir.emberHeat = 0.f;
        const float tgtDone = (ph == Phase::Extinguished && ir.emberHeat < 0.25f) ? 1.f : 0.f;
        ir.doneAlpha += (tgtDone - ir.doneAlpha) * std::min(1.f, dt * 1.8f);

        if (ph == Phase::Burning) {
            ir.smokeDrainSec = 25.f;
        } else if (ir.smokeDrainSec > 0.f) {
            ir.smokeDrainSec = std::max(0.f, ir.smokeDrainSec - dt);
        }
    }

    // 3. Hardware OpenGL 3.3 GPU smoke pass (131,072 particles — verbatim zlollo/realistic-webgl-smoke)
#ifdef _WIN32
    const bool wantSmoke = (ph == Phase::Burning || ph == Phase::Paused || ir.emberHeat > 0.01f || ir.smokeDrainSec > 0.05f);
    if (wantSmoke && ir.gpu.ensureInit()) {
        if (a.incenseShotMode && !ir.shotPrewarmed) {
            ir.gpu.resetParticles(originX, -1.05f, true);
            for (int k = 0; k < 660; ++k) ir.gpu.step(0.033f, originX, ph == Phase::Burning);
            ir.shotPrewarmed = true;
        } else if (ir.smokeResetRequested) {
            ir.gpu.resetParticles(originX, -1.05f, true);
            ir.smokeResetRequested = false;
        } else if (ir.prevPhase == Phase::Setup && ph == Phase::Burning) {
            // Re-entered a mid-session burning timer from another tab or restored state: quick staggered prewarm (zero clump)
            const bool midSession = (prog > 0.02f);
            ir.gpu.resetParticles(originX, -1.05f, true);
            if (midSession) {
                for (int k = 0; k < 480; ++k) ir.gpu.step(0.033f, originX, true);
            }
        }
        const bool emitting = (ph == Phase::Burning && ir.emberHeat > 0.12f);
        if (!a.incenseShotMode) {
            ir.gpu.step(dt, originX, emitting);
        }
        const int smokeRegionH = std::max(64, (int)std::ceil(H * 0.58f));
        if (ir.gpu.renderAndReadback(w, h, smokeRegionH, originX, emberScreenY, a.incenseShotMode)) {
            if (!ir.smokeBmp.bmp || ir.smokeBmp.w != ir.gpu.fboW || ir.smokeBmp.h != ir.gpu.fboH) {
                g.freeBitmap(ir.smokeBmp);
                ir.smokeBmp = g.makeBitmap(ir.gpu.cpuPixels.data(), ir.gpu.fboW, ir.gpu.fboH);
            } else {
                g.updateBitmap(ir.smokeBmp, ir.gpu.cpuPixels.data(), ir.gpu.fboW, ir.gpu.fboH);
            }
            if (ir.smokeBmp.bmp) {
                g.drawBitmapSubScaled(ir.smokeBmp, 0.f, 0.f, W, (float)smokeRegionH,
                                      0.f, 0.f, (float)ir.gpu.fboW, (float)ir.gpu.fboH, 1.f, true);
            }
        }
    }
#endif
    ir.prevPhase = ph;

    // 4. Subtle natural falling ash specks while burning
    if (ph == Phase::Burning && prog > 0.02f && !a.incenseShotMode) {
        ir.ashSpawnAccum += dt * 0.65f;
        while (ir.ashSpawnAccum >= 1.f) {
            ir.ashSpawnAccum -= 1.f;
            if (ir.nextRand() < 0.60f) {
                AshParticle p;
                p.x = ex - 2.f - ir.nextRand() * std::min(36.f, (ex - xL) * 0.35f);
                p.y = yMid + th * 0.45f;
                p.vx = (ir.nextRand() - 0.5f) * 6.f;
                p.vy = 14.f + ir.nextRand() * 20.f;
                p.maxLife = 1.7f + ir.nextRand() * 1.4f;
                p.life = p.maxLife;
                p.sz = 0.8f + ir.nextRand() * 0.8f;
                ir.ash.push_back(p);
            }
        }
    }
    for (size_t i = 0; i < ir.ash.size();) {
        auto& p = ir.ash[i];
        p.life -= dt;
        if (p.life <= 0.f) { ir.ash.erase(ir.ash.begin() + (ptrdiff_t)i); continue; }
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.vx += std::sin(ir.simTime * 3.1f + (float)i) * 3.5f * dt;
        p.vy = std::min(40.f, p.vy + 16.f * dt);
        ++i;
    }

    // 5. Incense stick, ash trail & living multi-layer ember
    drawIncenseStick(g, ir, xL, xR, yMid, th, prog);

    // 6. Subtle top-left live clock (respects Meridian's 12h/24h preference)
    {
        const ClockParts cp = clockParts(a);
        const std::wstring clk = cp.ampm.empty() ? cp.hm : (cp.hm + L" " + cp.ampm);
        const float cfs = 15.f * sc;
        g.text(F_LIGHT, cfs, 24.f * sc, 22.f * sc + g.capHeight(F_LIGHT, cfs), clk, Color{0.42f, 0.43f, 0.45f, 0.85f});
    }

    const float mx = a.mouseX - a.shiftX, my = a.mouseY - a.shiftY;
    const bool allowUI = !a.showSettings && !a.showHelp && !a.isSaver;
    auto overRect = [&](float rx, float ry, float rw, float rh) -> bool {
        return allowUI && mx >= rx && mx <= rx + rw && my >= ry && my <= ry + rh;
    };
    App* ap = &a;

    // 7. Duration Setup UI (softly dissolves away when incense is lit)
    const float sa = easeOutCubic(ir.setupAlpha);
    if (sa > 0.005f) {
        const float cx = W * 0.5f;
        const float drift = (1.f - sa) * 18.f * sc;
        const float topY = H * 0.20f - drift;
        const bool setupInteractive = (ph == Phase::Setup && sa > 0.45f && allowUI);
        const int targetSec = std::max(5, (int)std::lround(a.focus.durationSec));

        // Eyebrow
        drawCenteredText(g, F_MONO, 11.5f * sc, cx - 280.f * sc, topY, 560.f * sc, 24.f * sc,
                         a.incenseCustomEdit ? L"CUSTOM TIMER  \xB7  TYPE MM:SS OR MINUTES" : L"INCENSE FOCUS  \xB7  SET DURATION",
                         a.incenseCustomEdit ? Color{1.00f, 0.76f, 0.42f, 0.86f * sa} : Color{0.62f, 0.60f, 0.57f, 0.72f * sa}, 0.14f);

        // Big clickable time display / custom input box
        const float bx = cx - 154.f * sc, by = topY + 28.f * sc, bw = 308.f * sc, bh = 88.f * sc;
        const bool bigHov = setupInteractive && overRect(bx, by, bw, bh);
        int previewSec = targetSec;
        const bool customValid = !a.incenseCustomEdit || a.incenseCustomInput.empty() || incenseParseCustomDuration(a.incenseCustomInput, previewSec);

        if (a.incenseCustomEdit || bigHov) {
            g.fillRoundRect(bx, by, bw, bh, 14.f * sc, Color{1.f, 1.f, 1.f, (a.incenseCustomEdit ? 0.055f : 0.025f) * sa});
            const Color ringCol = a.incenseCustomEdit
                ? (customValid ? Color{1.00f, 0.68f, 0.32f, 0.55f * sa} : Color{0.95f, 0.34f, 0.28f, 0.68f * sa})
                : Color{1.f, 1.f, 1.f, 0.13f * sa};
            g.strokeRoundRect(bx + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, 14.f * sc, ringCol, std::max(1.f, sc));
        }
        const std::wstring disp = a.incenseCustomEdit ? a.incenseCustomInput : formatDurationW(targetSec);
        const float bigFs = 68.f * sc;
        drawCenteredText(g, F_LIGHT, bigFs, bx, by, bw, bh, disp,
                         customValid ? Color{0.95f, 0.93f, 0.89f, 0.96f * sa} : Color{0.96f, 0.52f, 0.46f, 0.94f * sa});

        // Centered hairline amber caret while typing custom duration
        if (a.incenseCustomEdit && (a.incenseShotMode || ((int)(ir.simTime * 2.0f) % 2 == 0))) {
            const float textW = disp.empty() ? 0.f : g.textWidth(F_LIGHT, bigFs, disp);
            const float caretX = bx + bw * 0.5f + textW * 0.5f + (disp.empty() ? 0.f : 4.f * sc);
            g.line(caretX, by + 18.f * sc, caretX, by + bh - 18.f * sc, Color{1.00f, 0.74f, 0.38f, 0.88f * sa}, std::max(1.5f, 1.8f * sc), false);
        }
        if (setupInteractive) {
            a.addAction(bx, by, bw, bh, [ap] {
                if (!ap->incenseCustomEdit) {
                    ap->incenseCustomEdit = true;
                    ap->incenseCustomInput.clear();
                }
            }, 0);
        }

        // Live custom validation helper
        if (a.incenseCustomEdit) {
            std::wstring hint;
            if (a.incenseCustomInput.empty()) hint = L"e.g. 0:45  \xB7  12:30  \xB7  40  \xB7  1:15:00";
            else if (customValid)             hint = L"= " + formatDurationW(previewSec) + L"   (ENTER TO LIGHT)";
            else                              hint = L"Enter 5s \x2013 12h  (e.g. 0:45 or 12:30)";
            drawCenteredText(g, F_MONO, 10.8f * sc, cx - 240.f * sc, topY + 118.f * sc, 480.f * sc, 20.f * sc, hint,
                             customValid ? Color{0.74f, 0.68f, 0.58f, 0.80f * sa} : Color{0.94f, 0.44f, 0.38f, 0.84f * sa}, 0.08f);
        }

        // Circular - / + steppers flanking big time
        auto drawRoundStep = [&](float rx, float ry, float sz, const wchar_t* sym, std::function<void()> fn) {
            const bool hov = setupInteractive && overRect(rx, ry, sz, sz);
            g.fillRoundRect(rx, ry, sz, sz, sz * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.11f : 0.045f) * sa});
            g.strokeRoundRect(rx + 0.5f, ry + 0.5f, sz - 1.f, sz - 1.f, sz * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.34f : 0.14f) * sa}, std::max(1.f, sc));
            drawCenteredText(g, F_LIGHT, 17.f * sc, rx, ry, sz, sz, sym, Color{0.88f, 0.86f, 0.82f, (hov ? 0.96f : 0.68f) * sa});
            if (setupInteractive) a.addAction(rx, ry, sz, sz, std::move(fn), 0);
        };
        const float stepSz = 38.f * sc, stepY = topY + 53.f * sc;
        drawRoundStep(cx - 210.f * sc, stepY, stepSz, L"\u2212", [ap] {
            ap->incenseCustomEdit = false; ap->incenseCustomInput.clear();
            const double cur = ap->focus.durationSec;
            const double delta = (cur <= 120.0) ? -15.0 : -60.0;
            ap->focusSetDuration(std::max(15.0, cur + delta));
            ap->cmd(CMD_SAVE);
        });
        drawRoundStep(cx + 172.f * sc, stepY, stepSz, L"+", [ap] {
            ap->incenseCustomEdit = false; ap->incenseCustomInput.clear();
            const double cur = ap->focus.durationSec;
            const double delta = (cur < 120.0) ? 15.0 : 60.0;
            ap->focusSetDuration(std::min(12.0 * 3600.0, cur + delta));
            ap->cmd(CMD_SAVE);
        });

        // Preset chips + Custom chip (responsive fit for narrow windows too)
        float cw = 54.f * sc, custW = 76.f * sc, ch = 28.f * sc, gap = 8.f * sc;
        float totalW = (float)kPresetCount * cw + custW + (float)kPresetCount * gap;
        if (totalW > W - 32.f * sc) {
            const float f = std::max(0.68f, (W - 32.f * sc) / totalW);
            cw *= f; custW *= f; gap *= f;
            totalW = (float)kPresetCount * cw + custW + (float)kPresetCount * gap;
        }
        float px = cx - totalW * 0.5f;
        const float py = topY + 144.f * sc;
        const float chipFs = 12.f * sc;
        bool matchedPreset = false;
        for (int i = 0; i < kPresetCount; ++i) {
            const bool active = !a.incenseCustomEdit && (targetSec == kPresets[i].seconds);
            if (active) matchedPreset = true;
            const bool hov = setupInteractive && overRect(px, py, cw, ch);
            const Color fill = active ? Color{1.00f, 0.62f, 0.24f, 0.18f * sa} : Color{1.f, 1.f, 1.f, (hov ? 0.09f : 0.035f) * sa};
            const Color rim  = active ? Color{1.00f, 0.68f, 0.32f, 0.62f * sa} : Color{1.f, 1.f, 1.f, (hov ? 0.26f : 0.11f) * sa};
            const Color txt  = active ? Color{1.00f, 0.82f, 0.56f, 0.96f * sa} : Color{0.72f, 0.72f, 0.72f, (hov ? 0.94f : 0.74f) * sa};
            g.fillRoundRect(px, py, cw, ch, ch * 0.5f, fill);
            g.strokeRoundRect(px + 0.5f, py + 0.5f, cw - 1.f, ch - 1.f, ch * 0.5f, rim, std::max(1.f, sc));
            drawCenteredText(g, F_MONO_M, chipFs, px, py, cw, ch, kPresets[i].label, txt, 0.04f);
            if (setupInteractive) {
                const int sec = kPresets[i].seconds;
                a.addAction(px, py, cw, ch, [ap, sec] {
                    ap->incenseCustomEdit = false;
                    ap->incenseCustomInput.clear();
                    ap->focusSetDuration((double)sec);
                    ap->cmd(CMD_SAVE);
                }, 0);
            }
            px += cw + gap;
        }
        {
            const bool custActive = a.incenseCustomEdit || !matchedPreset;
            const bool custHov = setupInteractive && overRect(px, py, custW, ch);
            const Color fill = custActive ? Color{1.00f, 0.62f, 0.24f, 0.18f * sa} : Color{1.f, 1.f, 1.f, (custHov ? 0.09f : 0.035f) * sa};
            const Color rim  = custActive ? Color{1.00f, 0.68f, 0.32f, 0.62f * sa} : Color{1.f, 1.f, 1.f, (custHov ? 0.26f : 0.11f) * sa};
            const Color txt  = custActive ? Color{1.00f, 0.82f, 0.56f, 0.96f * sa} : Color{0.72f, 0.72f, 0.72f, (custHov ? 0.94f : 0.74f) * sa};
            g.fillRoundRect(px, py, custW, ch, ch * 0.5f, fill);
            g.strokeRoundRect(px + 0.5f, py + 0.5f, custW - 1.f, ch - 1.f, ch * 0.5f, rim, std::max(1.f, sc));
            drawCenteredText(g, F_MONO_M, chipFs, px, py, custW, ch, L"Custom", txt, 0.04f);
            if (setupInteractive) {
                a.addAction(px, py, custW, ch, [ap] {
                    if (!ap->incenseCustomEdit) {
                        ap->incenseCustomEdit = true;
                        ap->incenseCustomInput.clear();
                    }
                }, 0);
            }
        }

        // LIGHT INCENSE button below the stick
        const float btnW = 198.f * sc, btnH = 42.f * sc;
        const float btnX = cx - btnW * 0.5f;
        const float btnY = H * 0.60f + (1.f - sa) * 14.f * sc;
        const bool startHov = setupInteractive && overRect(btnX, btnY, btnW, btnH);
        if (startHov) {
            fillRadialGlow(g, cx, btnY + btnH * 0.5f, 128.f * sc, 34.f * sc,
                           Color{1.0f, 0.54f, 0.18f, 0.18f * sa},
                           Color{0.9f, 0.32f, 0.06f, 0.05f * sa},
                           Color{0.f, 0.f, 0.f, 0.f});
        }
        g.fillRoundRect(btnX, btnY, btnW, btnH, btnH * 0.5f, Color{1.00f, 0.66f, 0.30f, (startHov ? 0.24f : 0.14f) * sa});
        g.strokeRoundRect(btnX + 0.5f, btnY + 0.5f, btnW - 1.f, btnH - 1.f, btnH * 0.5f, Color{1.00f, 0.72f, 0.38f, (startHov ? 0.82f : 0.48f) * sa}, std::max(1.f, sc));
        drawCenteredText(g, F_MONO_M, 12.2f * sc, btnX, btnY, btnW, btnH, L"LIGHT INCENSE", Color{0.98f, 0.89f, 0.76f, 0.96f * sa}, 0.12f);
        if (setupInteractive) {
            a.addAction(btnX, btnY, btnW, btnH, [ap] {
                incenseLight(*ap);
                ap->cmd(CMD_SAVE);
            }, 0);
        }

        drawCenteredText(g, F_MONO, 10.5f * sc, cx - 340.f * sc, btnY + btnH + 18.f * sc, 680.f * sc, 22.f * sc,
                         L"CLICK TIME OR CUSTOM TO ENTER MM:SS  \xB7  DRAG THROUGH SMOKE TO SWIRL",
                         Color{0.45f, 0.45f, 0.46f, 0.65f * sa}, 0.08f);
    }

    // 8. Space-to-Peek overlay (or Paused readout)
    if (ir.peekAlpha > 0.005f) {
        const float pa = easeOutCubic(ir.peekAlpha);
        const int rem = std::max(0, (int)std::ceil(a.focusRemaining()));
        const float py = yMid + 54.f * sc + (1.f - pa) * 8.f * sc;
        const float cx = W * 0.5f;
        drawCenteredText(g, F_LIGHT, 64.f * sc, cx - 190.f * sc, py, 380.f * sc, 76.f * sc,
                         formatDurationW(rem), Color{0.88f, 0.86f, 0.82f, 0.64f * pa});
        const int pct = (int)std::lround(prog * 100.f);
        wchar_t sub[64];
        swprintf(sub, 64, L"%ls  \xB7  %d%% BURNED", (ph == Phase::Paused) ? L"PAUSED" : L"REMAINING", pct);
        drawCenteredText(g, F_MONO, 11.5f * sc, cx - 190.f * sc, py + 72.f * sc, 380.f * sc, 22.f * sc,
                         sub, Color{0.56f, 0.55f, 0.53f, 0.60f * pa}, 0.14f);
        if (ph == Phase::Paused && allowUI && pa > 0.45f) {
            const float rbW = 148.f * sc, rbH = 34.f * sc, rbX = cx - rbW * 0.5f, rbY = py + 104.f * sc;
            const bool hov = overRect(rbX, rbY, rbW, rbH);
            g.fillRoundRect(rbX, rbY, rbW, rbH, rbH * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.11f : 0.045f) * pa});
            g.strokeRoundRect(rbX + 0.5f, rbY + 0.5f, rbW - 1.f, rbH - 1.f, rbH * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.34f : 0.16f) * pa}, std::max(1.f, sc));
            drawCenteredText(g, F_MONO_M, 11.5f * sc, rbX, rbY, rbW, rbH, L"RESUME", Color{0.92f, 0.89f, 0.84f, 0.88f * pa}, 0.12f);
            a.addAction(rbX, rbY, rbW, rbH, [ap] { ap->focusStartPause(); ap->cmd(CMD_SAVE); }, 0);
        }
    }

    // 9. Extinguished / Session Complete overlay
    if (ir.doneAlpha > 0.005f) {
        const float da = easeOutCubic(ir.doneAlpha);
        const float cx = W * 0.5f;
        const float cy = yMid + 56.f * sc + (1.f - da) * 10.f * sc;
        drawCenteredText(g, F_MONO, 11.8f * sc, cx - 260.f * sc, cy, 520.f * sc, 24.f * sc,
                         L"INCENSE EXTINGUISHED  \xB7  SESSION COMPLETE", Color{0.76f, 0.68f, 0.58f, 0.82f * da}, 0.14f);
        drawCenteredText(g, F_LIGHT, 16.f * sc, cx - 180.f * sc, cy + 28.f * sc, 360.f * sc, 28.f * sc,
                         formatDurationW((int)std::lround(a.focus.durationSec)) + L" focused", Color{0.62f, 0.62f, 0.63f, 0.74f * da});
        const float rbW = 184.f * sc, rbH = 36.f * sc, rbX = cx - rbW * 0.5f, rbY = cy + 70.f * sc;
        const bool hov = allowUI && da > 0.45f && overRect(rbX, rbY, rbW, rbH);
        g.fillRoundRect(rbX, rbY, rbW, rbH, rbH * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.11f : 0.045f) * da});
        g.strokeRoundRect(rbX + 0.5f, rbY + 0.5f, rbW - 1.f, rbH - 1.f, rbH * 0.5f, Color{1.f, 1.f, 1.f, (hov ? 0.34f : 0.16f) * da}, std::max(1.f, sc));
        drawCenteredText(g, F_MONO_M, 11.8f * sc, rbX, rbY, rbW, rbH, L"LIGHT ANOTHER", Color{0.90f, 0.88f, 0.84f, 0.88f * da}, 0.12f);
        if (allowUI && da > 0.45f) {
            a.addAction(rbX, rbY, rbW, rbH, [ap] {
                ap->focusReset();
                ap->incensePeek = false;
                ap->incenseDrag = false;
                ap->cmd(CMD_SAVE);
            }, 0);
        }
    }

    // 10. Subtle bottom hairline caption (fades away cleanly when Meridian's bottom dock rises)
    const float footVis = clamp01(1.f - a.dockT * 1.4f);
    if (footVis > 0.02f) {
        const float footLineY = H - 36.f * sc;
        g.line(0.f, footLineY, W, footLineY, Color{1.f, 1.f, 1.f, 0.055f * footVis}, 1.f, false);
        const std::wstring footTxt = (ph == Phase::Setup)
            ? L"INCENSE FOCUS  \xB7  ENTER TO LIGHT  \xB7  SETTINGS > FOCUS TO SWITCH"
            : L"BLIND FOCUS  \xB7  HOLD SPACE TO PEEK  \xB7  R RESET";
        drawCenteredText(g, F_MONO, 10.2f * sc, 0.f, footLineY + 2.f * sc, W, 32.f * sc,
                         footTxt, Color{0.36f, 0.37f, 0.39f, 0.82f * footVis}, 0.14f);
    }
}

} // namespace app
