// Cron - glTF 2.0 (.glb) Model Yükleyici, WIC PNG/JPEG Çözücü ve İskelet Kinematik Motoru.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "avatar3d_model.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <unordered_map>

namespace avatar3d_model {

// --- Compact Math ---

Quat Quat::fromAxisAngle(Vec3 axis, float angle) {
    Vec3 a = axis.normOr({0.f, 0.f, 1.f});
    float s = std::sin(angle * 0.5f);
    float c = std::cos(angle * 0.5f);
    return {a.x * s, a.y * s, a.z * s, c};
}

Quat Quat::norm() const {
    float l = std::sqrt(x * x + y * y + z * z + w * w);
    return (l > 1e-6f) ? Quat{x / l, y / l, z / l, w / l} : identity();
}

Quat Quat::operator*(Quat o) const {
    return Quat{
        w * o.x + x * o.w + y * o.z - z * o.y,
        w * o.y - x * o.z + y * o.w + z * o.x,
        w * o.z + x * o.y - y * o.x + z * o.w,
        w * o.w - x * o.x - y * o.y - z * o.z
    }.norm();
}

Vec3 Quat::rotate(Vec3 v) const {
    Vec3 qv{x, y, z};
    Vec3 t = qv.cross(v) * 2.f;
    return v + (t * w) + qv.cross(t);
}

Quat Quat::fromToClamped(Vec3 from, Vec3 to, float maxAngle) {
    Vec3 f = from.normOr({0.f, 0.f, -1.f});
    Vec3 t = to.normOr(f);
    float d = std::max(-1.f, std::min(1.f, f.dot(t)));
    if (d > 0.9999f) return identity();
    float angle = std::min(std::acos(d), maxAngle);
    Vec3 axis;
    if (d < -0.9995f) {
        Vec3 ortho = (std::fabs(f.x) < 0.8f) ? Vec3{1.f, 0.f, 0.f} : Vec3{0.f, 1.f, 0.f};
        axis = f.cross(ortho);
    } else {
        axis = f.cross(t);
    }
    return fromAxisAngle(axis, angle);
}

Quat Quat::slerp(Quat o, float t) const {
    t = std::max(0.f, std::min(1.f, t));
    float dot = x * o.x + y * o.y + z * o.z + w * o.w;
    if (dot < 0.f) {
        dot = -dot;
        o = {-o.x, -o.y, -o.z, -o.w};
    }
    if (dot > 0.9995f) {
        return Quat{
            x + (o.x - x) * t, y + (o.y - y) * t,
            z + (o.z - z) * t, w + (o.w - w) * t
        }.norm();
    }
    float theta = std::acos(std::max(-1.f, std::min(1.f, dot)));
    float sinT = std::max(1e-6f, std::sin(theta));
    float w0 = std::sin((1.f - t) * theta) / sinT;
    float w1 = std::sin(t * theta) / sinT;
    return Quat{
        x * w0 + o.x * w1, y * w0 + o.y * w1,
        z * w0 + o.z * w1, w * w0 + o.w * w1
    }.norm();
}

Mat4 Mat4::identity() {
    Mat4 m{};
    m.c[0][0] = m.c[1][1] = m.c[2][2] = m.c[3][3] = 1.f;
    return m;
}

Mat4 Mat4::fromCols(const float* s) {
    Mat4 m{};
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
            m.c[col][row] = s[col * 4 + row];
    return m;
}

Mat4 Mat4::fromTrs(Vec3 t, Quat q, Vec3 s) {
    Vec3 rx = q.rotate({s.x, 0.f, 0.f});
    Vec3 ry = q.rotate({0.f, s.y, 0.f});
    Vec3 rz = q.rotate({0.f, 0.f, s.z});
    Mat4 m{};
    m.c[0][0] = rx.x; m.c[0][1] = rx.y; m.c[0][2] = rx.z; m.c[0][3] = 0.f;
    m.c[1][0] = ry.x; m.c[1][1] = ry.y; m.c[1][2] = ry.z; m.c[1][3] = 0.f;
    m.c[2][0] = rz.x; m.c[2][1] = rz.y; m.c[2][2] = rz.z; m.c[2][3] = 0.f;
    m.c[3][0] = t.x;  m.c[3][1] = t.y;  m.c[3][2] = t.z;  m.c[3][3] = 1.f;
    return m;
}

Mat4 Mat4::fromBasis(Vec3 r, Vec3 f, Vec3 u, Vec3 p) {
    Mat4 m{};
    m.c[0][0] = r.x; m.c[0][1] = r.y; m.c[0][2] = r.z; m.c[0][3] = 0.f;
    m.c[1][0] = f.x; m.c[1][1] = f.y; m.c[1][2] = f.z; m.c[1][3] = 0.f;
    m.c[2][0] = u.x; m.c[2][1] = u.y; m.c[2][2] = u.z; m.c[2][3] = 0.f;
    m.c[3][0] = p.x; m.c[3][1] = p.y; m.c[3][2] = p.z; m.c[3][3] = 1.f;
    return m;
}

Mat4 Mat4::operator*(const Mat4& rhs) const {
    Mat4 o{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            o.c[col][row] = c[0][row] * rhs.c[col][0]
                          + c[1][row] * rhs.c[col][1]
                          + c[2][row] * rhs.c[col][2]
                          + c[3][row] * rhs.c[col][3];
        }
    }
    return o;
}

Vec3 Mat4::transformPoint(Vec3 p) const {
    return {
        c[0][0] * p.x + c[1][0] * p.y + c[2][0] * p.z + c[3][0],
        c[0][1] * p.x + c[1][1] * p.y + c[2][1] * p.z + c[3][1],
        c[0][2] * p.x + c[1][2] * p.y + c[2][2] * p.z + c[3][2]
    };
}

Vec3 Mat4::transformDir(Vec3 d) const {
    return {
        c[0][0] * d.x + c[1][0] * d.y + c[2][0] * d.z,
        c[0][1] * d.x + c[1][1] * d.y + c[2][1] * d.z,
        c[0][2] * d.x + c[1][2] * d.y + c[2][2] * d.z
    };
}

Mat4 Mat4::inverseAffine() const {
    float a00 = c[0][0], a01 = c[1][0], a02 = c[2][0];
    float a10 = c[0][1], a11 = c[1][1], a12 = c[2][1];
    float a20 = c[0][2], a21 = c[1][2], a22 = c[2][2];
    float c00 = a11 * a22 - a12 * a21;
    float c01 = a12 * a20 - a10 * a22;
    float c02 = a10 * a21 - a11 * a20;
    float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (std::fabs(det) < 1e-10f) return identity();
    float inv = 1.f / det;
    float i00 = c00 * inv, i01 = (a02 * a21 - a01 * a22) * inv, i02 = (a01 * a12 - a02 * a11) * inv;
    float i10 = c01 * inv, i11 = (a00 * a22 - a02 * a20) * inv, i12 = (a02 * a10 - a00 * a12) * inv;
    float i20 = c02 * inv, i21 = (a01 * a20 - a00 * a21) * inv, i22 = (a00 * a11 - a01 * a10) * inv;
    float tx = c[3][0], ty = c[3][1], tz = c[3][2];
    Mat4 m{};
    m.c[0][0] = i00; m.c[0][1] = i10; m.c[0][2] = i20; m.c[0][3] = 0.f;
    m.c[1][0] = i01; m.c[1][1] = i11; m.c[1][2] = i21; m.c[1][3] = 0.f;
    m.c[2][0] = i02; m.c[2][1] = i12; m.c[2][2] = i22; m.c[2][3] = 0.f;
    m.c[3][0] = -(i00 * tx + i01 * ty + i02 * tz);
    m.c[3][1] = -(i10 * tx + i11 * ty + i12 * tz);
    m.c[3][2] = -(i20 * tx + i21 * ty + i22 * tz);
    m.c[3][3] = 1.f;
    return m;
}

namespace {

std::string toLower(std::string s) {
    for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

Mat4 gltfToRageMat() {
    Mat4 m{};
    m.c[0][0] =  1.f;
    m.c[1][2] =  1.f;
    m.c[2][1] = -1.f;
    m.c[3][3] =  1.f;
    return m;
}

// --- Tiny glTF JSON Parser ---
struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    double num = 0.0;
    bool bval = false;
    std::string str;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;

    const JVal* get(const char* key) const {
        if (type != Obj) return nullptr;
        for (const auto& kv : obj)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
    const JVal* at(size_t idx) const {
        return (type == Arr && idx < arr.size()) ? &arr[idx] : nullptr;
    }
    size_t size() const { return (type == Arr) ? arr.size() : 0; }
    int asInt(int fb = -1) const { return (type == Num) ? int(num) : fb; }
    double asNum(double fb = 0.0) const { return (type == Num) ? num : fb; }
    const std::string& asStr() const {
        static const std::string kEmpty;
        return (type == Str) ? str : kEmpty;
    }
};

struct JParser {
    const char* p;
    const char* end;

    void skipWs() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool parseStr(std::string& out) {
        if (p >= end || *p != '"') return false;
        ++p;
        out.clear();
        while (p < end && *p != '"') {
            char c = *p++;
            if (c == '\\' && p < end) {
                char e = *p++;
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': if (p + 4 <= end) p += 4; out.push_back('?'); break;
                default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        if (p < end && *p == '"') { ++p; return true; }
        return false;
    }
    bool parseVal(JVal& out, int depth = 0) {
        if (depth > 48) return false;
        skipWs();
        if (p >= end) return false;
        char c = *p;
        if (c == '"') {
            out.type = JVal::Str;
            return parseStr(out.str);
        }
        if (c == '{') {
            out.type = JVal::Obj;
            ++p;
            skipWs();
            if (p < end && *p == '}') { ++p; return true; }
            while (p < end) {
                skipWs();
                std::string k;
                if (!parseStr(k)) return false;
                skipWs();
                if (p >= end || *p != ':') return false;
                ++p;
                JVal v;
                if (!parseVal(v, depth + 1)) return false;
                out.obj.emplace_back(std::move(k), std::move(v));
                skipWs();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; return true; }
                return false;
            }
            return false;
        }
        if (c == '[') {
            out.type = JVal::Arr;
            ++p;
            skipWs();
            if (p < end && *p == ']') { ++p; return true; }
            while (p < end) {
                JVal v;
                if (!parseVal(v, depth + 1)) return false;
                out.arr.push_back(std::move(v));
                skipWs();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; return true; }
                return false;
            }
            return false;
        }
        if (c == 't' && end - p >= 4 && std::memcmp(p, "true", 4) == 0) {
            out.type = JVal::Bool; out.bval = true; p += 4; return true;
        }
        if (c == 'f' && end - p >= 5 && std::memcmp(p, "false", 5) == 0) {
            out.type = JVal::Bool; out.bval = false; p += 5; return true;
        }
        if (c == 'n' && end - p >= 4 && std::memcmp(p, "null", 4) == 0) {
            out.type = JVal::Null; p += 4; return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            char* next = nullptr;
            std::string tmp(p, size_t(std::min<ptrdiff_t>(end - p, 64)));
            double val = std::strtod(tmp.c_str(), &next);
            if (!next || next == tmp.c_str()) return false;
            p += (next - tmp.c_str());
            out.type = JVal::Num;
            out.num = val;
            return true;
        }
        return false;
    }
};

// --- glTF Accessor ---
struct Accessor {
    const uint8_t* data = nullptr;
    size_t dataLen = 0;
    size_t count = 0;
    size_t stride = 0;
    int compType = 5126;
    size_t numComps = 1;
    bool normalized = false;

    static size_t compSize(int ct) {
        switch (ct) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
        default: return 0;
        }
    }
    static size_t typeCount(const std::string& t) {
        if (t == "SCALAR") return 1;
        if (t == "VEC2") return 2;
        if (t == "VEC3") return 3;
        if (t == "VEC4") return 4;
        if (t == "MAT4") return 16;
        return 0;
    }
    static bool fromGltf(const JVal& root, const std::vector<uint8_t>& bin, int idx, Accessor& out) {
        const JVal* accs = root.get("accessors");
        const JVal* bvs  = root.get("bufferViews");
        if (!accs || !bvs || idx < 0) return false;
        const JVal* a = accs->at(size_t(idx));
        if (!a) return false;
        int bvIdx = a->get("bufferView") ? a->get("bufferView")->asInt(-1) : -1;
        if (bvIdx < 0) return false;
        const JVal* bv = bvs->at(size_t(bvIdx));
        if (!bv) return false;
        size_t bvOff = size_t(std::max(0, bv->get("byteOffset") ? bv->get("byteOffset")->asInt(0) : 0));
        size_t bvLen = size_t(std::max(0, bv->get("byteLength") ? bv->get("byteLength")->asInt(0) : 0));
        size_t aOff  = size_t(std::max(0, a->get("byteOffset") ? a->get("byteOffset")->asInt(0) : 0));
        out.count    = size_t(std::max(0, a->get("count") ? a->get("count")->asInt(0) : 0));
        out.compType = a->get("componentType") ? a->get("componentType")->asInt(0) : 0;
        out.numComps = a->get("type") ? typeCount(a->get("type")->asStr()) : 0;
        out.normalized = a->get("normalized") && a->get("normalized")->bval;
        size_t cs = compSize(out.compType);
        if (!cs || !out.numComps || !out.count) return false;
        size_t elemSz = cs * out.numComps;
        int bvStride = bv->get("byteStride") ? bv->get("byteStride")->asInt(0) : 0;
        out.stride = (bvStride > 0) ? size_t(bvStride) : elemSz;
        if (bvOff + bvLen > bin.size() || aOff >= bvLen) return false;
        out.data = bin.data() + bvOff + aOff;
        out.dataLen = bvLen - aOff;
        return out.dataLen >= (out.count - 1) * out.stride + elemSz;
    }

    float readF32(size_t row, size_t comp) const {
        if (row >= count || comp >= numComps) return 0.f;
        const uint8_t* p = data + row * stride + comp * compSize(compType);
        switch (compType) {
        case 5126: { float v; std::memcpy(&v, p, 4); return v; }
        case 5121: return normalized ? float(*p) / 255.f : float(*p);
        case 5120: { int8_t v = int8_t(*p); return normalized ? std::max(-1.f, float(v) / 127.f) : float(v); }
        case 5123: { uint16_t v; std::memcpy(&v, p, 2); return normalized ? float(v) / 65535.f : float(v); }
        case 5122: { int16_t v; std::memcpy(&v, p, 2); return normalized ? std::max(-1.f, float(v) / 32767.f) : float(v); }
        default: return 0.f;
        }
    }
    uint32_t readU32(size_t row, size_t comp) const {
        if (row >= count || comp >= numComps) return 0;
        const uint8_t* p = data + row * stride + comp * compSize(compType);
        switch (compType) {
        case 5121: return *p;
        case 5123: { uint16_t v; std::memcpy(&v, p, 2); return v; }
        case 5125: { uint32_t v; std::memcpy(&v, p, 4); return v; }
        default: return 0;
        }
    }
};

// --- WIC Image Decoder (PNG + JPEG embedded in GLB) ---
bool decodeImageWic(const uint8_t* bytes, size_t len, RgbaImage& out) {
    if (!bytes || len < 8) return false;
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool shouldUninit = (hrCo == S_OK);
    bool ok = false;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr) && factory) {
        hr = factory->CreateStream(&stream);
        if (SUCCEEDED(hr) && stream) {
            hr = stream->InitializeFromMemory(const_cast<BYTE*>(bytes), DWORD(len));
            if (SUCCEEDED(hr)) {
                hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
                if (SUCCEEDED(hr) && decoder) {
                    hr = decoder->GetFrame(0, &frame);
                    if (SUCCEEDED(hr) && frame) {
                        hr = factory->CreateFormatConverter(&conv);
                        if (SUCCEEDED(hr) && conv) {
                            hr = conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                                                  WICBitmapDitherTypeNone, nullptr, 0.0,
                                                  WICBitmapPaletteTypeCustom);
                            if (SUCCEEDED(hr)) {
                                UINT w = 0, h = 0;
                                conv->GetSize(&w, &h);
                                if (w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                                    out.width = w;
                                    out.height = h;
                                    out.rgba.resize(size_t(w) * size_t(h) * 4u);
                                    if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4u, DWORD(out.rgba.size()), out.rgba.data()))) {
                                        ok = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    if (shouldUninit) CoUninitialize();
    return ok;
}

Mat4 nodeLocalMat(const JVal& node) {
    if (const JVal* m = node.get("matrix")) {
        if (m->size() == 16) {
            float v[16];
            for (int i = 0; i < 16; ++i) v[i] = float(m->at(size_t(i))->asNum(0.0));
            return Mat4::fromCols(v);
        }
    }
    Vec3 t{0.f, 0.f, 0.f}, s{1.f, 1.f, 1.f};
    Quat q = Quat::identity();
    if (const JVal* tv = node.get("translation"); tv && tv->size() == 3)
        t = {float(tv->at(0)->asNum()), float(tv->at(1)->asNum()), float(tv->at(2)->asNum())};
    if (const JVal* rv = node.get("rotation"); rv && rv->size() == 4)
        q = Quat{float(rv->at(0)->asNum()), float(rv->at(1)->asNum()), float(rv->at(2)->asNum()), float(rv->at(3)->asNum(1.0))}.norm();
    if (const JVal* sv = node.get("scale"); sv && sv->size() == 3)
        s = {float(sv->at(0)->asNum(1.0)), float(sv->at(1)->asNum(1.0)), float(sv->at(2)->asNum(1.0))};
    return Mat4::fromTrs(t, q, s);
}

struct JointMeta {
    bool isHips = false;
    bool hasPair = false;
    int pairFrom = 0, pairTo = 0;
    float maxSwing = 0.f, aimWeight = 0.f;
};

JointMeta mapHumanoidJoint(const std::string& name) {
    std::string low = toLower(name);
    bool isL = low.find("left") != std::string::npos || low.rfind("l_", 0) == 0 ||
               (low.size() >= 2 && (low.compare(low.size() - 2, 2, "_l") == 0 || low.compare(low.size() - 2, 2, ".l") == 0));
    bool isR = low.find("right") != std::string::npos || low.rfind("r_", 0) == 0 ||
               (low.size() >= 2 && (low.compare(low.size() - 2, 2, "_r") == 0 || low.compare(low.size() - 2, 2, ".r") == 0));
    if (low.find("hip") != std::string::npos || low.find("pelvis") != std::string::npos || low == "root")
        return {true, false, 0, 0, 0.f, 0.f};
    if (low.find("spine2") != std::string::npos || low.find("chest") != std::string::npos || low.find("spine4") != std::string::npos)
        return {false, true, J_Pelvis, J_Spine4, 0.42f, 0.50f};
    if (low.find("spine") != std::string::npos)
        return {false, true, J_Pelvis, J_Spine4, 0.30f, 0.40f};
    if (low.find("neck") != std::string::npos)
        return {};
    if (low.find("head") != std::string::npos)
        return {false, true, J_Neck, J_Head, 0.48f, 0.80f};
    if (isL) {
        if (low.find("forearm") != std::string::npos || low.find("lowerarm") != std::string::npos)
            return {false, true, J_LForearm, J_LHand, 2.15f, 0.94f};
        if (low.find("shoulder") != std::string::npos || low.find("clavicle") != std::string::npos)
            return {};
        if (low.find("arm") != std::string::npos)
            return {false, true, J_LUpperArm, J_LForearm, 1.95f, 0.92f};
        if (low.find("upleg") != std::string::npos || low.find("thigh") != std::string::npos)
            return {false, true, J_LThigh, J_LCalf, 1.45f, 0.92f};
        if (low.find("leg") != std::string::npos || low.find("calf") != std::string::npos || low.find("shin") != std::string::npos)
            return {false, true, J_LCalf, J_LFoot, 1.75f, 0.92f};
    }
    if (isR) {
        if (low.find("forearm") != std::string::npos || low.find("lowerarm") != std::string::npos)
            return {false, true, J_RForearm, J_RHand, 2.15f, 0.94f};
        if (low.find("shoulder") != std::string::npos || low.find("clavicle") != std::string::npos)
            return {};
        if (low.find("arm") != std::string::npos)
            return {false, true, J_RUpperArm, J_RForearm, 1.95f, 0.92f};
        if (low.find("upleg") != std::string::npos || low.find("thigh") != std::string::npos)
            return {false, true, J_RThigh, J_RCalf, 1.45f, 0.92f};
        if (low.find("leg") != std::string::npos || low.find("calf") != std::string::npos || low.find("shin") != std::string::npos)
            return {false, true, J_RCalf, J_RFoot, 1.75f, 0.92f};
    }
    return {};
}

uint16_t vehiclePartRole(const std::string& name) {
    std::string low = toLower(name);
    if (low == "wheel_fl" || (low.find("wheel") != std::string::npos && low.find("fl") != std::string::npos)) return 1;
    if (low == "wheel_fr" || (low.find("wheel") != std::string::npos && low.find("fr") != std::string::npos)) return 2;
    if (low == "wheel_rl" || (low.find("wheel") != std::string::npos && low.find("rl") != std::string::npos)) return 3;
    if (low == "wheel_rr" || (low.find("wheel") != std::string::npos && low.find("rr") != std::string::npos)) return 4;
    if (low == "door_fl"  || (low.find("door") != std::string::npos && (low.find("fl") != std::string::npos || low.find("left") != std::string::npos))) return 5;
    if (low == "door_fr"  || (low.find("door") != std::string::npos && (low.find("fr") != std::string::npos || low.find("right") != std::string::npos))) return 6;
    return 0;
}

uint8_t classifyMaterial(bool isVehicle, const std::string& matName, float metallic, float roughness, float alpha) {
    if (!isVehicle) return MAT_CHARACTER;
    std::string low = toLower(matName);
    if (low.find("glass") != std::string::npos || low.find("window") != std::string::npos || low.find("windshield") != std::string::npos || alpha < 0.85f)
        return MAT_CAR_GLASS;
    if (low.find("front light") != std::string::npos || low.find("headlight") != std::string::npos || low.find("fog light") != std::string::npos)
        return MAT_CAR_HEADLIGHT;
    if (low.find("rear light") != std::string::npos || low.find("taillight") != std::string::npos || low.find("brake") != std::string::npos)
        return MAT_CAR_TAILLIGHT;
    if (low.find("chrom") != std::string::npos || low.find("rim") != std::string::npos || low.find("metal") != std::string::npos || metallic > 0.45f)
        return MAT_CAR_CHROME;
    if (low.find("tire") != std::string::npos || low.find("rubber") != std::string::npos || low.find("hole") != std::string::npos || low.find("interior") != std::string::npos || low == "material")
        return MAT_CAR_RUBBER;
    if (low.find("plate") != std::string::npos)
        return MAT_CAR_PLATE;
    if (roughness > 0.72f)
        return MAT_CAR_RUBBER;
    return MAT_CAR_PAINT;
}

GpuVertex packVertex(Vec3 pos, Vec3 norm, float u, float v, const float col[4],
                     const uint16_t j[4], const float wIn[4]) {
    float w[4] = {
        std::max(0.f, std::min(1.f, wIn[0])),
        std::max(0.f, std::min(1.f, wIn[1])),
        std::max(0.f, std::min(1.f, wIn[2])),
        std::max(0.f, std::min(1.f, wIn[3]))
    };
    float sum = w[0] + w[1] + w[2] + w[3];
    if (sum > 1e-5f) {
        for (float& x : w) x /= sum;
    } else {
        w[0] = 1.f; w[1] = w[2] = w[3] = 0.f;
    }
    uint8_t wb[4];
    int bsum = 0;
    int maxI = 0;
    for (int i = 0; i < 4; ++i) {
        wb[i] = uint8_t(std::lround(w[i] * 255.f));
        bsum += int(wb[i]);
        if (wb[i] > wb[maxI]) maxI = i;
    }
    if (bsum != 255) {
        wb[maxI] = uint8_t(std::max(0, std::min(255, int(wb[maxI]) + (255 - bsum))));
    }
    Vec3 nn = norm.normOr({0.f, 0.f, 1.f});
    GpuVertex gv{};
    gv.pos[0] = pos.x; gv.pos[1] = pos.y; gv.pos[2] = pos.z;
    gv.norm[0] = nn.x; gv.norm[1] = nn.y; gv.norm[2] = nn.z;
    gv.uv[0] = u; gv.uv[1] = v;
    for (int i = 0; i < 4; ++i) {
        gv.color[i] = col[i];
        gv.joints[i] = uint8_t(std::min<uint16_t>(j[i], uint16_t(kMaxGpuBones - 1)));
        gv.weights[i] = wb[i];
    }
    return gv;
}

}  // namespace

bool loadGlbModel(const std::string& utf8Path, bool isVehicle, Model& outModel, std::string& outErr) {
    outModel = Model{};
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, nullptr, 0);
    if (wlen <= 1) { outErr = "gecersiz dosya yolu"; return false; }
    std::wstring wp(size_t(wlen - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, &wp[0], wlen);

    std::ifstream f(wp, std::ios::binary | std::ios::ate);
    if (!f) { outErr = "GLB acilamadi"; return false; }
    std::streamsize sz = f.tellg();
    if (sz < 20 || sz > 256 * 1024 * 1024) { outErr = "gecersiz GLB boyutu"; return false; }
    std::vector<uint8_t> glbBytes;
    glbBytes.resize(static_cast<size_t>(sz));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(glbBytes.data()), sz)) { outErr = "GLB okunamadi"; return false; }

    if (std::memcmp(glbBytes.data(), "glTF", 4) != 0) { outErr = "glTF sihirli baslik yok"; return false; }
    uint32_t ver = 0;
    std::memcpy(&ver, glbBytes.data() + 4, 4);
    if (ver != 2) { outErr = "desteklenmeyen glTF surumu"; return false; }

    size_t pos = 12;
    const char* jsonPtr = nullptr;
    size_t jsonLen = 0;
    std::vector<uint8_t> bin;
    while (pos + 8 <= glbBytes.size()) {
        uint32_t clen = 0;
        std::memcpy(&clen, glbBytes.data() + pos, 4);
        const uint8_t* ctype = glbBytes.data() + pos + 4;
        pos += 8;
        if (pos + clen > glbBytes.size()) break;
        if (std::memcmp(ctype, "JSON", 4) == 0) {
            jsonPtr = reinterpret_cast<const char*>(glbBytes.data() + pos);
            jsonLen = clen;
        } else if (std::memcmp(ctype, "BIN\0", 4) == 0) {
            bin.assign(glbBytes.data() + pos, glbBytes.data() + pos + clen);
        }
        pos += clen;
    }
    if (!jsonPtr || jsonLen == 0) { outErr = "JSON chunk eksik"; return false; }

    JVal root;
    JParser parser{jsonPtr, jsonPtr + jsonLen};
    if (!parser.parseVal(root)) { outErr = "glTF JSON ayrisma hatasi"; return false; }

    // 1) Textures (textures[0] = 1x1 white)
    outModel.textures.push_back(RgbaImage{1, 1, {255, 255, 255, 255}});
    std::unordered_map<size_t, size_t> imgToSlot;
    if (const JVal* imgs = root.get("images")) {
        const JVal* bvs = root.get("bufferViews");
        for (size_t ii = 0; ii < imgs->size(); ++ii) {
            const JVal* im = imgs->at(ii);
            int bvIdx = (im && im->get("bufferView")) ? im->get("bufferView")->asInt(-1) : -1;
            const JVal* bv = (bvs && bvIdx >= 0) ? bvs->at(size_t(bvIdx)) : nullptr;
            if (!bv) continue;
            size_t off = size_t(std::max(0, bv->get("byteOffset") ? bv->get("byteOffset")->asInt(0) : 0));
            size_t len = size_t(std::max(0, bv->get("byteLength") ? bv->get("byteLength")->asInt(0) : 0));
            if (off + len <= bin.size()) {
                RgbaImage decoded;
                if (decodeImageWic(bin.data() + off, len, decoded)) {
                    imgToSlot[ii] = outModel.textures.size();
                    outModel.textures.push_back(std::move(decoded));
                }
            }
        }
    }
    std::unordered_map<size_t, size_t> gltfTexToSlot;
    if (const JVal* texs = root.get("textures")) {
        for (size_t ti = 0; ti < texs->size(); ++ti) {
            const JVal* t = texs->at(ti);
            int src = (t && t->get("source")) ? t->get("source")->asInt(-1) : -1;
            auto it = imgToSlot.find(size_t(src));
            if (src >= 0 && it != imgToSlot.end()) gltfTexToSlot[ti] = it->second;
        }
    }

    // 2) Node world transforms
    const JVal* nodes = root.get("nodes");
    size_t nNodes = nodes ? nodes->size() : 0;
    std::vector<int> parentOf(nNodes, -1);
    for (size_t ni = 0; ni < nNodes; ++ni) {
        const JVal* ch = nodes->at(ni)->get("children");
        if (!ch) continue;
        for (size_t ci = 0; ci < ch->size(); ++ci) {
            int cIdx = ch->at(ci)->asInt(-1);
            if (cIdx >= 0 && size_t(cIdx) < nNodes) parentOf[size_t(cIdx)] = int(ni);
        }
    }
    std::vector<Mat4> nodeWorld(nNodes, Mat4::identity());
    std::vector<bool> nodeDone(nNodes, false);
    auto resolveNode = [&](auto& self, size_t i) -> void {
        if (nodeDone[i]) return;
        Mat4 local = nodeLocalMat(*nodes->at(i));
        if (parentOf[i] >= 0) {
            self(self, size_t(parentOf[i]));
            nodeWorld[i] = nodeWorld[size_t(parentOf[i])] * local;
        } else {
            nodeWorld[i] = local;
        }
        nodeDone[i] = true;
    };
    for (size_t i = 0; i < nNodes; ++i) resolveNode(resolveNode, i);

    Mat4 toRage = gltfToRageMat();
    Mat4 fromRage = toRage.inverseAffine();

    // 3) Skin joints
    bool hasSkin = false;
    if (!isVehicle && root.get("skins") && root.get("skins")->size() > 0) {
        const JVal* skin = root.get("skins")->at(0);
        const JVal* jArr = skin ? skin->get("joints") : nullptr;
        if (jArr && jArr->size() > 0) {
            Accessor ibmAcc;
            bool hasIbm = false;
            if (const JVal* ib = skin->get("inverseBindMatrices"))
                hasIbm = Accessor::fromGltf(root, bin, ib->asInt(-1), ibmAcc);

            std::vector<int> jointNodes(jArr->size(), -1);
            std::unordered_map<int, int> nodeToJoint;
            for (size_t ji = 0; ji < jArr->size(); ++ji) {
                int ni = jArr->at(ji)->asInt(-1);
                jointNodes[ji] = ni;
                nodeToJoint[ni] = int(ji);
            }

            for (size_t ji = 0; ji < jointNodes.size(); ++ji) {
                int ni = jointNodes[ji];
                std::string jname = "joint";
                if (ni >= 0 && size_t(ni) < nNodes && nodes->at(size_t(ni))->get("name"))
                    jname = nodes->at(size_t(ni))->get("name")->asStr();
                int pNode = (ni >= 0 && size_t(ni) < nNodes) ? parentOf[size_t(ni)] : -1;
                int parentJoint = -1;
                if (pNode >= 0) {
                    auto it = nodeToJoint.find(pNode);
                    if (it != nodeToJoint.end()) parentJoint = it->second;
                }
                Mat4 wRage = toRage * ((ni >= 0 && size_t(ni) < nNodes) ? nodeWorld[size_t(ni)] : Mat4::identity());
                Vec3 restPos = wRage.transformPoint({0.f, 0.f, 0.f});
                Mat4 invBind = Mat4::fromTrs(restPos, Quat::identity(), {1.f, 1.f, 1.f}).inverseAffine();
                if (hasIbm && ji < ibmAcc.count) {
                    float m[16];
                    for (int c = 0; c < 16; ++c) m[c] = ibmAcc.readF32(ji, size_t(c));
                    invBind = toRage * Mat4::fromCols(m) * fromRage;
                }
                JointMeta jm = mapHumanoidJoint(jname);
                SkinnedJoint sj;
                sj.name = jname;
                sj.parent = parentJoint;
                sj.restPos = restPos;
                sj.hasPair = jm.hasPair;
                sj.pairFrom = jm.pairFrom;
                sj.pairTo = jm.pairTo;
                sj.maxSwingRad = jm.maxSwing;
                sj.aimWeight = jm.aimWeight;
                sj.isHips = jm.isHips;
                sj.invBind = invBind;
                outModel.joints.push_back(std::move(sj));
            }

            struct ChildChoice { bool valid = false; int score = -1000; float dist = 0.f; Vec3 pos; };
            std::vector<ChildChoice> childBest(outModel.joints.size());
            for (const auto& ch : outModel.joints) {
                if (ch.parent < 0 || size_t(ch.parent) >= outModel.joints.size()) continue;
                std::string pLow = toLower(outModel.joints[size_t(ch.parent)].name);
                std::string cLow = toLower(ch.name);
                float dist = (ch.restPos - outModel.joints[size_t(ch.parent)].restPos).len();
                if (dist <= 0.015f) continue;
                bool pAx = pLow.find("hips") != std::string::npos || pLow.find("pelvis") != std::string::npos ||
                           pLow.find("spine") != std::string::npos || pLow.find("chest") != std::string::npos ||
                           pLow.find("neck") != std::string::npos;
                bool cAx = cLow.find("spine") != std::string::npos || cLow.find("chest") != std::string::npos ||
                           cLow.find("neck") != std::string::npos || cLow.find("head") != std::string::npos;
                bool cLm = cLow.find("leg") != std::string::npos || cLow.find("thigh") != std::string::npos ||
                           cLow.find("shoulder") != std::string::npos || cLow.find("clavicle") != std::string::npos ||
                           cLow.find("arm") != std::string::npos;
                int score = pAx ? (cAx ? 100 : (cLm ? -100 : 0)) : 10;
                auto& best = childBest[size_t(ch.parent)];
                if (!best.valid || score > best.score || (score == best.score && dist > best.dist)) {
                    best = {true, score, dist, ch.restPos};
                }
            }
            for (size_t ji = 0; ji < outModel.joints.size(); ++ji) {
                auto& j = outModel.joints[ji];
                std::string low = toLower(j.name);
                bool isAx = low.find("hips") != std::string::npos || low.find("pelvis") != std::string::npos ||
                            low.find("spine") != std::string::npos || low.find("chest") != std::string::npos ||
                            low.find("neck") != std::string::npos || low.find("head") != std::string::npos;
                if (childBest[ji].valid && (!isAx || childBest[ji].score >= 0)) {
                    Vec3 d = childBest[ji].pos - j.restPos;
                    if (d.len() > 0.015f) {
                        j.hasRestDir = true;
                        j.restDir = d.normOr({0.f, 0.f, 1.f});
                    }
                } else if (isAx) {
                    j.hasRestDir = true;
                    j.restDir = {0.f, 0.f, 1.f};
                }
                if (j.hasPair) hasSkin = true;
            }
        }
    }

    // 4) Collect mesh primitives
    const JVal* meshes = root.get("meshes");
    const JVal* mats   = root.get("materials");
    struct MeshNode { int meshIdx; Mat4 world; bool skinned; uint16_t role; };
    std::vector<MeshNode> meshNodes;
    bool wheelSeen[4] = {};
    for (size_t ni = 0; ni < nNodes; ++ni) {
        const JVal* nd = nodes->at(ni);
        const JVal* mVal = nd->get("mesh");
        if (!mVal) continue;
        int mi = mVal->asInt(-1);
        if (mi < 0) continue;
        bool skNode = hasSkin && nd->get("skin") != nullptr;
        Mat4 world = skNode ? toRage : (toRage * nodeWorld[ni]);
        uint16_t role = 0;
        if (isVehicle) {
            std::string nname = nd->get("name") ? nd->get("name")->asStr() : "";
            role = vehiclePartRole(nname);
            if (role >= 1 && role <= 4) {
                outModel.wheelPivots[role - 1] = world.transformPoint({0.f, 0.f, 0.f});
                wheelSeen[role - 1] = true;
            } else if (role >= 5 && role <= 6) {
                outModel.doorPivots[role - 5] = world.transformPoint({0.f, 0.f, 0.f});
                outModel.hasDoors[role - 5] = true;
            }
        }
        meshNodes.push_back({mi, world, skNode, role});
    }
    if (meshNodes.empty() && meshes) {
        for (size_t mi = 0; mi < meshes->size(); ++mi)
            meshNodes.push_back({int(mi), toRage, hasSkin, 0});
    }

    std::vector<Vec3> rawPos;
    std::vector<Vec3> rawNorm;
    std::vector<float> rawUv;
    std::vector<uint16_t> rawJ;
    std::vector<float> rawW;

    for (const auto& mn : meshNodes) {
        const JVal* mesh = meshes ? meshes->at(size_t(mn.meshIdx)) : nullptr;
        const JVal* prims = mesh ? mesh->get("primitives") : nullptr;
        if (!prims) continue;
        for (size_t pi = 0; pi < prims->size(); ++pi) {
            const JVal* prim = prims->at(pi);
            int mode = prim->get("mode") ? prim->get("mode")->asInt(4) : 4;
            if (mode != 4) continue;
            const JVal* attrs = prim->get("attributes");
            if (!attrs || !attrs->get("POSITION")) continue;

            Accessor posAcc, normAcc, uvAcc, jAcc, wAcc;
            if (!Accessor::fromGltf(root, bin, attrs->get("POSITION")->asInt(-1), posAcc)) continue;
            bool hasNorm = attrs->get("NORMAL") && Accessor::fromGltf(root, bin, attrs->get("NORMAL")->asInt(-1), normAcc);
            bool hasUv   = attrs->get("TEXCOORD_0") && Accessor::fromGltf(root, bin, attrs->get("TEXCOORD_0")->asInt(-1), uvAcc);
            bool hasJW   = mn.skinned && attrs->get("JOINTS_0") && attrs->get("WEIGHTS_0") &&
                           Accessor::fromGltf(root, bin, attrs->get("JOINTS_0")->asInt(-1), jAcc) &&
                           Accessor::fromGltf(root, bin, attrs->get("WEIGHTS_0")->asInt(-1), wAcc);

            float baseColor[4] = {1.f, 1.f, 1.f, 1.f};
            size_t texIndex = 0;
            uint8_t matClass = isVehicle ? MAT_CAR_PAINT : MAT_CHARACTER;
            if (prim->get("material") && mats) {
                const JVal* mat = mats->at(size_t(std::max(0, prim->get("material")->asInt(0))));
                if (mat) {
                    std::string matName = mat->get("name") ? mat->get("name")->asStr() : "";
                    float metallic = 0.f, roughness = 0.5f;
                    if (const JVal* pbr = mat->get("pbrMetallicRoughness")) {
                        if (const JVal* bcf = pbr->get("baseColorFactor"); bcf && bcf->size() == 4) {
                            for (int c = 0; c < 4; ++c) baseColor[c] = float(bcf->at(size_t(c))->asNum(1.0));
                        }
                        if (pbr->get("metallicFactor")) metallic = float(pbr->get("metallicFactor")->asNum(0.0));
                        if (pbr->get("roughnessFactor")) roughness = float(pbr->get("roughnessFactor")->asNum(0.5));
                        if (const JVal* bct = pbr->get("baseColorTexture"); bct && bct->get("index")) {
                            int ti = bct->get("index")->asInt(-1);
                            auto it = gltfTexToSlot.find(size_t(ti));
                            if (ti >= 0 && it != gltfTexToSlot.end()) texIndex = it->second;
                        }
                    }
                    matClass = classifyMaterial(isVehicle, matName, metallic, roughness, baseColor[3]);
                }
            }

            uint32_t baseV = uint32_t(outModel.verts.size());
            uint32_t idxStart = uint32_t(outModel.indices.size());

            rawPos.resize(posAcc.count);
            rawNorm.resize(posAcc.count);
            rawUv.resize(posAcc.count * 2);
            rawJ.resize(posAcc.count * 4);
            rawW.resize(posAcc.count * 4);

            for (size_t vi = 0; vi < posAcc.count; ++vi) {
                Vec3 pr{posAcc.readF32(vi, 0), posAcc.readF32(vi, 1), posAcc.readF32(vi, 2)};
                rawPos[vi] = mn.world.transformPoint(pr);
                rawNorm[vi] = hasNorm
                    ? mn.world.transformDir({normAcc.readF32(vi, 0), normAcc.readF32(vi, 1), normAcc.readF32(vi, 2)}).normOr({0.f, 0.f, 1.f})
                    : Vec3{0.f, 0.f, 0.f};
                rawUv[vi * 2]     = hasUv ? uvAcc.readF32(vi, 0) : 0.f;
                rawUv[vi * 2 + 1] = hasUv ? uvAcc.readF32(vi, 1) : 0.f;
                if (hasJW) {
                    for (size_t k = 0; k < 4; ++k) {
                        rawJ[vi * 4 + k] = uint16_t(jAcc.readU32(vi, k));
                        rawW[vi * 4 + k] = wAcc.readF32(vi, k);
                    }
                } else {
                    rawJ[vi * 4 + 0] = mn.role; rawJ[vi * 4 + 1] = rawJ[vi * 4 + 2] = rawJ[vi * 4 + 3] = 0;
                    rawW[vi * 4 + 0] = 1.f;     rawW[vi * 4 + 1] = rawW[vi * 4 + 2] = rawW[vi * 4 + 3] = 0.f;
                }
            }

            Accessor idxAcc;
            if (prim->get("indices") && Accessor::fromGltf(root, bin, prim->get("indices")->asInt(-1), idxAcc)) {
                for (size_t ii = 0; ii < idxAcc.count; ++ii)
                    outModel.indices.push_back(baseV + idxAcc.readU32(ii, 0));
            } else {
                for (size_t ii = 0; ii < posAcc.count; ++ii)
                    outModel.indices.push_back(baseV + uint32_t(ii));
            }

            uint32_t idxCount = uint32_t(outModel.indices.size()) - idxStart;
            if (!hasNorm && idxCount >= 3) {
                for (size_t ii = idxStart; ii + 2 < outModel.indices.size(); ii += 3) {
                    size_t i0 = outModel.indices[ii] - baseV;
                    size_t i1 = outModel.indices[ii + 1] - baseV;
                    size_t i2 = outModel.indices[ii + 2] - baseV;
                    if (i0 < posAcc.count && i1 < posAcc.count && i2 < posAcc.count) {
                        Vec3 fn = (rawPos[i1] - rawPos[i0]).cross(rawPos[i2] - rawPos[i0]);
                        rawNorm[i0] = rawNorm[i0] + fn;
                        rawNorm[i1] = rawNorm[i1] + fn;
                        rawNorm[i2] = rawNorm[i2] + fn;
                    }
                }
            }
            for (size_t vi = 0; vi < posAcc.count; ++vi) {
                outModel.verts.push_back(packVertex(
                    rawPos[vi], rawNorm[vi], rawUv[vi * 2], rawUv[vi * 2 + 1],
                    baseColor, &rawJ[vi * 4], &rawW[vi * 4]));
            }
            if (idxCount >= 3) {
                outModel.parts.push_back({idxStart, idxCount, texIndex, false, matClass});
            }
        }
    }

    if (outModel.verts.empty() || outModel.indices.empty()) {
        outErr = "GLB ucgen mesh icermiyor";
        return false;
    }

    // 5) Ground model Z_min == 0 (center XY for rigid/vehicles)
    float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f, zmin = 1e9f, zmax = -1e9f;
    for (const auto& v : outModel.verts) {
        xmin = std::min(xmin, v.pos[0]); xmax = std::max(xmax, v.pos[0]);
        ymin = std::min(ymin, v.pos[1]); ymax = std::max(ymax, v.pos[1]);
        zmin = std::min(zmin, v.pos[2]); zmax = std::max(zmax, v.pos[2]);
    }
    Vec3 shift = hasSkin ? Vec3{0.f, 0.f, -zmin} : Vec3{-0.5f * (xmin + xmax), -0.5f * (ymin + ymax), -zmin};
    if (shift.lenSq() > 1e-6f) {
        Mat4 tInv = Mat4::fromTrs(shift * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
        for (auto& v : outModel.verts) {
            v.pos[0] += shift.x; v.pos[1] += shift.y; v.pos[2] += shift.z;
        }
        for (auto& j : outModel.joints) {
            j.restPos = j.restPos + shift;
            j.invBind = j.invBind * tInv;
        }
        for (auto& wp2 : outModel.wheelPivots) wp2 = wp2 + shift;
        for (auto& dp : outModel.doorPivots)  dp = dp + shift;
    }

    bool has4Wheels = isVehicle && wheelSeen[0] && wheelSeen[1] && wheelSeen[2] && wheelSeen[3];
    outModel.height = std::max(0.2f, zmax - zmin);
    outModel.shadowRadius = isVehicle ? 0.54f * std::max(xmax - xmin, ymax - ymin) : 0.50f;
    size_t slash = utf8Path.find_last_of("\\/");
    outModel.name = (slash == std::string::npos) ? utf8Path : utf8Path.substr(slash + 1);
    outModel.rig = hasSkin ? RigKind::SkinnedGlb : (has4Wheels ? RigKind::Vehicle4Wheel : RigKind::Rigid);
    return true;
}

Model buildShadowDiscModel() {
    Model m;
    m.name = "shadow_disc";
    m.rig = RigKind::Rigid;
    m.textures.push_back(RgbaImage{1, 1, {255, 255, 255, 255}});
    const float col[4] = {1.f, 1.f, 1.f, 1.f};
    const uint16_t j[4] = {0, 0, 0, 0};
    const float w[4] = {1.f, 0.f, 0.f, 0.f};
    m.verts.push_back(packVertex({0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 0.f, 0.f, col, j, w));
    constexpr int kSeg = 24;
    for (int i = 0; i <= kSeg; ++i) {
        float ang = (float(i) / float(kSeg)) * 6.2831853f;
        float cx = std::cos(ang), cy = std::sin(ang);
        m.verts.push_back(packVertex({cx, cy, 0.f}, {0.f, 0.f, 1.f}, cx, cy, col, j, w));
    }
    for (int i = 1; i <= kSeg; ++i) {
        m.indices.push_back(0);
        m.indices.push_back(uint32_t(i));
        m.indices.push_back(uint32_t(i + 1));
    }
    m.parts.push_back({0, uint32_t(m.indices.size()), 0, false, 0});
    return m;
}

Model buildSimpleBoxmanModel(bool steveStyle) {
    Model m;
    m.name = steveStyle ? "Minecraft Steve" : "Roblox Noob";
    m.rig = RigKind::Articulated6;
    m.textures.push_back(RgbaImage{1, 1, {255, 255, 255, 255}});
    m.shadowRadius = 0.45f;
    m.height = 1.82f;

    auto addBox = [&](float cx, float cy, float cz, float hx, float hy, float hz, uint16_t joint, const float col[4]) {
        uint32_t b = uint32_t(m.verts.size());
        const uint16_t j[4] = {joint, 0, 0, 0};
        const float w[4] = {1.f, 0.f, 0.f, 0.f};
        auto quad = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, Vec3 n) {
            uint32_t qb = uint32_t(m.verts.size());
            m.verts.push_back(packVertex(p0, n, 0.f, 0.f, col, j, w));
            m.verts.push_back(packVertex(p1, n, 1.f, 0.f, col, j, w));
            m.verts.push_back(packVertex(p2, n, 1.f, 1.f, col, j, w));
            m.verts.push_back(packVertex(p3, n, 0.f, 1.f, col, j, w));
            m.indices.push_back(qb); m.indices.push_back(qb + 1); m.indices.push_back(qb + 2);
            m.indices.push_back(qb); m.indices.push_back(qb + 2); m.indices.push_back(qb + 3);
        };
        (void)b;
        quad({cx - hx, cy + hy, cz + hz}, {cx + hx, cy + hy, cz + hz}, {cx + hx, cy + hy, cz - hz}, {cx - hx, cy + hy, cz - hz}, {0, 1, 0});
        quad({cx + hx, cy - hy, cz + hz}, {cx - hx, cy - hy, cz + hz}, {cx - hx, cy - hy, cz - hz}, {cx + hx, cy - hy, cz - hz}, {0, -1, 0});
        quad({cx + hx, cy + hy, cz + hz}, {cx + hx, cy - hy, cz + hz}, {cx + hx, cy - hy, cz - hz}, {cx + hx, cy + hy, cz - hz}, {1, 0, 0});
        quad({cx - hx, cy - hy, cz + hz}, {cx - hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz - hz}, {cx - hx, cy - hy, cz - hz}, {-1, 0, 0});
        quad({cx - hx, cy - hy, cz + hz}, {cx + hx, cy - hy, cz + hz}, {cx + hx, cy + hy, cz + hz}, {cx - hx, cy + hy, cz + hz}, {0, 0, 1});
        quad({cx - hx, cy + hy, cz - hz}, {cx + hx, cy + hy, cz - hz}, {cx + hx, cy - hy, cz - hz}, {cx - hx, cy - hy, cz - hz}, {0, 0, -1});
    };
    const std::array<float, 4> skin{0.72f, 0.48f, 0.34f, 1.f};
    const std::array<float, 4> shirt = steveStyle ? std::array<float, 4>{0.06f, 0.42f, 0.54f, 1.f}
                                                    : std::array<float, 4>{0.08f, 0.35f, 0.78f, 1.f};
    const std::array<float, 4> pants = steveStyle ? std::array<float, 4>{0.14f, 0.14f, 0.46f, 1.f}
                                                    : std::array<float, 4>{0.22f, 0.56f, 0.18f, 1.f};
    const std::array<float, 4> headCol = steveStyle ? skin : std::array<float, 4>{0.96f, 0.80f, 0.16f, 1.f};
    addBox(0.f, 0.f, 1.03f, 0.22f, 0.12f, 0.33f, 0, shirt.data()); // Torso
    addBox(0.f, 0.f, 1.59f, 0.21f, 0.21f, 0.21f, 1, headCol.data()); // Head
    addBox(-0.34f, 0.f, 1.03f, 0.11f, 0.11f, 0.33f, 2, shirt.data()); // L_Arm
    addBox(0.34f, 0.f, 1.03f, 0.11f, 0.11f, 0.33f, 3, shirt.data()); // R_Arm
    addBox(-0.12f, 0.f, 0.35f, 0.11f, 0.11f, 0.35f, 4, pants.data()); // L_Leg
    addBox(0.12f, 0.f, 0.35f, 0.11f, 0.11f, 0.35f, 5, pants.data()); // R_Leg
    m.parts.push_back({0, uint32_t(m.indices.size()), 0, false, MAT_CHARACTER});
    return m;
}

// --- Kinematic Skeleton Evaluators (matching avatar/model.rs 1:1) ---

bool LivePose::dirLocal(int a, int b, Vec3& out) const {
    if (a < 0 || b < 0 || a >= kJointCount || b >= kJointCount) return false;
    if (!hasBone[a] || !hasBone[b]) return false;
    Vec3 d = boneLocal[b] - boneLocal[a];
    float len = d.len();
    if (len > 0.02f) {
        out = d * (1.f / len);
        return true;
    }
    return false;
}

bool LivePose::lineYaw(int a, int b, float minSpan, float maxRad, float& outYaw) const {
    if (!hasBone[a] || !hasBone[b]) return false;
    Vec3 v = boneLocal[b] - boneLocal[a];
    float span = std::hypot(v.x, v.y);
    if (span > minSpan) {
        outYaw = std::max(-maxRad, std::min(maxRad, std::atan2(v.y, v.x)));
        return true;
    }
    return false;
}

Vec3 evaluateCharacterBones(const Model& m, const LivePose& pose, float dt,
                            std::vector<Quat>& smoothState, Mat4 outMats[kMaxGpuBones]) {
    Vec3 pelXY{0.f, 0.f, 0.f};
    if (pose.hasBone[J_Pelvis]) {
        float px = std::max(-0.55f, std::min(0.55f, pose.boneLocal[J_Pelvis].x));
        float py = std::max(-0.55f, std::min(0.55f, pose.boneLocal[J_Pelvis].y));
        pelXY = pose.entityRight * px + pose.entityFwd * py;
    }
    Vec3 rootOrigin{pose.entityPos.x + pelXY.x, pose.entityPos.y + pelXY.y, pose.feetZ};
    Mat4 rootWorld = Mat4::fromBasis(
        pose.entityRight * pose.scale,
        pose.entityFwd * pose.scale,
        pose.entityUp * pose.scale,
        rootOrigin);

    bool busyHands = (pose.actionMask & 7u) != 0u;
    bool inMelee   = (pose.actionMask & 4u) != 0u;
    bool vehTrans  = (pose.actionMask & 8u) != 0u;
    bool hasLive   = pose.hasBone[J_Pelvis];
    float smoothHz = hasLive ? ((inMelee || busyHands) ? 34.f : 24.f) : 20.f;
    float dtSafe   = std::max(0.001f, std::min(0.1f, dt));
    float smoothAlpha = std::max(0.16f, std::min(0.72f, 1.f - std::exp(-dtSafe * smoothHz)));

    float maxHipYaw = vehTrans ? 0.45f : 0.78f;
    float maxChestTwist = vehTrans ? 0.40f : 0.68f;
    float hipYaw = 0.f;
    pose.lineYaw(J_LThigh, J_RThigh, 0.06f, maxHipYaw, hipYaw);
    float shoulderYaw = hipYaw;
    pose.lineYaw(J_LUpperArm, J_RUpperArm, 0.12f, 1.10f, shoulderYaw);
    float pelvisTwist = hipYaw * 0.55f;
    float chestTwist = std::max(-maxChestTwist, std::min(maxChestTwist, shoulderYaw - pelvisTwist));

    if (m.rig == RigKind::Rigid || m.rig == RigKind::Vehicle4Wheel) {
        outMats[0] = rootWorld;
        return rootOrigin;
    }

    if (m.rig == RigKind::Articulated6) {
        float spdFac = std::max(0.f, std::min(1.f, pose.speed / 5.5f));
        float swing = std::sin(pose.phase) * spdFac * 0.72f;
        float bob = pose.inAir ? 0.f : std::fabs(std::sin(pose.phase)) * std::min(1.f, pose.speed / 6.f) * 0.04f;
        Quat torsoRot = Quat::fromAxisAngle({0.f, 0.f, 1.f}, shoulderYaw * 0.75f);
        Vec3 spDir;
        if (pose.dirLocal(J_Pelvis, J_Spine4, spDir)) {
            torsoRot = Quat::identity().slerp(Quat::fromToClamped({0.f, 0.f, 1.f}, spDir, 0.40f), 0.55f) * torsoRot;
        }
        Quat headRot = Quat::identity();
        Vec3 hdDir;
        if (pose.dirLocal(J_Neck, J_Head, hdDir)) {
            hdDir.y -= 0.18f;
            headRot = Quat::fromToClamped({0.f, 0.f, 1.f}, hdDir.normOr({0.f, 0.f, 1.f}), 0.48f);
        }
        auto aimOr = [&](int a, int b, float fbPitch, float maxA) {
            Vec3 d;
            if (pose.dirLocal(a, b, d)) return Quat::fromToClamped({0.f, 0.f, -1.f}, d, maxA);
            return Quat::fromAxisAngle({1.f, 0.f, 0.f}, fbPitch);
        };
        Quat targets[6] = {
            torsoRot, headRot,
            aimOr(J_LUpperArm, J_LForearm, -swing, 1.85f),
            aimOr(J_RUpperArm, J_RForearm,  swing, 1.85f),
            aimOr(J_LThigh,    J_LCalf,     swing * 0.9f, 1.40f),
            aimOr(J_RThigh,    J_RCalf,    -swing * 0.9f, 1.40f)
        };
        if (smoothState.size() != 6) {
            smoothState.assign(targets, targets + 6);
        } else {
            for (int i = 0; i < 6; ++i) smoothState[size_t(i)] = smoothState[size_t(i)].slerp(targets[i], smoothAlpha);
        }
        const Vec3 pivots[6] = {
            {0.f, 0.f, 0.70f}, {0.f, 0.f, 1.38f},
            {-0.34f, 0.f, 1.32f}, {0.34f, 0.f, 1.32f},
            {-0.14f, 0.f, 0.70f}, {0.14f, 0.f, 0.70f}
        };
        for (int i = 0; i < 6; ++i) {
            Mat4 local = Mat4::fromTrs(pivots[i] + Vec3{0.f, 0.f, bob}, smoothState[size_t(i)], {1.f, 1.f, 1.f})
                       * Mat4::fromTrs(pivots[i] * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
            outMats[i] = rootWorld * local;
        }
        return rootOrigin;
    }

    // RigKind::SkinnedGlb
    const size_t n = std::min<size_t>(m.joints.size(), kMaxGpuBones);
    if (smoothState.size() != n) smoothState.assign(n, Quat::identity());

    Quat posedRot[kMaxGpuBones];
    Vec3 posedPos[kMaxGpuBones];
    bool done[kMaxGpuBones] = {};
    for (size_t i = 0; i < n; ++i) posedRot[i] = Quat::identity();

    float swing = std::sin(pose.phase) * std::max(0.f, std::min(1.f, pose.speed / 5.5f)) * 0.62f;
    auto procDir = [&](int a, int b, Vec3& out) -> bool {
        float pitch = 0.f;
        if (a == J_LUpperArm && b == J_LForearm) pitch = -swing;
        else if (a == J_RUpperArm && b == J_RForearm) pitch = swing;
        else if (a == J_LThigh && b == J_LCalf) pitch = swing * 0.85f;
        else if (a == J_RThigh && b == J_RCalf) pitch = -swing * 0.85f;
        else return false;
        out = Quat::fromAxisAngle({1.f, 0.f, 0.f}, pitch).rotate({0.f, 0.f, -1.f});
        return true;
    };

    for (size_t pass = 0; pass < n; ++pass) {
        bool progress = false;
        for (size_t ji = 0; ji < n; ++ji) {
            if (done[ji]) continue;
            const auto& j = m.joints[ji];
            if (j.parent >= 0 && size_t(j.parent) < n && !done[size_t(j.parent)]) continue;

            Quat baseRot = Quat::identity();
            Vec3 basePos = j.restPos;
            if (j.parent >= 0 && size_t(j.parent) < n) {
                baseRot = posedRot[size_t(j.parent)];
                Vec3 offset = j.restPos - m.joints[size_t(j.parent)].restPos;
                basePos = posedPos[size_t(j.parent)] + baseRot.rotate(offset);
            }

            std::string low = toLower(j.name);
            Quat yawTwist = Quat::identity();
            if (j.isHips) yawTwist = Quat::fromAxisAngle({0.f, 0.f, 1.f}, pelvisTwist);
            else if (low.find("spine2") != std::string::npos || low.find("chest") != std::string::npos || low.find("spine4") != std::string::npos)
                yawTwist = Quat::fromAxisAngle({0.f, 0.f, 1.f}, chestTwist * 0.55f);
            else if (low.find("spine") != std::string::npos)
                yawTwist = Quat::fromAxisAngle({0.f, 0.f, 1.f}, chestTwist * 0.45f);
            else if (low.find("head") != std::string::npos)
                yawTwist = Quat::fromAxisAngle({0.f, 0.f, 1.f}, -chestTwist * 0.35f);

            Quat targetDelta = yawTwist;
            bool isClav = !j.hasPair && (low.find("shoulder") != std::string::npos || low.find("clavicle") != std::string::npos);
            if (isClav) {
                bool isL = low.find("left") != std::string::npos || low.rfind("l_", 0) == 0 ||
                           (low.size() >= 2 && (low.compare(low.size() - 2, 2, "_l") == 0 || low.compare(low.size() - 2, 2, ".l") == 0));
                int pf = isL ? J_LUpperArm : J_RUpperArm;
                int pt = isL ? J_LForearm  : J_RForearm;
                Vec3 armRest;
                bool hasArmRest = false;
                for (size_t ci = 0; ci < n; ++ci) {
                    if (m.joints[ci].parent == int(ji) && m.joints[ci].hasPair &&
                        m.joints[ci].pairFrom == pf && m.joints[ci].pairTo == pt && m.joints[ci].hasRestDir) {
                        armRest = m.joints[ci].restDir;
                        hasArmRest = true;
                        break;
                    }
                }
                Vec3 liveArm;
                if (hasArmRest && pose.dirLocal(pf, pt, liveArm)) {
                    Vec3 cur = baseRot.rotate(armRest);
                    Quat raw = Quat::fromToClamped(cur, liveArm, 1.9f);
                    targetDelta = Quat::identity().slerp(raw, 0.30f);
                }
            }

            if (j.hasRestDir && j.hasPair && j.aimWeight > 0.01f) {
                Vec3 curDir = (yawTwist * baseRot).rotate(j.restDir);
                Vec3 targetDir;
                bool haveTarget = false;
                if (j.pairFrom == J_Pelvis && j.pairTo == J_Spine4) {
                    if (pose.hasBone[J_Pelvis] && pose.hasBone[J_LUpperArm] && pose.hasBone[J_RUpperArm]) {
                        Vec3 midSh = (pose.boneLocal[J_LUpperArm] + pose.boneLocal[J_RUpperArm]) * 0.5f;
                        Vec3 d = midSh - pose.boneLocal[J_Pelvis];
                        d.y += 0.036f;
                        if (d.len() > 0.05f) {
                            targetDir = d.normOr(curDir);
                            haveTarget = true;
                        }
                    }
                }
                if (!haveTarget) haveTarget = pose.dirLocal(j.pairFrom, j.pairTo, targetDir);
                if (!haveTarget) haveTarget = procDir(j.pairFrom, j.pairTo, targetDir);

                if (haveTarget) {
                    if (j.pairFrom == J_Neck && j.pairTo == J_Head) {
                        targetDir.y -= 0.18f;
                        targetDir = targetDir.normOr(curDir);
                    }
                    if (!busyHands) {
                        if (j.pairFrom == J_LUpperArm && j.pairTo == J_LForearm && targetDir.x > -0.10f) {
                            targetDir.x = std::max(-0.42f, targetDir.x - 0.07f);
                            targetDir = targetDir.normOr(curDir);
                        } else if (j.pairFrom == J_RUpperArm && j.pairTo == J_RForearm && targetDir.x < 0.10f) {
                            targetDir.x = std::min(0.42f, targetDir.x + 0.07f);
                            targetDir = targetDir.normOr(curDir);
                        }
                    }
                    bool isUpperArm = (j.pairFrom == J_LUpperArm && j.pairTo == J_LForearm) ||
                                      (j.pairFrom == J_RUpperArm && j.pairTo == J_RForearm);
                    if (isUpperArm) {
                        Vec3 chestFwd = baseRot.rotate({0.f, 1.f, 0.f});
                        float backDot = targetDir.dot(chestFwd);
                        float minFwd = vehTrans ? -0.22f : -0.45f;
                        if (backDot < minFwd) {
                            targetDir = (targetDir + chestFwd * (minFwd - backDot)).normOr(curDir);
                        }
                    }
                    bool isArmSeg = isUpperArm ||
                                    (j.pairFrom == J_LForearm && j.pairTo == J_LHand) ||
                                    (j.pairFrom == J_RForearm && j.pairTo == J_RHand);
                    float effW = (busyHands && isArmSeg) ? 0.97f : ((vehTrans && isUpperArm) ? 0.65f : j.aimWeight);
                    float effMax = (vehTrans && isUpperArm) ? std::min(j.maxSwingRad, 1.15f)
                                 : ((!busyHands && isUpperArm) ? std::min(j.maxSwingRad, 1.55f) : j.maxSwingRad);
                    Quat rawSwing = Quat::fromToClamped(curDir, targetDir, effMax);
                    Quat weighted = Quat::identity().slerp(rawSwing, effW);
                    targetDelta = weighted * yawTwist;
                }
            }

            float clavAlpha = isClav ? std::max(0.10f, std::min(0.48f, smoothAlpha * 0.65f)) : smoothAlpha;
            smoothState[ji] = smoothState[ji].slerp(targetDelta, clavAlpha);
            Quat finalRot = smoothState[ji] * baseRot;
            posedRot[ji] = finalRot;
            posedPos[ji] = basePos;

            Mat4 localSkin = Mat4::fromTrs(basePos, finalRot, {1.f, 1.f, 1.f})
                           * Mat4::fromTrs(j.restPos * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
            outMats[ji] = rootWorld * localSkin;
            done[ji] = true;
            progress = true;
        }
        if (!progress) break;
    }
    return rootOrigin;
}

void evaluateCharacterSeatedBones(const Model& m, Vec3 vRight, Vec3 vFwd, Vec3 vUp,
                                  Vec3 vOrigin, float vehScale, float steerRad,
                                  Mat4 outMats[kMaxGpuBones]) {
    float seatScale = 0.96f * vehScale;
    Vec3 seatLocal{-0.32f * vehScale, -0.14f * vehScale, -0.54f * vehScale};
    Vec3 seatOrigin = vOrigin + vRight * seatLocal.x + vFwd * seatLocal.y + vUp * seatLocal.z;
    Mat4 rootWorld = Mat4::fromBasis(vRight * seatScale, vFwd * seatScale, vUp * seatScale, seatOrigin);
    float turn = std::max(-0.6f, std::min(0.6f, steerRad));

    if (m.rig != RigKind::SkinnedGlb) {
        for (int i = 0; i < 6; ++i) outMats[i] = rootWorld;
        return;
    }

    const size_t n = std::min<size_t>(m.joints.size(), kMaxGpuBones);
    Quat posedRot[kMaxGpuBones];
    Vec3 posedPos[kMaxGpuBones];
    bool done[kMaxGpuBones] = {};
    for (size_t i = 0; i < n; ++i) posedRot[i] = Quat::identity();

    for (size_t pass = 0; pass < n; ++pass) {
        bool progress = false;
        for (size_t ji = 0; ji < n; ++ji) {
            if (done[ji]) continue;
            const auto& j = m.joints[ji];
            if (j.parent >= 0 && size_t(j.parent) < n && !done[size_t(j.parent)]) continue;
            Quat baseRot = Quat::identity();
            Vec3 basePos = j.restPos;
            if (j.parent >= 0 && size_t(j.parent) < n) {
                baseRot = posedRot[size_t(j.parent)];
                basePos = posedPos[size_t(j.parent)] + baseRot.rotate(j.restPos - m.joints[size_t(j.parent)].restPos);
            }
            std::string low = toLower(j.name);
            bool isL = low.find("left") != std::string::npos || low.rfind("l_", 0) == 0;
            bool isR = low.find("right") != std::string::npos || low.rfind("r_", 0) == 0;
            Quat delta = Quat::identity();
            if (low.find("upleg") != std::string::npos || low.find("thigh") != std::string::npos) {
                delta = Quat::fromAxisAngle({1.f, 0.f, 0.f}, 1.72f);
            } else if ((low.find("leg") != std::string::npos || low.find("calf") != std::string::npos) && low.find("upleg") == std::string::npos) {
                delta = Quat::fromAxisAngle({1.f, 0.f, 0.f}, -0.65f);
            } else if (low.find("forearm") != std::string::npos || low.find("lowerarm") != std::string::npos) {
                delta = Quat::fromAxisAngle({0.f, 0.f, 1.f}, isL ? -0.28f : 0.28f) * Quat::fromAxisAngle({1.f, 0.f, 0.f}, 0.35f);
            } else if (low.find("arm") != std::string::npos && low.find("shoulder") == std::string::npos) {
                float lift = 1.08f + (isL ? -turn * 0.32f : turn * 0.32f);
                float inward = isL ? -0.18f : (isR ? 0.18f : 0.f);
                delta = Quat::fromAxisAngle({0.f, 0.f, 1.f}, inward) * Quat::fromAxisAngle({1.f, 0.f, 0.f}, lift);
            } else if (low.find("head") != std::string::npos) {
                delta = Quat::fromAxisAngle({0.f, 0.f, 1.f}, turn * 0.45f);
            } else if (low.find("spine") != std::string::npos) {
                delta = Quat::fromAxisAngle({1.f, 0.f, 0.f}, -0.10f);
            }
            Quat finalRot = delta * baseRot;
            posedRot[ji] = finalRot;
            posedPos[ji] = basePos;
            Mat4 localSkin = Mat4::fromTrs(basePos, finalRot, {1.f, 1.f, 1.f})
                           * Mat4::fromTrs(j.restPos * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
            outMats[ji] = rootWorld * localSkin;
            done[ji] = true;
            progress = true;
        }
        if (!progress) break;
    }
}

Vec3 evaluateVehicleBones(const Model& m, const VehicleAnim& anim, Mat4 outMats[kMaxGpuBones]) {
    float gnd = (std::isfinite(anim.groundOffset) && anim.groundOffset > 0.12f && anim.groundOffset < 1.6f)
                    ? anim.groundOffset : 0.38f;
    Vec3 origin = anim.pos + anim.up * (-gnd + anim.zOffset);
    Mat4 world = Mat4::fromBasis(anim.right * anim.scale, anim.fwd * anim.scale, anim.up * anim.scale, origin);
    if (m.rig != RigKind::Vehicle4Wheel) {
        outMats[0] = world;
        return origin;
    }

    Vec3 suspPiv{0.f, 0.f, 0.45f};
    Quat qSusp = Quat::fromAxisAngle({1.f, 0.f, 0.f}, std::max(-0.07f, std::min(0.07f, anim.bodyPitch)))
               * Quat::fromAxisAngle({0.f, 1.f, 0.f}, std::max(-0.08f, std::min(0.08f, anim.bodyRoll)));
    Mat4 bodyLocal = Mat4::fromTrs(suspPiv, qSusp, {1.f, 1.f, 1.f})
                   * Mat4::fromTrs(suspPiv * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
    Mat4 bodyWorld = world * bodyLocal;
    for (int i = 0; i < 7; ++i) outMats[i] = bodyWorld;

    Quat qSpin = Quat::fromAxisAngle({1.f, 0.f, 0.f}, -anim.wheelSpinRad);
    Quat qSteer = Quat::fromAxisAngle({0.f, 0.f, 1.f}, std::max(-0.55f, std::min(0.55f, anim.steerRad)));
    for (int wi = 0; wi < 4; ++wi) {
        Vec3 piv = m.wheelPivots[wi];
        Quat q = (wi < 2) ? (qSteer * qSpin) : qSpin;
        Mat4 lw = Mat4::fromTrs(piv, q, {1.f, 1.f, 1.f})
                * Mat4::fromTrs(piv * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
        outMats[wi + 1] = world * lw;
    }
    const float doorAng[2] = {
        -std::max(0.f, std::min(1.f, anim.doorFL)) * 1.08f,
         std::max(0.f, std::min(1.f, anim.doorFR)) * 1.08f
    };
    for (int di = 0; di < 2; ++di) {
        if (m.hasDoors[di]) {
            Vec3 piv = m.doorPivots[di];
            Quat q = Quat::fromAxisAngle({0.f, 0.f, 1.f}, doorAng[di]);
            Mat4 ld = Mat4::fromTrs(piv, q, {1.f, 1.f, 1.f})
                    * Mat4::fromTrs(piv * -1.f, Quat::identity(), {1.f, 1.f, 1.f});
            outMats[5 + di] = bodyWorld * ld;
        }
    }
    return origin;
}

}  // namespace avatar3d_model
