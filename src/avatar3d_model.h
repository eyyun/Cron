// Cron - Evrensel 3D Karakter & Araç Model Yükleyici ve İskelet Değerlendiricisi (RAGE Z-yukarı).
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace avatar3d_model {

constexpr int kJointCount = 17;
constexpr int kMaxGpuBones = 64;

constexpr int J_Pelvis    = 0;
constexpr int J_Spine1    = 1;
constexpr int J_Spine4    = 2;
constexpr int J_Neck      = 3;
constexpr int J_Head      = 4;
constexpr int J_LUpperArm = 5;
constexpr int J_LForearm  = 6;
constexpr int J_LHand     = 7;
constexpr int J_RUpperArm = 8;
constexpr int J_RForearm  = 9;
constexpr int J_RHand     = 10;
constexpr int J_LThigh    = 11;
constexpr int J_LCalf     = 12;
constexpr int J_LFoot     = 13;
constexpr int J_RThigh    = 14;
constexpr int J_RCalf     = 15;
constexpr int J_RFoot     = 16;

constexpr uint8_t MAT_CHARACTER     = 0;
constexpr uint8_t MAT_CAR_PAINT     = 1;
constexpr uint8_t MAT_CAR_GLASS     = 2;
constexpr uint8_t MAT_CAR_CHROME    = 3;
constexpr uint8_t MAT_CAR_RUBBER    = 4;
constexpr uint8_t MAT_CAR_HEADLIGHT = 5;
constexpr uint8_t MAT_CAR_TAILLIGHT = 6;
constexpr uint8_t MAT_CAR_PLATE     = 7;

struct Vec3 {
    float x = 0.f, y = 0.f, z = 0.f;
    Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float dot(Vec3 o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(Vec3 o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    float lenSq() const { return dot(*this); }
    float len() const { return std::sqrt(lenSq()); }
    Vec3 normOr(Vec3 fb) const {
        float l = len();
        return (l > 1e-6f) ? Vec3{x / l, y / l, z / l} : fb;
    }
};

struct Quat {
    float x = 0.f, y = 0.f, z = 0.f, w = 1.f;
    static constexpr Quat identity() { return {0.f, 0.f, 0.f, 1.f}; }
    static Quat fromAxisAngle(Vec3 axis, float angle);
    static Quat fromToClamped(Vec3 from, Vec3 to, float maxAngle);
    Quat norm() const;
    Quat operator*(Quat o) const;
    Vec3 rotate(Vec3 v) const;
    Quat slerp(Quat o, float t) const;
};

struct Mat4 {
    float c[4][4]{}; // column-major c[col][row]
    static Mat4 identity();
    static Mat4 fromCols(const float* s);
    static Mat4 fromTrs(Vec3 t, Quat q, Vec3 s);
    static Mat4 fromBasis(Vec3 r, Vec3 f, Vec3 u, Vec3 p);
    Mat4 operator*(const Mat4& rhs) const;
    Vec3 transformPoint(Vec3 p) const;
    Vec3 transformDir(Vec3 d) const;
    Mat4 inverseAffine() const;
};

struct EntityMat {
    Vec3 right{1.f, 0.f, 0.f};
    Vec3 fwd{0.f, 1.f, 0.f};
    Vec3 up{0.f, 0.f, 1.f};
    Vec3 pos{0.f, 0.f, 0.f};
};

#pragma pack(push, 1)
struct GpuVertex {
    float pos[3];
    float norm[3];
    float uv[2];
    float color[4];
    uint8_t joints[4];
    uint8_t weights[4];
};
#pragma pack(pop)
static_assert(sizeof(GpuVertex) == 56, "GpuVertex layout must match HLSL VSIn (56 bytes)");

struct RgbaImage {
    uint32_t width = 1;
    uint32_t height = 1;
    std::vector<uint8_t> rgba;
};

struct DrawPart {
    uint32_t indexStart = 0;
    uint32_t indexCount = 0;
    size_t   texIndex = 0;
    bool     pointFilter = false;
    uint8_t  matClass = MAT_CHARACTER;
};

struct SkinnedJoint {
    std::string name;
    int  parent = -1;
    Vec3 restPos;
    bool hasRestDir = false;
    Vec3 restDir;
    bool hasPair = false;
    int  pairFrom = 0;
    int  pairTo = 0;
    float maxSwingRad = 0.f;
    float aimWeight = 0.f;
    bool isHips = false;
    Mat4 invBind = Mat4::identity();
};

enum class RigKind {
    Rigid = 0,
    Vehicle4Wheel = 1,
    Articulated6 = 2,
    SkinnedGlb = 3,
};

struct Model {
    std::string name;
    RigKind rig = RigKind::Rigid;
    std::vector<GpuVertex> verts;
    std::vector<uint32_t> indices;
    std::vector<DrawPart> parts;
    std::vector<RgbaImage> textures;
    std::vector<SkinnedJoint> joints;
    Vec3 wheelPivots[4]{};
    Vec3 doorPivots[2]{};
    bool hasDoors[2]{};
    float height = 1.8f;
    float shadowRadius = 0.50f;
};

struct LivePose {
    Vec3 entityRight, entityFwd, entityUp, entityPos;
    float feetZ = 0.f;
    float scale = 1.f;
    float speed = 0.f;
    float phase = 0.f;
    bool  inAir = false;
    uint32_t actionMask = 0;
    bool hasBone[kJointCount]{};
    Vec3 boneLocal[kJointCount]{};

    bool dirLocal(int a, int b, Vec3& out) const;
    bool lineYaw(int a, int b, float minSpan, float maxRad, float& outYaw) const;
};

struct VehicleAnim {
    Vec3 right, fwd, up, pos;
    float scale = 1.f;
    float zOffset = 0.f;
    float groundOffset = 0.44f;
    float wheelSpinRad = 0.f;
    float steerRad = 0.f;
    float doorFL = 0.f;
    float doorFR = 0.f;
    float bodyPitch = 0.f;
    float bodyRoll = 0.f;
};

bool loadGlbModel(const std::string& utf8Path, bool isVehicle, Model& outModel, std::string& outErr);
Model buildShadowDiscModel();
Model buildSimpleBoxmanModel(bool steveStyle);

Vec3 evaluateCharacterBones(const Model& m, const LivePose& pose, float dt,
                            std::vector<Quat>& smoothState, Mat4 outMats[kMaxGpuBones]);
void evaluateCharacterSeatedBones(const Model& m, Vec3 vRight, Vec3 vFwd, Vec3 vUp,
                                  Vec3 vOrigin, float vehScale, float steerRad,
                                  Mat4 outMats[kMaxGpuBones]);
Vec3 evaluateVehicleBones(const Model& m, const VehicleAnim& anim, Mat4 outMats[kMaxGpuBones]);

}  // namespace avatar3d_model
