// Cron - Evrensel Motor-Bağımsız D3D12 3D Karakter & Araç Çizicisi (Katman 2).
// Standart (modifiyesiz) larp, Gimzzy, VIctory, darner ve foxhound sürümlerinde dahi
// hiçbir .exe değişikliği gerektirmeden IDXGISwapChain::Present üzerinde 3D GLB çizer.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "avatar3d_dx12.h"
#include "avatar3d_model.h"
#include "../third_party/minhook/include/MinHook.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace avatar3d_model;

namespace avatar3d_dx12 {
namespace {

constexpr uintptr_t kRvaCamMat           = 0x0A02CF40ull;
constexpr uintptr_t kRvaCamFov           = 0x0A02CF90ull;
constexpr uintptr_t kRvaLocalPlayerPed   = 0x0AB56E38ull;
constexpr uintptr_t kRvaCurrentVehicle   = 0x0AB760C8ull;

constexpr uint32_t kFlagCharActive = 1u << 0;
constexpr uint32_t kFlagVehActive  = 1u << 1;
constexpr uint32_t kFlagLiveBones  = 1u << 2;
constexpr uint32_t kFlagGroundShad = 1u << 3;

constexpr uint32_t kMaxFrames = 4;
constexpr uint32_t kMaxSrvSlots = 256;
constexpr uint32_t kMaxBoneSlots = 8;
constexpr size_t   kBoneCbStride = sizeof(Mat4) * kMaxGpuBones; // 4096 bytes

struct DrawCB {
    float camPos[3];   float outMode; // 0=UNORM, 1=SRGB, 2=HDR16F
    float camRight[3]; float fx;
    float camFwd[3];   float fy;
    float camUp[3];    float pzA;
    float pzB;         float usePoint; float isShadow; float matClass;
    float sunDir[3];   float clockHr;
    float sunCol[3];   float vehLights;
    float skyCol[3];   float pad0;
    float gndCol[3];   float pad1;
};
static_assert(sizeof(DrawCB) % 4 == 0 && sizeof(DrawCB) / 4 == 36, "DrawCB size mismatch");

constexpr char kShaderHlsl[] = R"(
cbuffer DrawCB : register(b0) {
    float3 camPos;    float outMode;
    float3 camRight;  float fx;
    float3 camFwd;    float fy;
    float3 camUp;     float pzA;
    float  pzB;       float usePoint; float isShadow; float matClass;
    float3 sunDir;    float clockHr;
    float3 sunCol;    float vehLights;
    float3 skyCol;    float pad0;
    float3 gndCol;    float pad1;
};

struct GpuMat { float4 c0, c1, c2, c3; };
cbuffer BoneCB : register(b1) { GpuMat bones[64]; };

Texture2D<float4> albedoTex : register(t0);
SamplerState linSamp : register(s0);
SamplerState ptSamp  : register(s1);

struct VSIn {
    float3 pos     : POSITION;
    float3 norm    : NORMAL;
    float2 uv      : TEXCOORD0;
    float4 color   : COLOR0;
    uint4  joints  : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
};

struct PSIn {
    float4 svPos : SV_Position;
    float3 wPos  : TEXCOORD0;
    float3 wNorm : TEXCOORD1;
    float2 uv    : TEXCOORD2;
    float4 color : COLOR0;
};

float3 skinPos(uint j, float3 p) {
    GpuMat m = bones[min(j, 63u)];
    return m.c0.xyz * p.x + m.c1.xyz * p.y + m.c2.xyz * p.z + m.c3.xyz;
}
float3 skinDir(uint j, float3 n) {
    GpuMat m = bones[min(j, 63u)];
    return m.c0.xyz * n.x + m.c1.xyz * n.y + m.c2.xyz * n.z;
}

PSIn VSMain(VSIn v) {
    float4 bw = v.weights;
    float wsum = bw.x + bw.y + bw.z + bw.w;
    bw = (wsum > 1e-4) ? (bw / wsum) : float4(1.0, 0.0, 0.0, 0.0);

    float3 wPos = 0.0, wNorm = 0.0;
    if (bw.x > 1e-4) { wPos += skinPos(v.joints.x, v.pos) * bw.x; wNorm += skinDir(v.joints.x, v.norm) * bw.x; }
    if (bw.y > 1e-4) { wPos += skinPos(v.joints.y, v.pos) * bw.y; wNorm += skinDir(v.joints.y, v.norm) * bw.y; }
    if (bw.z > 1e-4) { wPos += skinPos(v.joints.z, v.pos) * bw.z; wNorm += skinDir(v.joints.z, v.norm) * bw.z; }
    if (bw.w > 1e-4) { wPos += skinPos(v.joints.w, v.pos) * bw.w; wNorm += skinDir(v.joints.w, v.norm) * bw.w; }

    PSIn o;
    float3 d = wPos - camPos;
    float vx = dot(d, camRight);
    float vy = dot(d, camUp);
    float vz = dot(d, camFwd);
    o.svPos = float4(vx * fx, vy * fy, vz * pzA + pzB, vz);
    o.wPos  = wPos;
    o.wNorm = wNorm;
    o.uv    = v.uv;
    o.color = v.color;
    return o;
}

float3 encodeOutput(float3 lit) {
    if (outMode > 1.5) return lit * 1.15;
    float3 tm = lit / (lit + 0.85);
    if (outMode > 0.5) return saturate(tm);
    return pow(saturate(tm), 1.0 / 2.2);
}

float4 PSMain(PSIn p) : SV_Target {
    if (isShadow > 0.5) {
        float r2 = dot(p.uv, p.uv);
        float peak = (matClass > 0.5) ? 0.38 : 0.56;
        float a = smoothstep(1.0, 0.14, r2) * peak;
        if (a < 0.01) discard;
        return float4(0.0, 0.0, 0.0, a);
    }

    float4 tex = (usePoint > 0.5) ? albedoTex.Sample(ptSamp, p.uv) : albedoTex.Sample(linSamp, p.uv);
    float alpha = tex.a * p.color.a;
    if (alpha < 0.08) discard;

    float3 albedo = pow(max(saturate(tex.rgb), 1e-4), 2.2) * saturate(p.color.rgb);
    float3 N = normalize(p.wNorm + float3(0.0, 0.0, 1e-5));
    float3 V = normalize(camPos - p.wPos);
    if (dot(N, V) < 0.0) N = -N;
    float3 L = normalize(sunDir);
    float3 H = normalize(L + V);
    float3 R = reflect(-V, N);

    float ndlRaw = dot(N, L);
    float ndl = saturate(ndlRaw);
    float ndv = saturate(dot(N, V));
    float ndh = saturate(dot(N, H));
    float hemi = saturate(N.z * 0.5 + 0.5);

    float vAO = lerp(0.55, 1.0, saturate(N.z * 0.55 + 0.62));
    float3 ambIrrad = lerp(gndCol, skyCol, hemi) * vAO * 0.82;
    float3 keyIrrad = sunCol * 1.65;
    float3 envRefl = lerp(gndCol * 0.65, skyCol * 1.15, saturate(R.z * 0.5 + 0.5));
    float3 backSun = saturate(dot(-V, L) * 0.75 + 0.25);
    float rim = pow(1.0 - ndv, 3.6) * backSun.x * (0.25 + 0.75 * hemi);

    int matId = int(round(matClass));
    float3 lit = 0.0;
    float outAlpha = 1.0;

    if (matId == 1) {
        float3 paintAlb = albedo * 0.88;
        float fres = 0.04 + 0.96 * pow(1.0 - ndv, 4.5);
        float specClear = pow(ndh, 150.0) * 1.90 * ndl;
        float specFlake = pow(ndh, 24.0) * 0.25 * ndl;
        float3 diff = paintAlb * (ambIrrad + keyIrrad * ndl);
        lit = diff * (1.0 - fres * 0.40)
            + envRefl * (0.05 + fres * 0.75) * (0.55 + 0.45 * vAO)
            + keyIrrad * (specClear + specFlake * (0.35 + 0.65 * paintAlb))
            + keyIrrad * (rim * 0.22);
    } else if (matId == 2) {
        float fres = 0.12 + 0.88 * pow(1.0 - ndv, 3.4);
        float spec = pow(ndh, 180.0) * 2.10 * ndl;
        lit = envRefl * (0.35 + fres * 0.75) + keyIrrad * spec;
        outAlpha = clamp(0.18 + fres * 0.42 + spec * 0.20, 0.16, 0.78);
    } else if (matId == 3) {
        float fres = 0.45 + 0.55 * pow(1.0 - ndv, 3.0);
        float spec = pow(ndh, 90.0) * 1.55 * ndl;
        float3 mt = clamp(albedo * 0.90, 0.30, 0.92);
        lit = mt * (ambIrrad * 0.30 + keyIrrad * (0.25 * ndl))
            + mt * envRefl * (0.45 + 0.55 * fres)
            + keyIrrad * spec;
    } else if (matId == 4) {
        float spec = pow(ndh, 14.0) * 0.09 * ndl;
        lit = (albedo * 0.78) * (ambIrrad * 0.92 + keyIrrad * (0.75 * ndl)) + keyIrrad * spec;
    } else if (matId == 5) {
        bool dusk = (clockHr < 6.8 || clockHr > 17.5);
        uint vl = uint(vehLights);
        bool headOn = ((vl & 1u) != 0u) || dusk;
        float3 em = headOn ? float3(3.4, 2.9, 2.0) : 0.0;
        lit = (albedo * 0.70) * (ambIrrad * 0.7 + keyIrrad * (0.7 * ndl)) + envRefl * 0.40 + em;
    } else if (matId == 6) {
        bool dusk = (clockHr < 6.8 || clockHr > 17.5);
        uint vl = uint(vehLights);
        bool brake = (vl & 2u) != 0u;
        float tailStr = brake ? 4.2 : (dusk ? 0.95 : 0.08);
        float3 em = float3(1.0, 0.04, 0.02) * tailStr;
        lit = (albedo * 0.78) * (ambIrrad * 0.7 + keyIrrad * (0.75 * ndl)) + envRefl * 0.25 + em;
    } else if (matId == 7) {
        lit = (albedo * 0.88) * (ambIrrad + keyIrrad * ndl) + envRefl * 0.14;
    } else {
        float luma = dot(albedo, float3(0.2126, 0.7152, 0.0722));
        float3 charAlb = lerp(float3(luma, luma, luma), albedo, 0.90) * 0.92;
        float sss = smoothstep(-0.15, 0.38, ndlRaw) * 0.16;
        float softSpec = pow(ndh, 22.0) * 0.07 * ndl;
        float sheen = pow(1.0 - ndv, 3.8) * 0.06 * (0.35 + 0.65 * hemi);
        lit = charAlb * (ambIrrad * 1.05 + keyIrrad * (ndl + sss))
            + skyCol * sheen
            + keyIrrad * (softSpec + rim * 0.25);
    }

    return float4(encodeOutput(lit), outAlpha);
}
)";

// --- Safe Guest Memory Readers ---

bool isReadableRange(uintptr_t addr, size_t len) {
    if (addr < 0x10000 || len == 0) return false;
    uintptr_t end = addr + len;
    if (end < addr) return false;
    uintptr_t cur = addr;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            return false;
        DWORD prot = mbi.Protect;
        if (prot & (PAGE_GUARD | PAGE_NOACCESS)) return false;
        if (!(prot & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                      PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
            return false;
        uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (rEnd <= cur) return false;
        cur = rEnd;
    }
    return true;
}

template <typename T>
bool safeRead(uintptr_t addr, T& out) {
    if (!isReadableRange(addr, sizeof(T))) return false;
    __try {
        std::memcpy(&out, reinterpret_cast<const void*>(addr), sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool decodeRageMat34(uintptr_t addr, EntityMat& out) {
    uint32_t raw[16]{};
    if (!safeRead(addr, raw)) return false;
    auto flt = [&](int i) { float f; std::memcpy(&f, &raw[i], 4); return f; };
    Vec3 right{flt(0), flt(1), flt(2)};
    Vec3 fwd{flt(4), flt(5), flt(6)};
    Vec3 up{flt(8), flt(9), flt(10)};
    uint32_t sec = raw[15];
    float sx = float(int16_t(sec & 0xFFFFu)) * 32.f;
    float sy = float(int16_t((sec >> 16) & 0xFFFFu)) * 32.f;
    Vec3 pos{flt(12) + sx, flt(13) + sy, flt(14)};
    if (!std::isfinite(right.x) || !std::isfinite(fwd.y) || !std::isfinite(up.z) ||
        !std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))
        return false;
    if (right.len() <= 0.2f || fwd.len() <= 0.2f || up.len() <= 0.2f)
        return false;
    out.right = right.normOr({1.f, 0.f, 0.f});
    out.fwd   = fwd.normOr({0.f, 1.f, 0.f});
    out.up    = up.normOr({0.f, 0.f, 1.f});
    out.pos   = pos;
    return true;
}

void readLiveBones(uintptr_t skelPtr, const int32_t boneIdx[kJointCount],
                   bool outHas[kJointCount], Vec3 outLocal[kJointCount]) {
    for (int i = 0; i < kJointCount; ++i) outHas[i] = false;
    if (skelPtr < 0x10000) return;
    uintptr_t buf = 0;
    uint32_t nBones = 0, nSlots = 0;
    if (!safeRead(skelPtr, buf) || !safeRead(skelPtr + 0x1D4, nBones) || !safeRead(skelPtr + 0x1D8, nSlots))
        return;
    if (buf < 0x10000 || nBones == 0 || nBones > 4096 || nSlots == 0 || nSlots > 4096) return;
    uintptr_t objBase = buf + size_t(nSlots + 1) * 0x30u;
    uintptr_t mapBase = buf + size_t(nSlots) * 0x60u + 0x30u;
    if (!isReadableRange(objBase, size_t(nSlots) * 0x30u) || !isReadableRange(mapBase, size_t(nBones) * 2u))
        return;
    __try {
        for (int j = 0; j < kJointCount; ++j) {
            int32_t b = boneIdx[j];
            if (b < 0 || uint32_t(b) >= nBones) continue;
            int16_t slot = *reinterpret_cast<const int16_t*>(mapBase + size_t(b) * 2u);
            if (slot < 0 || uint32_t(slot) >= nSlots) continue;
            const float* p = reinterpret_cast<const float*>(objBase + size_t(slot) * 0x30u + 0x10u);
            Vec3 v{p[0], p[1], p[2]};
            if (std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && v.len() < 8.f) {
                outHas[j] = true;
                outLocal[j] = v;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void sunAndSky(float hours, float sunDir[3], float sunCol[3], float skyCol[3], float gndCol[3]) {
    float h = std::fmod(hours, 24.f);
    if (h < 0.f) h += 24.f;
    float dayT = std::max(0.f, std::min(1.f, (h - 6.f) / 13.f));
    float az = dayT * 3.14159265f;
    float elev = std::sin(az);
    if (h > 5.5f && h < 19.6f) {
        Vec3 d = Vec3{std::cos(az) * 0.92f, -0.34f, 0.14f + elev * 0.88f}.normOr({0.4f, -0.3f, 0.8f});
        sunDir[0] = d.x; sunDir[1] = d.y; sunDir[2] = d.z;
        float warm = 1.f - elev;
        sunCol[0] = 1.00f + 0.25f * warm;
        sunCol[1] = 0.94f - 0.28f * warm;
        sunCol[2] = 0.84f - 0.46f * warm;
        skyCol[0] = 0.46f + 0.12f * elev;
        skyCol[1] = 0.62f + 0.12f * elev;
        skyCol[2] = 0.86f;
        gndCol[0] = 0.34f; gndCol[1] = 0.30f; gndCol[2] = 0.26f;
    } else {
        Vec3 d = Vec3{-0.3f, -0.4f, 0.85f}.normOr({0.f, 0.f, 1.f});
        sunDir[0] = d.x; sunDir[1] = d.y; sunDir[2] = d.z;
        sunCol[0] = 0.26f; sunCol[1] = 0.32f; sunCol[2] = 0.48f;
        skyCol[0] = 0.18f; skyCol[1] = 0.24f; skyCol[2] = 0.40f;
        gndCol[0] = 0.20f; gndCol[1] = 0.16f; gndCol[2] = 0.18f;
    }
}

// --- GPU Resource Wrappers ---

struct GpuBuf {
    ComPtr<ID3D12Resource> res;
    ComPtr<ID3D12Resource> upload;
    uint32_t size = 0;
    D3D12_RESOURCE_STATES finalState = D3D12_RESOURCE_STATE_COMMON;
    bool uploaded = false;
};

struct GpuTex {
    ComPtr<ID3D12Resource> res;
    ComPtr<ID3D12Resource> upload;
    uint32_t w = 1, h = 1, rowPitch = 256;
    uint32_t srvSlot = 0;
    bool uploaded = false;
};

struct GpuModel {
    Model model;
    GpuBuf vb, ib;
    std::vector<GpuTex> texs;
};

bool createBufPair(ID3D12Device* dev, const void* data, uint32_t bytes,
                   D3D12_RESOURCE_STATES finalState, GpuBuf& out) {
    out = GpuBuf{};
    out.size = bytes;
    out.finalState = finalState;
    D3D12_HEAP_PROPERTIES hpDef{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_HEAP_PROPERTIES hpUp{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = std::max<uint32_t>(bytes, 256u);
    rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.SampleDesc = {1, 0}; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    if (FAILED(dev->CreateCommittedResource(&hpDef, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_COMMON, nullptr,
                                            IID_PPV_ARGS(&out.res))))
        return false;
    if (FAILED(dev->CreateCommittedResource(&hpUp, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                            IID_PPV_ARGS(&out.upload))))
        return false;
    void* mapped = nullptr;
    D3D12_RANGE rNone{0, 0};
    if (FAILED(out.upload->Map(0, &rNone, &mapped))) return false;
    std::memcpy(mapped, data, bytes);
    out.upload->Unmap(0, nullptr);
    return true;
}

bool createTexPair(ID3D12Device* dev, ID3D12DescriptorHeap* srvHeap, uint32_t srvStep,
                   uint32_t slot, const RgbaImage& img, GpuTex& out) {
    out = GpuTex{};
    out.w = img.width; out.h = img.height;
    out.rowPitch = ((img.width * 4u) + 255u) & ~255u;
    out.srvSlot = slot;

    D3D12_HEAP_PROPERTIES hpDef{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = img.width; td.Height = img.height;
    td.DepthOrArraySize = 1; td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc = {1, 0};
    if (FAILED(dev->CreateCommittedResource(&hpDef, D3D12_HEAP_FLAG_NONE, &td,
                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                            IID_PPV_ARGS(&out.res))))
        return false;

    D3D12_HEAP_PROPERTIES hpUp{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC ud{};
    ud.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    ud.Width = uint64_t(out.rowPitch) * img.height;
    ud.Height = 1; ud.DepthOrArraySize = 1; ud.MipLevels = 1;
    ud.SampleDesc = {1, 0}; ud.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(dev->CreateCommittedResource(&hpUp, D3D12_HEAP_FLAG_NONE, &ud,
                                            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                            IID_PPV_ARGS(&out.upload))))
        return false;

    uint8_t* mapped = nullptr;
    D3D12_RANGE rNone{0, 0};
    if (FAILED(out.upload->Map(0, &rNone, reinterpret_cast<void**>(&mapped)))) return false;
    uint32_t srcStride = img.width * 4u;
    for (uint32_t y = 0; y < img.height; ++y) {
        std::memcpy(mapped + size_t(y) * out.rowPitch, img.rgba.data() + size_t(y) * srcStride, srcStride);
    }
    out.upload->Unmap(0, nullptr);

    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE ch = srvHeap->GetCPUDescriptorHandleForHeapStart();
    ch.ptr += SIZE_T(slot) * srvStep;
    dev->CreateShaderResourceView(out.res.Get(), &sv, ch);
    return true;
}

bool uploadGpuModel(ID3D12Device* dev, ID3D12DescriptorHeap* srvHeap, uint32_t srvStep,
                    uint32_t& nextSrvSlot, Model&& mdl, std::unique_ptr<GpuModel>& out) {
    auto gm = std::make_unique<GpuModel>();
    gm->model = std::move(mdl);
    if (!createBufPair(dev, gm->model.verts.data(),
                       uint32_t(gm->model.verts.size() * sizeof(GpuVertex)),
                       D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, gm->vb))
        return false;
    if (!createBufPair(dev, gm->model.indices.data(),
                       uint32_t(gm->model.indices.size() * sizeof(uint32_t)),
                       D3D12_RESOURCE_STATE_INDEX_BUFFER, gm->ib))
        return false;

    gm->texs.resize(gm->model.textures.size());
    for (size_t i = 0; i < gm->model.textures.size(); ++i) {
        uint32_t slot = nextSrvSlot;
        nextSrvSlot = (nextSrvSlot + 1) % kMaxSrvSlots;
        if (!createTexPair(dev, srvHeap, srvStep, slot, gm->model.textures[i], gm->texs[i]))
            return false;
    }
    out = std::move(gm);
    return true;
}

void recordPendingUploads(ID3D12GraphicsCommandList* cl, GpuModel& gm,
                          std::vector<ComPtr<ID3D12Resource>>& stagingHold) {
    auto doBuf = [&](GpuBuf& b) {
        if (b.uploaded || !b.upload) return;
        cl->CopyBufferRegion(b.res.Get(), 0, b.upload.Get(), 0, b.size);
        D3D12_RESOURCE_BARRIER bar{};
        bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bar.Transition.pResource = b.res.Get();
        bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        bar.Transition.StateAfter = b.finalState;
        cl->ResourceBarrier(1, &bar);
        stagingHold.push_back(b.upload);
        b.upload.Reset();
        b.uploaded = true;
    };
    doBuf(gm.vb);
    doBuf(gm.ib);
    for (auto& t : gm.texs) {
        if (t.uploaded || !t.upload) continue;
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = t.res.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = t.upload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        src.PlacedFootprint.Footprint.Width = t.w;
        src.PlacedFootprint.Footprint.Height = t.h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = t.rowPitch;
        cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        D3D12_RESOURCE_BARRIER bar{};
        bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bar.Transition.pResource = t.res.Get();
        bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        bar.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        cl->ResourceBarrier(1, &bar);
        stagingHold.push_back(t.upload);
        t.upload.Reset();
        t.uploaded = true;
    }
}

// --- Renderer State ---

struct FrameCtx {
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12Resource> backbuffer;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    ComPtr<ID3D12Resource> boneCb;
    uint8_t* boneCbMapped = nullptr;
    uint64_t fenceVal = 0;
    std::vector<ComPtr<ID3D12Resource>> staging;
};

struct Dx12Renderer {
    ID3D12Device* dev = nullptr;
    IDXGISwapChain3* sc3 = nullptr;
    uint32_t width = 0, height = 0, bufCount = 0;
    DXGI_FORMAT bbFmt = DXGI_FORMAT_R8G8B8A8_UNORM;

    ComPtr<ID3D12RootSignature> rootSig;
    ComPtr<ID3D12PipelineState> psoOpaque;
    ComPtr<ID3D12PipelineState> psoAlpha;
    ComPtr<ID3D12GraphicsCommandList> cmdList;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    uint64_t nextFence = 1;

    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    ComPtr<ID3D12DescriptorHeap> dsvHeap;
    ComPtr<ID3D12DescriptorHeap> srvHeap;
    uint32_t rtvStep = 0, srvStep = 0, nextSrvSlot = 0;
    ComPtr<ID3D12Resource> avDepth;
    D3D12_CPU_DESCRIPTOR_HANDLE avDsv{};

    FrameCtx frames[kMaxFrames];

    std::unique_ptr<GpuModel> shadowDisc;
    std::unique_ptr<GpuModel> steveModel;
    std::unique_ptr<GpuModel> robloxModel;
    std::unique_ptr<GpuModel> charGlb;
    std::string charGlbKey;
    uint32_t charGlbSeq = 0;
    std::unique_ptr<GpuModel> vehGlb;
    std::string vehGlbKey;
    uint32_t vehGlbSeq = 0;

    // Animation state
    std::chrono::steady_clock::time_point lastTime{};
    bool hasTime = false;
    float walkPhase = 0.f;
    std::vector<Quat> charSmooth;
    float wheelSpin = 0.f, steerSmooth = 0.f, doorFlSmooth = 0.f, doorFrSmooth = 0.f;
    float pitchSmooth = 0.f, rollSmooth = 0.f;
    float feetZPrev = 0.f;
    bool hasFeetZ = false;
    float vehGndSmooth = 0.44f;
    bool hasVehGnd = false;

    void waitFenceVal(uint64_t v) {
        if (!fence || v == 0 || fence->GetCompletedValue() >= v) return;
        fence->SetEventOnCompletion(v, fenceEvent);
        WaitForSingleObject(fenceEvent, 1500);
    }
    void flushAll() {
        for (uint32_t i = 0; i < kMaxFrames; ++i) waitFenceVal(frames[i].fenceVal);
    }
    void releaseSwapChainTargets() {
        flushAll();
        for (uint32_t i = 0; i < kMaxFrames; ++i) frames[i].backbuffer.Reset();
        avDepth.Reset();
        rtvHeap.Reset();
        dsvHeap.Reset();
        sc3 = nullptr;
        width = height = bufCount = 0;
    }
    void destroyAll() {
        flushAll();
        for (uint32_t i = 0; i < kMaxFrames; ++i) {
            if (frames[i].boneCb && frames[i].boneCbMapped) {
                frames[i].boneCb->Unmap(0, nullptr);
                frames[i].boneCbMapped = nullptr;
            }
            frames[i].alloc.Reset();
            frames[i].backbuffer.Reset();
            frames[i].boneCb.Reset();
            frames[i].staging.clear();
            frames[i].fenceVal = 0;
        }
        shadowDisc.reset(); steveModel.reset(); robloxModel.reset();
        charGlb.reset(); vehGlb.reset();
        avDepth.Reset();
        rtvHeap.Reset(); dsvHeap.Reset(); srvHeap.Reset();
        cmdList.Reset(); psoOpaque.Reset(); psoAlpha.Reset(); rootSig.Reset();
        fence.Reset();
        if (fenceEvent) { CloseHandle(fenceEvent); fenceEvent = nullptr; }
        dev = nullptr; sc3 = nullptr;
        width = height = bufCount = 0;
    }
};

CRITICAL_SECTION g_cs;
bool g_csInit = false;
FrameInput g_input{};
bool g_hooksAttempted = false;
bool g_hooksInstalled = false;
std::atomic<uint32_t> g_heartbeat{0};
char g_statusBuf[128] = "Katman 2 hazirlaniyor";
Dx12Renderer g_ren;

std::atomic<ID3D12CommandQueue*> g_directQueue{nullptr};
std::atomic<ID3D12Device*>       g_queueDev{nullptr};
thread_local bool g_inOurSubmit = false;
thread_local int  g_presentDepth = 0;

using FnExecuteCommandLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using FnPresent             = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using FnPresent1            = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using FnResizeBuffers       = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

FnExecuteCommandLists g_origExecute = nullptr;
FnPresent             g_origPresent = nullptr;
FnPresent1            g_origPresent1 = nullptr;
FnResizeBuffers       g_origResize = nullptr;

bool compilePipelines(ID3D12Device* dev, DXGI_FORMAT rtvFmt) {
    if (!g_ren.rootSig) {
        D3D12_ROOT_PARAMETER rp[3]{};
        rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        rp[0].Constants = {0, 0, sizeof(DrawCB) / 4};
        rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rp[1].Descriptor = {1, 0};
        rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

        D3D12_DESCRIPTOR_RANGE srvRange{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND};
        rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rp[2].DescriptorTable = {1, &srvRange};
        rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC ss[2]{};
        ss[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        ss[0].AddressU = ss[0].AddressV = ss[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        ss[0].ShaderRegister = 0; ss[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ss[0].MaxLOD = D3D12_FLOAT32_MAX;
        ss[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        ss[1].AddressU = ss[1].AddressV = ss[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        ss[1].ShaderRegister = 1; ss[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ss[1].MaxLOD = D3D12_FLOAT32_MAX;

        D3D12_ROOT_SIGNATURE_DESC rsd{};
        rsd.NumParameters = 3; rsd.pParameters = rp;
        rsd.NumStaticSamplers = 2; rsd.pStaticSamplers = ss;
        rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> sigBlob, errBlob;
        if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob)))
            return false;
        if (FAILED(dev->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
                                            IID_PPV_ARGS(&g_ren.rootSig))))
            return false;
    }

    ComPtr<ID3DBlob> vs, ps, err;
    if (FAILED(D3DCompile(kShaderHlsl, sizeof(kShaderHlsl) - 1, "cron_av_dx12.hlsl", nullptr, nullptr,
                          "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs, &err)))
        return false;
    if (FAILED(D3DCompile(kShaderHlsl, sizeof(kShaderHlsl) - 1, "cron_av_dx12.hlsl", nullptr, nullptr,
                          "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &err)))
        return false;

    D3D12_INPUT_ELEMENT_DESC il[] = {
        {"POSITION",     0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL",       0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD",     0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR",        0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT,      0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT",  0, DXGI_FORMAT_R8G8B8A8_UNORM,     0, 52, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = g_ren.rootSig.Get();
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pd.InputLayout = {il, _countof(il)};
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.DepthStencilState.DepthEnable = TRUE;
    pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    pd.SampleMask = UINT_MAX;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = rtvFmt;
    pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pd.SampleDesc = {1, 0};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    g_ren.psoOpaque.Reset();
    g_ren.psoAlpha.Reset();
    if (FAILED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_ren.psoOpaque))))
        return false;

    pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    pd.BlendState.RenderTarget[0].BlendEnable = TRUE;
    pd.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    pd.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    pd.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    pd.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ZERO;
    pd.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
    pd.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    return SUCCEEDED(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_ren.psoAlpha)));
}

bool ensureDeviceAndTargets(IDXGISwapChain* sc, ID3D12Device* dev) {
    ComPtr<IDXGISwapChain3> sc3;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) return false;
    DXGI_SWAP_CHAIN_DESC1 sd{};
    if (FAILED(sc3->GetDesc1(&sd))) return false;
    if (sd.Width < 64 || sd.Height < 64 || sd.BufferCount == 0 || sd.BufferCount > kMaxFrames)
        return false;

    if (g_ren.dev != dev) {
        g_ren.destroyAll();
        g_ren.dev = dev;
        g_ren.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_ren.fence))))
            return false;

        D3D12_DESCRIPTOR_HEAP_DESC sdh{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMaxSrvSlots,
                                       D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        if (FAILED(dev->CreateDescriptorHeap(&sdh, IID_PPV_ARGS(&g_ren.srvHeap)))) return false;
        g_ren.srvStep = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        for (uint32_t i = 0; i < kMaxFrames; ++i) {
            if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_ren.frames[i].alloc))))
                return false;
            D3D12_HEAP_PROPERTIES hpUp{D3D12_HEAP_TYPE_UPLOAD};
            D3D12_RESOURCE_DESC bd{};
            bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width = kBoneCbStride * kMaxBoneSlots;
            bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
            bd.SampleDesc = {1, 0}; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(dev->CreateCommittedResource(&hpUp, D3D12_HEAP_FLAG_NONE, &bd,
                                                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                    IID_PPV_ARGS(&g_ren.frames[i].boneCb))))
                return false;
            D3D12_RANGE rNone{0, 0};
            if (FAILED(g_ren.frames[i].boneCb->Map(0, &rNone, reinterpret_cast<void**>(&g_ren.frames[i].boneCbMapped))))
                return false;
        }
        if (FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_ren.frames[0].alloc.Get(),
                                          nullptr, IID_PPV_ARGS(&g_ren.cmdList))))
            return false;
        g_ren.cmdList->Close();
        uploadGpuModel(dev, g_ren.srvHeap.Get(), g_ren.srvStep, g_ren.nextSrvSlot, buildShadowDiscModel(), g_ren.shadowDisc);
    }

    if (g_ren.sc3 != sc3.Get() || g_ren.width != sd.Width || g_ren.height != sd.Height ||
        g_ren.bufCount != sd.BufferCount || g_ren.bbFmt != sd.Format) {
        bool fmtChanged = (!g_ren.psoOpaque || g_ren.bbFmt != sd.Format);
        g_ren.releaseSwapChainTargets();
        if (fmtChanged && !compilePipelines(dev, sd.Format)) return false;

        g_ren.sc3 = sc3.Get();
        g_ren.width = sd.Width; g_ren.height = sd.Height;
        g_ren.bufCount = sd.BufferCount; g_ren.bbFmt = sd.Format;

        D3D12_DESCRIPTOR_HEAP_DESC rdh{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, sd.BufferCount, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        D3D12_DESCRIPTOR_HEAP_DESC ddh{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        if (FAILED(dev->CreateDescriptorHeap(&rdh, IID_PPV_ARGS(&g_ren.rtvHeap)))) return false;
        if (FAILED(dev->CreateDescriptorHeap(&ddh, IID_PPV_ARGS(&g_ren.dsvHeap)))) return false;
        g_ren.rtvStep = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        D3D12_CPU_DESCRIPTOR_HANDLE rtvH = g_ren.rtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (uint32_t i = 0; i < sd.BufferCount; ++i) {
            if (FAILED(sc3->GetBuffer(i, IID_PPV_ARGS(&g_ren.frames[i].backbuffer)))) return false;
            dev->CreateRenderTargetView(g_ren.frames[i].backbuffer.Get(), nullptr, rtvH);
            g_ren.frames[i].rtv = rtvH;
            rtvH.ptr += g_ren.rtvStep;
        }

        D3D12_HEAP_PROPERTIES hpDef{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC dd{};
        dd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        dd.Width = sd.Width; dd.Height = sd.Height;
        dd.DepthOrArraySize = 1; dd.MipLevels = 1;
        dd.Format = DXGI_FORMAT_D32_FLOAT;
        dd.SampleDesc = {1, 0};
        dd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE dcv{};
        dcv.Format = DXGI_FORMAT_D32_FLOAT;
        dcv.DepthStencil.Depth = 0.0f;
        if (FAILED(dev->CreateCommittedResource(&hpDef, D3D12_HEAP_FLAG_NONE, &dd,
                                                D3D12_RESOURCE_STATE_DEPTH_WRITE, &dcv,
                                                IID_PPV_ARGS(&g_ren.avDepth))))
            return false;
        g_ren.avDsv = g_ren.dsvHeap->GetCPUDescriptorHandleForHeapStart();
        dev->CreateDepthStencilView(g_ren.avDepth.Get(), nullptr, g_ren.avDsv);
    }
    return true;
}

float outModeForFormat(DXGI_FORMAT fmt) {
    switch (fmt) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 2.f;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return 1.f;
    default: return 0.f;
    }
}

void renderOnPresent(IDXGISwapChain* sc) {
    FrameInput in;
    if (g_csInit) {
        EnterCriticalSection(&g_cs);
        in = g_input;
        LeaveCriticalSection(&g_cs);
    }
    if (in.gpuBridgeHeartbeat != 0 || in.pauseOrFadedOut || in.gameBase == 0) return;

    const bool drawCharWant = (in.charPreset != 0) && ((in.flags & kFlagCharActive) != 0);
    const bool drawVehWant  = (in.vehPreset != 0)  && ((in.flags & kFlagVehActive) != 0);
    if (!drawCharWant && !drawVehWant) return;

    ID3D12CommandQueue* queue = g_directQueue.load(std::memory_order_acquire);
    if (!queue) return;

    ComPtr<ID3D12Device> scDev;
    if (FAILED(sc->GetDevice(IID_PPV_ARGS(&scDev))) || !scDev || scDev.Get() != g_queueDev.load(std::memory_order_acquire))
        return;

    EntityMat cam{};
    if (!decodeRageMat34(uintptr_t(in.gameBase) + kRvaCamMat, cam)) return;
    float camFovDeg = 50.f;
    if (!safeRead(uintptr_t(in.gameBase) + kRvaCamFov, camFovDeg) || !std::isfinite(camFovDeg)) camFovDeg = 50.f;
    camFovDeg = std::max(20.f, std::min(120.f, camFovDeg));

    if (!ensureDeviceAndTargets(sc, scDev.Get())) return;

    UINT bbIdx = g_ren.sc3->GetCurrentBackBufferIndex();
    if (bbIdx >= g_ren.bufCount) return;
    FrameCtx& fctx = g_ren.frames[bbIdx];
    g_ren.waitFenceVal(fctx.fenceVal);
    fctx.staging.clear();

    // Update deltas
    auto now = std::chrono::steady_clock::now();
    float dt = g_ren.hasTime ? std::chrono::duration<float>(now - g_ren.lastTime).count() : 0.016f;
    g_ren.lastTime = now; g_ren.hasTime = true;
    dt = std::max(0.001f, std::min(0.1f, dt));
    if (in.pedSpeed > 0.2f) g_ren.walkPhase += dt * (3.5f + in.pedSpeed * 1.4f);
    if (std::fabs(in.vehSpeed) > 0.05f) g_ren.wheelSpin += (in.vehSpeed / 0.30f) * dt;
    float vehA = std::max(0.05f, std::min(1.f, 1.f - std::exp(-dt * 12.f)));
    g_ren.steerSmooth  += (std::max(-0.55f, std::min(0.55f, in.vehSteer * 0.48f)) - g_ren.steerSmooth) * vehA;
    g_ren.doorFlSmooth += (std::max(0.f, std::min(1.f, in.vehDoorFL)) - g_ren.doorFlSmooth) * vehA;
    g_ren.doorFrSmooth += (std::max(0.f, std::min(1.f, in.vehDoorFR)) - g_ren.doorFrSmooth) * vehA;
    float suspA = std::max(0.05f, std::min(1.f, 1.f - std::exp(-dt * 10.f)));
    float tPitch = std::max(-0.07f, std::min(0.07f, -in.vehAccel * 0.0045f));
    float tRoll  = std::max(-0.08f, std::min(0.08f, (in.vehSteer * std::min(std::fabs(in.vehSpeed), 18.f)) * -0.0055f));
    g_ren.pitchSmooth += (tPitch - g_ren.pitchSmooth) * suspA;
    g_ren.rollSmooth  += (tRoll - g_ren.rollSmooth) * suspA;

    // Lazy GLB load (cache by path+seq)
    if (drawCharWant) {
        if (in.charPreset == 1 && !g_ren.steveModel)
            uploadGpuModel(g_ren.dev, g_ren.srvHeap.Get(), g_ren.srvStep, g_ren.nextSrvSlot, buildSimpleBoxmanModel(true), g_ren.steveModel);
        else if (in.charPreset == 2 && !g_ren.robloxModel)
            uploadGpuModel(g_ren.dev, g_ren.srvHeap.Get(), g_ren.srvStep, g_ren.nextSrvSlot, buildSimpleBoxmanModel(false), g_ren.robloxModel);
        else if (in.charPreset == 3 && in.charGlbPath[0] != '\0') {
            std::string path(in.charGlbPath);
            if (g_ren.charGlbKey != path || g_ren.charGlbSeq != in.charGlbSeq) {
                g_ren.charGlbKey = path; g_ren.charGlbSeq = in.charGlbSeq;
                g_ren.charSmooth.clear();
                Model mdl; std::string err;
                if (loadGlbModel(path, false, mdl, err))
                    uploadGpuModel(g_ren.dev, g_ren.srvHeap.Get(), g_ren.srvStep, g_ren.nextSrvSlot, std::move(mdl), g_ren.charGlb);
                else g_ren.charGlb.reset();
            }
        }
    }
    if (drawVehWant && in.vehGlbPath[0] != '\0') {
        std::string path(in.vehGlbPath);
        if (g_ren.vehGlbKey != path || g_ren.vehGlbSeq != in.vehGlbSeq) {
            g_ren.vehGlbKey = path; g_ren.vehGlbSeq = in.vehGlbSeq;
            Model mdl; std::string err;
            if (loadGlbModel(path, true, mdl, err))
                uploadGpuModel(g_ren.dev, g_ren.srvHeap.Get(), g_ren.srvStep, g_ren.nextSrvSlot, std::move(mdl), g_ren.vehGlb);
            else g_ren.vehGlb.reset();
        }
    }

    struct DrawItem {
        GpuModel* gm;
        uint64_t boneVa;
        uint32_t idxStart, idxCount;
        uint32_t texSlot;
        bool usePoint;
        uint8_t matClass;
        uint8_t passKind; // 0=opaque, 1=glass, 2=shadow
    };
    std::vector<DrawItem> draws;
    size_t boneSlotsUsed = 0;
    uint64_t boneBaseVa = fctx.boneCb->GetGPUVirtualAddress();
    auto pushBones = [&](const Mat4 mats[kMaxGpuBones]) -> uint64_t {
        if (boneSlotsUsed >= kMaxBoneSlots) return 0;
        size_t s = boneSlotsUsed++;
        std::memcpy(fctx.boneCbMapped + s * kBoneCbStride, mats, kBoneCbStride);
        return boneBaseVa + uint64_t(s * kBoneCbStride);
    };

    Mat4 matsBuf[kMaxGpuBones];
    bool hasSeatedVeh = false;
    EntityMat seatedVehMat{};
    Vec3 seatedVehOrigin{};

    auto makeIdent = [&]() { for (int i = 0; i < kMaxGpuBones; ++i) matsBuf[i] = Mat4::identity(); };

    // 1) Vehicle
    if (drawVehWant && g_ren.vehGlb) {
        uintptr_t vp = uintptr_t(in.vehPtr);
        if (vp < 0x10000) safeRead(uintptr_t(in.gameBase) + kRvaCurrentVehicle, vp);
        EntityMat vMat;
        if (vp >= 0x10000 && decodeRageMat34(vp + 0x40, vMat) && (vMat.pos - cam.pos).len() < 250.f) {
            float measuredOff = std::max(0.20f, std::min(1.25f, in.vehGroundOffset));
            if (!g_ren.hasVehGnd) { g_ren.vehGndSmooth = measuredOff; g_ren.hasVehGnd = true; }
            else g_ren.vehGndSmooth += (measuredOff - g_ren.vehGndSmooth) * 0.25f;

            VehicleAnim anim;
            anim.right = vMat.right; anim.fwd = vMat.fwd; anim.up = vMat.up; anim.pos = vMat.pos;
            anim.scale = in.vehScale; anim.zOffset = in.vehZOffset;
            anim.groundOffset = g_ren.vehGndSmooth;
            anim.wheelSpinRad = g_ren.wheelSpin; anim.steerRad = g_ren.steerSmooth;
            anim.doorFL = g_ren.doorFlSmooth; anim.doorFR = g_ren.doorFrSmooth;
            anim.bodyPitch = g_ren.pitchSmooth; anim.bodyRoll = g_ren.rollSmooth;

            makeIdent();
            Vec3 origin = evaluateVehicleBones(g_ren.vehGlb->model, anim, matsBuf);
            seatedVehMat = vMat; seatedVehOrigin = origin; hasSeatedVeh = true;

            if (uint64_t bva = pushBones(matsBuf)) {
                for (const auto& pt : g_ren.vehGlb->model.parts) {
                    size_t ti = std::min(pt.texIndex, g_ren.vehGlb->texs.size() - 1);
                    draws.push_back({g_ren.vehGlb.get(), bva, pt.indexStart, pt.indexCount,
                                     g_ren.vehGlb->texs[ti].srvSlot, pt.pointFilter, pt.matClass,
                                     uint8_t(pt.matClass == MAT_CAR_GLASS ? 1 : 0)});
                }
            }
            if ((in.flags & kFlagGroundShad) && g_ren.shadowDisc) {
                makeIdent();
                float sx = std::max(0.84f, g_ren.vehGlb->model.shadowRadius * 0.60f) * in.vehScale;
                float sy = std::max(1.66f, g_ren.vehGlb->model.shadowRadius * 1.15f) * in.vehScale;
                Vec3 flatFwd = Vec3{vMat.fwd.x, vMat.fwd.y, 0.f}.normOr({0.f, 1.f, 0.f});
                Vec3 flatRight{flatFwd.y, -flatFwd.x, 0.f};
                matsBuf[0] = Mat4::fromBasis(flatRight * sx, flatFwd * sy, {0.f, 0.f, 1.f},
                                             {origin.x, origin.y, origin.z + 0.018f});
                if (uint64_t sva = pushBones(matsBuf))
                    draws.push_back({g_ren.shadowDisc.get(), sva, 0, g_ren.shadowDisc->model.parts[0].indexCount,
                                     g_ren.shadowDisc->texs[0].srvSlot, false, 0, 2});
            }
        }
    }

    // 2) Character
    GpuModel* charGm = nullptr;
    if (drawCharWant) {
        if (in.charPreset == 1) charGm = g_ren.steveModel.get();
        else if (in.charPreset == 2) charGm = g_ren.robloxModel.get();
        else if (in.charPreset == 3) charGm = g_ren.charGlb.get();
    }
    if (charGm) {
        uintptr_t pp = uintptr_t(in.pedPtr);
        if (pp < 0x10000) safeRead(uintptr_t(in.gameBase) + kRvaLocalPlayerPed, pp);
        EntityMat pMat;
        bool havePed = (pp >= 0x10000) && decodeRageMat34(pp + 0x40, pMat);
        float camDist = havePed ? (pMat.pos - cam.pos).len() : 1000.f;
        if (havePed && camDist >= 0.32f && camDist < 250.f) {
            if (in.pedInVeh && hasSeatedVeh) {
                makeIdent();
                evaluateCharacterSeatedBones(charGm->model, seatedVehMat.right, seatedVehMat.fwd,
                                             seatedVehMat.up, seatedVehOrigin, in.vehScale,
                                             g_ren.steerSmooth, matsBuf);
                if (uint64_t bva = pushBones(matsBuf)) {
                    for (const auto& pt : charGm->model.parts) {
                        size_t ti = std::min(pt.texIndex, charGm->texs.size() - 1);
                        draws.push_back({charGm, bva, pt.indexStart, pt.indexCount,
                                         charGm->texs[ti].srvSlot, pt.pointFilter, pt.matClass, 0});
                    }
                }
            } else if (!in.pedInVeh) {
                LivePose lp;
                lp.entityRight = pMat.right; lp.entityFwd = pMat.fwd; lp.entityUp = pMat.up; lp.entityPos = pMat.pos;
                lp.scale = in.charScale; lp.speed = in.pedSpeed; lp.phase = g_ren.walkPhase;
                lp.inAir = (in.pedInAir != 0); lp.actionMask = in.pedActionMask;
                if (in.flags & kFlagLiveBones)
                    readLiveBones(uintptr_t(in.skelPtr), in.boneIdx, lp.hasBone, lp.boneLocal);

                float rawFeet = pMat.pos.z - 0.98f;
                float gndRef = in.hasGroundZ ? in.groundZ : rawFeet;
                if (lp.inAir) {
                    if (lp.hasBone[J_Pelvis] && lp.hasBone[J_LFoot] && lp.hasBone[J_RFoot]) {
                        float minFootLocal = std::min(lp.boneLocal[J_LFoot].z, lp.boneLocal[J_RFoot].z);
                        float est = pMat.pos.z + minFootLocal - 0.06f;
                        rawFeet = std::max(gndRef - 0.02f, std::min(pMat.pos.z - 0.15f, est));
                    } else {
                        rawFeet = std::max(gndRef, pMat.pos.z - 0.92f);
                    }
                } else if (in.hasGroundZ && std::fabs(rawFeet - in.groundZ) < 0.45f) {
                    rawFeet = in.groundZ;
                }
                float fzTarget = rawFeet + in.charZOffset;
                float feetZ = fzTarget;
                if (g_ren.hasFeetZ && std::fabs(fzTarget - g_ren.feetZPrev) < 1.8f) {
                    float rate = lp.inAir ? 16.f : 22.f;
                    float fa = std::max(0.22f, std::min(0.80f, 1.f - std::exp(-dt * rate)));
                    feetZ = g_ren.feetZPrev + (fzTarget - g_ren.feetZPrev) * fa;
                }
                g_ren.feetZPrev = feetZ; g_ren.hasFeetZ = true;
                lp.feetZ = feetZ;

                makeIdent();
                Vec3 rootOrig = evaluateCharacterBones(charGm->model, lp, dt, g_ren.charSmooth, matsBuf);
                if (uint64_t bva = pushBones(matsBuf)) {
                    for (const auto& pt : charGm->model.parts) {
                        size_t ti = std::min(pt.texIndex, charGm->texs.size() - 1);
                        draws.push_back({charGm, bva, pt.indexStart, pt.indexCount,
                                         charGm->texs[ti].srvSlot, pt.pointFilter, pt.matClass, 0});
                    }
                }
                if ((in.flags & kFlagGroundShad) && g_ren.shadowDisc) {
                    float shadowZ = in.hasGroundZ ? in.groundZ : feetZ;
                    makeIdent();
                    float rad = charGm->model.shadowRadius * in.charScale;
                    matsBuf[0] = Mat4::fromTrs({rootOrig.x, rootOrig.y, shadowZ + 0.015f}, Quat::identity(), {rad, rad, 1.f});
                    if (uint64_t sva = pushBones(matsBuf))
                        draws.push_back({g_ren.shadowDisc.get(), sva, 0, g_ren.shadowDisc->model.parts[0].indexCount,
                                         g_ren.shadowDisc->texs[0].srvSlot, false, 0, 2});
                }
            }
        }
    }

    if (draws.empty()) return;
    if (FAILED(fctx.alloc->Reset()) || FAILED(g_ren.cmdList->Reset(fctx.alloc.Get(), g_ren.psoOpaque.Get())))
        return;

    auto* cl = g_ren.cmdList.Get();
    if (g_ren.shadowDisc) recordPendingUploads(cl, *g_ren.shadowDisc, fctx.staging);
    if (g_ren.steveModel) recordPendingUploads(cl, *g_ren.steveModel, fctx.staging);
    if (g_ren.robloxModel) recordPendingUploads(cl, *g_ren.robloxModel, fctx.staging);
    if (g_ren.charGlb) recordPendingUploads(cl, *g_ren.charGlb, fctx.staging);
    if (g_ren.vehGlb)  recordPendingUploads(cl, *g_ren.vehGlb, fctx.staging);

    D3D12_RESOURCE_BARRIER bbPre{};
    bbPre.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bbPre.Transition.pResource = fctx.backbuffer.Get();
    bbPre.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bbPre.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    bbPre.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    cl->ResourceBarrier(1, &bbPre);

    cl->ClearDepthStencilView(g_ren.avDsv, D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
    cl->OMSetRenderTargets(1, &fctx.rtv, FALSE, &g_ren.avDsv);

    D3D12_VIEWPORT vp{0.f, 0.f, float(g_ren.width), float(g_ren.height), 0.f, 1.f};
    D3D12_RECT scr{0, 0, LONG(g_ren.width), LONG(g_ren.height)};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &scr);

    ID3D12DescriptorHeap* heaps[] = {g_ren.srvHeap.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(g_ren.rootSig.Get());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    float aspect = float(g_ren.width) / float(g_ren.height);
    float vfovRad = camFovDeg * 0.01745329252f;
    float fy = 1.f / std::tan(vfovRad * 0.5f);
    float fx = fy / aspect;
    float nearP = 0.08f, farP = 4000.f;
    float pzA = -nearP / (farP - nearP);
    float pzB = (nearP * farP) / (farP - nearP);

    DrawCB cb{};
    cb.camPos[0] = cam.pos.x; cb.camPos[1] = cam.pos.y; cb.camPos[2] = cam.pos.z;
    cb.outMode = outModeForFormat(g_ren.bbFmt);
    cb.camRight[0] = cam.right.x; cb.camRight[1] = cam.right.y; cb.camRight[2] = cam.right.z; cb.fx = fx;
    cb.camFwd[0]   = cam.fwd.x;   cb.camFwd[1]   = cam.fwd.y;   cb.camFwd[2]   = cam.fwd.z;   cb.fy = fy;
    cb.camUp[0]    = cam.up.x;    cb.camUp[1]    = cam.up.y;    cb.camUp[2]    = cam.up.z;    cb.pzA = pzA;
    cb.pzB = pzB;
    cb.clockHr = in.clockHours;
    cb.vehLights = float(in.vehLights);
    sunAndSky(in.clockHours, cb.sunDir, cb.sunCol, cb.skyCol, cb.gndCol);

    auto drawPass = [&](uint8_t wantPass, ID3D12PipelineState* pso) {
        cl->SetPipelineState(pso);
        for (const auto& d : draws) {
            if (d.passKind != wantPass) continue;
            D3D12_VERTEX_BUFFER_VIEW vbv{d.gm->vb.res->GetGPUVirtualAddress(), d.gm->vb.size, sizeof(GpuVertex)};
            D3D12_INDEX_BUFFER_VIEW ibv{d.gm->ib.res->GetGPUVirtualAddress(), d.gm->ib.size, DXGI_FORMAT_R32_UINT};
            cl->IASetVertexBuffers(0, 1, &vbv);
            cl->IASetIndexBuffer(&ibv);

            cb.usePoint = d.usePoint ? 1.f : 0.f;
            cb.isShadow = (d.passKind == 2) ? 1.f : 0.f;
            cb.matClass = float(d.matClass);
            cl->SetGraphicsRoot32BitConstants(0, sizeof(DrawCB) / 4, &cb, 0);
            cl->SetGraphicsRootConstantBufferView(1, d.boneVa);
            D3D12_GPU_DESCRIPTOR_HANDLE sg = g_ren.srvHeap->GetGPUDescriptorHandleForHeapStart();
            sg.ptr += UINT64(d.texSlot) * g_ren.srvStep;
            cl->SetGraphicsRootDescriptorTable(2, sg);
            cl->DrawIndexedInstanced(d.idxCount, 1, d.idxStart, 0, 0);
        }
    };

    drawPass(2, g_ren.psoAlpha.Get());  // 1) Shadow disc
    drawPass(0, g_ren.psoOpaque.Get()); // 2) Opaque car body + Recep
    drawPass(1, g_ren.psoAlpha.Get());  // 3) Tinted glass over Recep

    D3D12_RESOURCE_BARRIER bbPost = bbPre;
    bbPost.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bbPost.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    cl->ResourceBarrier(1, &bbPost);
    if (FAILED(cl->Close())) return;

    ID3D12CommandList* sub[] = {cl};
    g_inOurSubmit = true;
    queue->ExecuteCommandLists(1, sub);
    g_inOurSubmit = false;
    uint64_t sig = ++g_ren.nextFence;
    if (SUCCEEDED(queue->Signal(g_ren.fence.Get(), sig))) fctx.fenceVal = sig;

    uint32_t beat = g_heartbeat.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((beat % 30u) == 1u) {
        std::snprintf(g_statusBuf, sizeof(g_statusBuf), "Evrensel D3D12 (%ux%u)", g_ren.width, g_ren.height);
    }
}

void STDMETHODCALLTYPE hkExecuteCommandLists(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
    if (!g_inOurSubmit && queue) {
        D3D12_COMMAND_QUEUE_DESC d = queue->GetDesc();
        if (d.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            ComPtr<ID3D12Device> dev;
            if (SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&dev))) && dev) {
                g_queueDev.store(dev.Get(), std::memory_order_release);
                g_directQueue.store(queue, std::memory_order_release);
            }
        }
    }
    g_origExecute(queue, count, lists);
}

HRESULT STDMETHODCALLTYPE hkPresent(IDXGISwapChain* sc, UINT syncInterval, UINT flags) {
    if (g_presentDepth == 0 && !(flags & DXGI_PRESENT_TEST)) {
        ++g_presentDepth;
        __try { renderOnPresent(sc); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        --g_presentDepth;
    }
    return g_origPresent(sc, syncInterval, flags);
}

HRESULT STDMETHODCALLTYPE hkPresent1(IDXGISwapChain1* sc1, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* pParams) {
    if (g_presentDepth == 0 && !(flags & DXGI_PRESENT_TEST)) {
        ++g_presentDepth;
        __try { renderOnPresent(sc1); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        --g_presentDepth;
    }
    return g_origPresent1(sc1, syncInterval, flags, pParams);
}

HRESULT STDMETHODCALLTYPE hkResizeBuffers(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    g_ren.releaseSwapChainTargets();
    return g_origResize(sc, count, w, h, fmt, flags);
}

LRESULT CALLBACK dummyWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

void ensureHooks() {
    if (!g_csInit) {
        InitializeCriticalSection(&g_cs);
        g_csInit = true;
    }
    if (g_hooksAttempted) return;
    if (!GetModuleHandleW(L"d3d12.dll") || !GetModuleHandleW(L"dxgi.dll")) return;
    g_hooksAttempted = true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = dummyWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"CronDx12DummyWnd";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) { UnregisterClassW(wc.lpszClassName, wc.hInstance); return; }

    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGISwapChain1> sc1;
    bool ok = false;

    if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (SUCCEEDED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
            DXGI_SWAP_CHAIN_DESC1 sd{};
            sd.Width = 16; sd.Height = 16;
            sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.SampleDesc = {1, 0};
            sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd.BufferCount = 2;
            sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            if (SUCCEEDED(factory->CreateSwapChainForHwnd(queue.Get(), hwnd, &sd, nullptr, nullptr, &sc1))) {
                void** qVt = *reinterpret_cast<void***>(queue.Get());
                void** sVt = *reinterpret_cast<void***>(sc1.Get());
                if (MH_Initialize() == MH_OK || MH_Initialize() == MH_ERROR_ALREADY_INITIALIZED) {
                    MH_CreateHook(qVt[10], reinterpret_cast<void*>(&hkExecuteCommandLists), reinterpret_cast<void**>(&g_origExecute));
                    MH_CreateHook(sVt[8],  reinterpret_cast<void*>(&hkPresent),             reinterpret_cast<void**>(&g_origPresent));
                    MH_CreateHook(sVt[13], reinterpret_cast<void*>(&hkResizeBuffers),       reinterpret_cast<void**>(&g_origResize));
                    MH_CreateHook(sVt[22], reinterpret_cast<void*>(&hkPresent1),            reinterpret_cast<void**>(&g_origPresent1));
                    if (MH_EnableHook(MH_ALL_HOOKS) == MH_OK) {
                        ok = true;
                        g_hooksInstalled = true;
                        std::snprintf(g_statusBuf, sizeof(g_statusBuf), "Evrensel D3D12 hazir");
                    }
                }
            }
        }
    }

    sc1.Reset(); factory.Reset(); queue.Reset(); dev.Reset();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (!ok) std::snprintf(g_statusBuf, sizeof(g_statusBuf), "D3D12 kanca basarisiz");
}

void updateInput(const FrameInput& in) {
    if (!g_csInit) {
        InitializeCriticalSection(&g_cs);
        g_csInit = true;
    }
    EnterCriticalSection(&g_cs);
    g_input = in;
    LeaveCriticalSection(&g_cs);
}

uint32_t heartbeat() {
    return g_heartbeat.load(std::memory_order_relaxed);
}

const char* statusText() {
    return g_statusBuf;
}

void shutdown(bool processTerminating) {
    if (processTerminating) return;
    if (g_hooksInstalled) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
        g_hooksInstalled = false;
    }
    g_ren.destroyAll();
    if (g_csInit) {
        DeleteCriticalSection(&g_cs);
        g_csInit = false;
    }
}

}  // namespace avatar3d_dx12
