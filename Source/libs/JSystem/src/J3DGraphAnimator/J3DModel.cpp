#include "JSystem/JSystem.h" // IWYU pragma: keep
#include <algorithm>
#include <cmath>
#include <cstring>

#include "JSystem/J3DGraphAnimator/J3DJoint.h"
#include "JSystem/J3DGraphAnimator/J3DMaterialAnm.h"
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphAnimator/J3DShapeTable.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphBase/J3DShapeMtx.h"
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "JSystem/JKernel/JKRHeap.h"

#if defined(DUSK_TARGET_3DS)
// Per-tick model timers on profiled pictures (include/d/d_tick_profile.h).
#include "../../../../platforms/3ds/runtime/gx_profile.hpp"
#define J3D_TICK_PROFILE(var, name)                                                                \
    static const unsigned var##_profile = dusk::native::registerGxNamedProfile(name);              \
    dusk::native::GxTickProfileScope var(var##_profile)
#include "d/d_tick_profile.h"
#else
#define J3D_TICK_PROFILE(var, name)
#endif

#if TARGET_PC
#include "dusk/interp/frame_interpolation.h"
#include "dusk/interp/material.h"
#include "dusk/interp/vertex.h"
#endif

#define J3D_ASSERTMSG(LINE, COND, MSG) JUT_ASSERT_MSG(LINE, (COND) != 0, MSG)
#define J3D_WARN1(LINE, MSG, ARG1) JUT_WARN(LINE, MSG, ARG1)

#if defined(DUSK_TARGET_3DS)
// The second-core worker's overlap hook (null in host builds and until set).
#if defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/native/prefetch.hpp"
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/native/chain_draw.hpp"
#include "../../../../platforms/3ds/native/joint_reuse.hpp"
#include "../../../../platforms/3ds/native/billboard_axis.hpp"
#include "../../../../platforms/3ds/native/queued_normals.hpp"
#endif
#if defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/native/model_profile.hpp"
#include "../../../../platforms/3ds/native/normal_coordinates.hpp"
#endif
#if defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/native/joint_table.hpp"
#include "../../../../platforms/3ds/native/packed_uniforms.hpp"
#include "../../../../platforms/3ds/native/actor_lights.hpp"
#include "../../../../platforms/3ds/native/channel_default.hpp"
#endif
#if defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/runtime/native_queue_sync.hpp"
#else
#include "../../../../platforms/3ds/runtime/gx_worker_sync.hpp"
#endif
#include "d/d_native_logic.h"
#endif

#if defined(DUSK_TARGET_3DS)
void dNativeJoints_Access(J3DModel* model, int joint, bool write);  // m_Do_ext.cpp
void dNativeJoints_BeforeCalc(J3DModel* model);
void dNativeJoints_BeforePartial(J3DModel* model, unsigned long long visit);
void dNativeJoints_BeforeDraw(J3DModel* model);
namespace {
// Census (d_native_logic.h): joint calc time charged to the process that
// runs it, on the timed pictures.
struct NativeCalcTimer {
    unsigned long long start;
    NativeCalcTimer() : start(dNativeLogic::g_timing ? dNativeLogic::hotClock() : 0) {}
    ~NativeCalcTimer() {
        if (start != 0) dNativeLogic::noteCalc(dNativeLogic::hotClock() - start);
    }
};
}  // namespace
#endif


#if defined(DUSK_PICA_GAME_DRAW)
#include "../J3DGraphBase/J3DNativePass.h"
#endif
#if defined(DUSK_PICA_GAME_DRAW)
// logic.txt drawvalues: only a diagnostics build has the switch.
#if defined(DUSK_GAME_DIAGNOSTICS)
#define DUSK_DRAW_VALUES (dNativeLogic::g_drawValues != dNativeLogic::Off)
#else
#define DUSK_DRAW_VALUES true
#endif
// Diagnostic: the source line of the last check that refused a native draw's
// parameters (owner thread only; read by the fatal report).
unsigned g_j3dNativeRefusalLine;
// The scene lights dKy_GlobalLight_set loads (d_kankyo.cpp).
int dKy_nativeGlobalLights(J3DNativeLight* out, int capacity, u32 mask);
// Cold diagnostics of the last refusal (game thread): a value the check saw
// and the first 8 bytes of the model's source hash.
unsigned g_j3dNativeRefusalValue;
unsigned long long g_j3dNativeRefusalSource;
const J3DModelData* g_j3dNativeRefusalModel;
// Lighting left out (same owner as the line above). Reported once.
static unsigned g_j3dNativeAlphaLights;
// GX distance attenuation k0 + k1 d + k2 d^2 (GXInitLightAttnK takes any
// value). All zero: the reference adds nothing (m_Do_ext: attenuation 0).
// Not finite or past 2^20: left out too (such a light is 1/k ~ 0 everywhere
// but within 1/1000 unit of it); the first one is logged with its values.
static bool nativeFalloffUsable(float k0, float k1, float k2) {
    if (DUSK_DRAW_VALUES) {
        // As nearly every light has them, read as bits: each float compare
        // would wait for the VFP. Below the normal numbers the console's FPU
        // sees zeros, which are the tests' below.
        u32 bits[3];
        std::memcpy(&bits[0], &k0, 4);
        std::memcpy(&bits[1], &k1, 4);
        std::memcpy(&bits[2], &k2, 4);
        const u32 largest = std::max(std::max(bits[0] & 0x7fffffffu, bits[1] & 0x7fffffffu), bits[2] & 0x7fffffffu);
        if (largest >= 0x00800000u && largest <= 0x49800000u) return true;  // 2^20
    }
    if (k0 == 0.f && k1 == 0.f && k2 == 0.f) return false;
    const float limit = 1048576.f;
    const bool usable = std::isfinite(k0) && std::isfinite(k1) && std::isfinite(k2) &&
                        std::fabs(k0) <= limit && std::fabs(k1) <= limit && std::fabs(k2) <= limit;
    static bool reported;
    if (!usable && !reported) {
        reported = true;
        OSReport("Native lighting: point light left out, falloff %g %g %g\n", k0, k1, k2);
    }
    return usable;
}
static bool nativeRefuse(unsigned line) { g_j3dNativeRefusalLine = line; return false; }
// The billboard shape-matrix class types copyNativePalette compares with
// (J3DShapeMtx.h getType), spelled as numbers there for the host build.
static_assert('SMBB' == 0x534d4242 && 'SMYB' == 0x534d5942, "J3DShapeMtx billboard type values");
// J3DDeformer writes float arrays only: positions, and normals when the model
// has them as floats. A model of another format keeps its own shape.
dusk::pica::DeformedArrays J3DModel::nativeDeformedArrays() {
    const J3DVertexData* data = mVertexBuffer.getVertexData();
    dusk::pica::DeformedArrays arrays;
    if (data->getVtxPosType() != GX_F32) return arrays;
    arrays.positions = (const f32*)mVertexBuffer.getCurrentVtxPos();
    arrays.positionCount = data->getVtxNum();
    if (data->getVtxNrmType() == GX_F32) {
        arrays.normals = (const f32*)mVertexBuffer.getCurrentVtxNrm();
        arrays.normalCount = data->getNrmNum();
    }
    return arrays;
}
// A model with mDeformData is drawn too: its vertices travel with each shape
// (J3DNativePass::shape), the matrices are the same.
bool J3DModel::copyNativePalette(const dusk::pica::UniformBinding& binding, dusk::pica::Palette& out) {
    out.count = 0;
    if (!mModelData || !mMtxBuffer || mMtxBuffer->mCurrentViewNo >= mMtxBuffer->mMtxNum ||
        // Billboards: calcBBoardMtx has already turned the draw matrices to
        // the camera; ConcatView models compose their rows (and turn a
        // billboard shape's) below instead.
        mModelData->checkFlag(0x100) ||
        (getMtxCalcMode() != 0 && getMtxCalcMode() != J3DMdlFlag_UseDefaultJ3D) ||
        mSkinDeform || mVtxColorCalc || mUnkCalc1 || mUnkCalc2 ||
        checkFlag(J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu)) {
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        // Distinguish unsupported live geometry from an invalid view.
        g_j3dNativeRefusalValue = unsigned(!mModelData) | unsigned(!mMtxBuffer)<<1 |
            unsigned(mMtxBuffer && mMtxBuffer->mCurrentViewNo>=mMtxBuffer->mMtxNum)<<2 |
            unsigned(mModelData && mModelData->checkFlag(0x100))<<3 |
            unsigned(getMtxCalcMode()!=0 && getMtxCalcMode()!=J3DMdlFlag_UseDefaultJ3D)<<4 |
            unsigned(bool(mSkinDeform))<<6 |
            unsigned(bool(mVtxColorCalc))<<7 | unsigned(bool(mUnkCalc1))<<8 |
            unsigned(bool(mUnkCalc2))<<9 | unsigned(bool(checkFlag(J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu)))<<10;
#endif
        return nativeRefuse(__LINE__);
    }
    if (mModelData->checkFlag(0x10)) {
        // ConcatView models have placeholder draw arrays. Compose only the
        // selected joint/envelope rows with this packet's active view.
        if (!binding.mapped || !binding.material || binding.material > mModelData->getMaterialNum() ||
            !binding.paletteCount || binding.paletteCount > dusk::pica::paletteSize || !mShapePacket) return nativeRefuse(__LINE__);
        auto* mat = mModelData->getMaterialNodePointer(binding.material - 1);
        if (!mat || !mat->getShape()) return nativeRefuse(__LINE__);
        const unsigned shape = mat->getShape()->getIndex();
        if (shape >= mModelData->getShapeNum()) return nativeRefuse(__LINE__);
        auto* base = getShapePacket(shape)->getBaseMtxPtr();
        if (!base) return nativeRefuse(__LINE__);
        // A billboard shape (J3DShapeFactory gives a ConcatView model's shape
        // of matrix type 1 a J3DShapeMtxBBoardConcatView, getType 'SMBB'):
        // its load() composes j3dSys's view with the joint (user or
        // envelope matrix, as below), J3DCalcBBoardMtx keeps each column's
        // length on the diagonal and the translation and drops the
        // rotation, and the normal matrix is diag(1/x, 1/y, 1/z) of that
        // diagonal (translation zero). The view it reads is this packet's
        // base when mtxCalcMode is 0 (prepareShapePackets); mode 2 bases
        // the packet on mInternalView instead, and a Y billboard ('SMYB',
        // J3DCalcYBBoardMtx with a scale-flag normal) is not converted.
        bool billboard = false;
        if (mModelData->checkBBoardFlag()) {
            constexpr u32 bboardType = 0x534d4242u, yBBoardType = 0x534d5942u; // 'SMBB', 'SMYB'
            auto* shapeMtx = mat->getShape()->getShapeMtx(0);
            if (!shapeMtx) return nativeRefuse(__LINE__);
            const u32 type = shapeMtx->getType();
            billboard = type == bboardType;
            if (type == yBBoardType || (billboard && getMtxCalcMode() != 0)) {
                g_j3dNativeRefusalValue = type == yBBoardType ? 2u : 1u;
                return nativeRefuse(__LINE__);
            }
        }
        // Normal matrices only where a light needs them and the vertex program
        // does not take them from the positions (UniformBinding::posedNormals).
        const bool lighting = (binding.sceneInputs & dusk::pica::lightingInput) != 0;
        const bool normalRows = billboard || (lighting && !dusk::pica::leavesNormals(binding));
        if (normalRows && binding.paletteCount > dusk::pica::separateNormals) return nativeRefuse(__LINE__);
        // Whether the normals of a draw matrix take the matrix itself, not its
        // inverse transpose: loadNrmMtx's choice for a joint without a scale of
        // its own. It shows where an actor stretches its base matrix (the
        // caravan's broken fence, 1.2 high). An envelope keeps the inverse,
        // which the vertex program takes for the rest of the same skin, and so
        // do joints that blend: they need one scale.
        const auto plainNormals = [&](unsigned id) {
            return !mModelData->getDrawMtxFlag(id - 1) &&
                   mMtxBuffer->getScaleFlagArray()[mModelData->getDrawMtxIndex(id - 1)] == 1;
        };
#if (defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)) || (defined(DUSK_TEST_SHAPE_MATERIAL) && defined(DUSK_TEST_JOINT_REUSE))
        // joint_table.hpp: the slot from the model's rows of this painter
        // call. Mode 2 composes it the ordinary way below as well and
        // compares; an ordinary refusal of a slot the table filled counts.
        // On in every build (763,503 slots verified, none
        // different) and 087 (2.4 to 2.6 ms less work a picture), New 3DS.
        auto& jointRows = dusk::pica::jointTable;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || (defined(DUSK_TEST_SHAPE_MATERIAL) && defined(DUSK_TEST_JOINT_REUSE))
        // The older palette trials own their slots while they run.
        const bool otherTrial = dusk::pica::jointReuse.enabled || dusk::pica::queued_normals::trial.source.active;
#else
        constexpr bool otherTrial = false;
#endif
        struct JointTableGuard {
            dusk::pica::JointTable& table;
            bool armed = false;
            ~JointTableGuard() { if (armed) { ++table.verified; ++table.different; } }
        } tableGuard{jointRows};
        if (billboard) {
            if (jointRows.requested) ++jointRows.billboardSlots;
        } else if (jointRows.active() && !otherTrial) {
            ++jointRows.slots;
            const auto kind = !lighting ? dusk::pica::JointTable::unlit :
                !normalRows ? dusk::pica::JointTable::posed :
                (binding.paletteCount == 1 || binding.independentNormals) ? dusk::pica::JointTable::independent :
                                                                            dusk::pica::JointTable::blended;
            if (auto* group = jointRows.group(this, sNativePaintSerial, *base, mModelData->getDrawMtxNum(),
                                          mMtxBuffer->mpUserAnmMtx, mMtxBuffer->mpWeightEvlpMtx)) {
                const bool filled = jointRows.fill(*group, *base, binding.palette.data(), binding.paletteCount, kind,
                    [&](unsigned id) -> decltype(mMtxBuffer->mpUserAnmMtx) {
                        const auto flag = mModelData->getDrawMtxFlag(id - 1);
                        const unsigned index = mModelData->getDrawMtxIndex(id - 1);
                        auto* matrices = flag ? mMtxBuffer->mpWeightEvlpMtx : mMtxBuffer->mpUserAnmMtx;
                        if (flag > 1 || !matrices ||
                            index >= (flag ? mModelData->getWEvlpMtxNum() : mModelData->getJointNum()))
                            return nullptr;
                        return matrices + index;
                    },
                    plainNormals, [](const auto& a, const auto& b, auto& c) { MTXConcat(a, b, c); },
                    jointRows.mode == 1 ? out : jointRows.scratch);
                if (filled && jointRows.mode == 1) return true;
                tableGuard.armed = filled;
            } else {
                ++jointRows.full;
            }
        }
#endif
        auto local = binding;
        float positions[dusk::pica::paletteSize][3][4];
        float normals[dusk::pica::separateNormals][3][3]{};
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        auto& lane=dusk::pica::queued_normals::trial;
        // Its worker takes inverse transposes only.
        const bool offer=lane.source.active && !billboard && !dusk::pica::jointReuse.enabled &&
                         lighting && normalRows &&
                         (binding.paletteCount==1 || binding.independentNormals) &&
                         std::none_of(binding.palette.data(), binding.palette.data()+binding.paletteCount, [&](unsigned id) {
                             return id && id <= mModelData->getDrawMtxNum() && plainNormals(id);
                         });
#endif
        for (unsigned slot = 0; slot < binding.paletteCount; ++slot) {
            const unsigned id = binding.palette[slot];
            if (!id || id > mModelData->getDrawMtxNum()) return nativeRefuse(__LINE__);
            const auto kind = mModelData->getDrawMtxFlag(id - 1);
            const unsigned index = mModelData->getDrawMtxIndex(id - 1);
            auto* matrices = kind ? mMtxBuffer->mpWeightEvlpMtx : mMtxBuffer->mpUserAnmMtx;
            if (kind > 1 || !matrices || index >= (kind ? mModelData->getWEvlpMtxNum() : mModelData->getJointNum()))
                return nativeRefuse(__LINE__);
            const bool plain = normalRows && (binding.paletteCount == 1 || binding.independentNormals) && plainNormals(id);
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_JOINT_REUSE)
            static_assert(sizeof(*base) == 48 && sizeof(matrices[index]) == 48);
            auto& cache = dusk::pica::jointReuse;
            const bool reuse = cache.enabled && !billboard && normalRows;
            const unsigned mode = ((binding.paletteCount == 1 || binding.independentNormals) ? 2 : 3) + 2 * plain;
            if (reuse && cache.lookup(*base, matrices[index], mode, positions[slot], normals[slot])) {
                local.palette[slot] = slot + 1;
                continue;
            }
#endif
            MTXConcat(*base, matrices[index], positions[slot]);
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
            if(offer && lane.mode==1){
                local.palette[slot]=slot+1;
                continue;
            }
#endif
            if (billboard) {
                J3DCalcBBoardMtx(positions[slot]);
                for (unsigned axis = 0; axis < 3; ++axis) {
                    if (lighting && positions[slot][axis][axis]==0.f) {
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
                        auto& trial=dusk::pica::billboard_axis::trial;
                        if (trial.requested) ++trial.collapsed;
                        const bool useAxis = trial.enabled && binding.axialNormals && binding.paletteCount==1;
                        if (useAxis) ++trial.used;
#else
                        const bool useAxis = binding.axialNormals && binding.paletteCount==1;
#endif
                        if (useAxis) {
                            normals[slot][axis][axis]=1.f;
                            continue;
                        }
                    }
                    // A singular inverse without proof is still refused.
                    const float inverse = lighting ? 1.f / positions[slot][axis][axis] : 1.f;
                    if (!std::isfinite(inverse)) return nativeRefuse(__LINE__);
                    normals[slot][axis][axis] = inverse;
                }
                local.palette[slot] = slot + 1;
                continue;
            }
            if (normalRows) {
                // Inverse transpose of the posed upper 3x3. Preserve the
                // determinant sign for reflected instances.
                const auto& m = positions[slot];
                auto& normal = normals[slot];
                for (unsigned i = 0; i < 3; ++i) {
                    const auto& a = m[(i + 1) % 3];
                    const auto& b = m[(i + 2) % 3];
                    normal[i][0] = plain ? m[i][0] : a[1]*b[2] - a[2]*b[1];
                    normal[i][1] = plain ? m[i][1] : a[2]*b[0] - a[0]*b[2];
                    normal[i][2] = plain ? m[i][2] : a[0]*b[1] - a[1]*b[0];
                }
                const float det = plain ? 1.f : m[0][0]*normal[0][0] + m[0][1]*normal[0][1] + m[0][2]*normal[0][2];
                const bool independent = binding.paletteCount == 1 || binding.independentNormals;
                if (!independent) {
                    // Blended normals need a common scale across their joints.
                    if (!(det < -1.e-12f || det > 1.e-12f)) return nativeRefuse(__LINE__);
                    const float inv = 1.f / det;
                    for (auto& row : normal) for (float& value : row) value *= inv;
                } else {
                    // A determinant threshold cannot bound an anisotropic inverse.
                    // For independently normalized rows a common positive factor
                    // cancels on PICA, including near-flat animated wing poses.
                    float largest = 0.f;
                    for (auto& row : normal) for (float value : row) {
                        const float magnitude = value < 0.f ? -value : value;
                        if (magnitude > largest) largest = magnitude;
                    }
                    if (largest > 0.f) {
                        const float factor = (det < 0.f ? -1.f : 1.f) / largest;
                        for (auto& row : normal) for (float& value : row) value *= factor;
                    }

                }
            }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_JOINT_REUSE)
            if (reuse) cache.remember(*base, matrices[index], mode, positions[slot], normals[slot]);
#endif
            local.palette[slot] = slot + 1;
        }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        if(offer){
            if(dusk::pica::queued_normals::suitable(positions,binding.paletteCount)){
                lane.source.selected=true;
                if(lane.mode==1){
                    dusk::pica::queued_normals::publish(positions,binding.paletteCount,out);
                    return true;
                }
            }else{
                ++lane.source.fallback;
                if(lane.mode==1)for(unsigned i=0;i<binding.paletteCount;++i)
                    dusk::pica::queued_normals::independent(positions[i],normals[i]);
            }
        }
#endif
#if (defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)) || (defined(DUSK_TEST_SHAPE_MATERIAL) && defined(DUSK_TEST_JOINT_REUSE))
        if (tableGuard.armed) {
            tableGuard.armed = false;
            const bool ordinary = dusk::pica::copyGamePalette(local, binding.paletteCount, positions, normalRows ? normals : nullptr, out);
            jointRows.verify(ordinary, out);
            return ordinary;
        }
#endif
        return dusk::pica::copyGamePalette(local, binding.paletteCount, positions, normalRows ? normals : nullptr, out);
    }
#if (defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)) || (defined(DUSK_TEST_SHAPE_MATERIAL) && defined(DUSK_TEST_JOINT_REUSE))
    if (dusk::pica::jointTable.requested) ++dusk::pica::jointTable.arraySlots;
#endif
    if (!mMtxBuffer->mpDrawMtxArr[1] || !mMtxBuffer->mpNrmMtxArr[1] ||
        !getDrawMtxPtr() || !getNrmMtxPtr()) return nativeRefuse(__LINE__);
    return dusk::pica::copyGamePalette(binding, mModelData->getDrawMtxNum(), getDrawMtxPtr(),
                                     binding.paletteCount > dusk::pica::separateNormals ? nullptr : getNrmMtxPtr(), out);
}
namespace {
// J3DNativeAmbientOverride (owner thread).
bool g_ambientOverrideOn;
float g_ambientOverride[3];
// A loose shape's palette: every slot is the one model-view matrix GX had in
// PNMTX0, and its upper 3x3 is the normal matrix (GXLoadNrmMtxImm of the
// same matrix).
bool copyLoosePalette(const J3DNativeLooseShape& loose, const dusk::pica::UniformBinding& binding,
                      dusk::pica::Palette& out) {
    out.count = 0;
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    if (const auto* group = dusk::pica::chain::group) {
        if (binding.paletteCount != 1) return nativeRefuse(__LINE__);
        dusk::pica::chain::copy(out, group);
        return true;
    }
#endif
    if (!binding.paletteCount || binding.paletteCount > dusk::pica::paletteSize) return nativeRefuse(__LINE__);
    auto local = binding;
    float positions[1][3][4];
    float normals[1][3][3];
    for (unsigned r = 0; r < 3; ++r) {
        for (unsigned c = 0; c < 4; ++c) positions[0][r][c] = loose.viewModel[r][c];
        for (unsigned c = 0; c < 3; ++c) normals[0][r][c] = loose.viewModel[r][c];
    }
    local.palette.fill(1);
    return dusk::pica::copyGamePalette(local, 1, positions,
                                     binding.paletteCount > dusk::pica::separateNormals ? nullptr : normals, out);
}
// Texture matrix angles in the units the offline motion tracks use
// (native_water.track_for: (angle & 65535) >> 3).
// A unit coordinate generated from a UV channel (an MTX2x4 texgen from TEX0
// to TEX2) with its texture matrix, as a native affine transform. 0, or the
// line of the check that refused it.
static unsigned nativeTexCoordinate(const J3DNativeMaterial& mat, J3DModelData* data, unsigned index,
                                    dusk::pica::UvTransform& uv) noexcept {
    const auto* coord = index < 8 && index < mat->getTexGenNum() ? mat->getTexCoord(index) : nullptr;
    if (!coord || coord->getTexGenType() != GX_TG_MTX2x4 ||
        coord->getTexGenSrc() < GX_TG_TEX0 || coord->getTexGenSrc() > GX_TG_TEX2) return __LINE__;
    uv = dusk::pica::UvTransform::identity(coord->getTexGenSrc() - GX_TG_TEX0);
    const unsigned selector = coord->getTexGenMtx();
    const unsigned active = coord->getTexMtxReg();
    if (selector == GX_IDENTITY && active == GX_IDENTITY) return 0;
    if (selector != GX_TEXMTX0 + 3u * index) return __LINE__;
    auto* matrix = mat->getTexMtx(index);
    if (!matrix) return __LINE__;
    // J3DTexGenBlockPatched uses an identity first transform when
    // the per-unit affine transform is applied after generation.
    if (data->checkFlag(0x20)) {
        if (active != GX_IDENTITY || (matrix->getTexMtxInfo().mInfo & 0x3f) != 0) return __LINE__;
    } else if (active != selector) return __LINE__;
    const auto& m = matrix->getMtx();
    // The authored input vector is (s, t, 1, 1). Fold both constant
    // columns into the translation of the native affine transform.
    for (unsigned axis = 0; axis < 2; ++axis)
        uv.rows[axis] = {m[axis][0], m[axis][1], m[axis][2] + m[axis][3]};
    return 0;
}
// A J3D texture as the CPU warp sampler reads it (native/vertex_warp.hpp):
// the resident GX texels of every level and the sampler of its header.
static bool nativeWarpImage(const J3DNativeMaterial& mat, J3DModelData* data, unsigned map, dusk::pica::warp::Image& out) noexcept {
    out = dusk::pica::warp::Image{};
    auto* textures = data->getTexture();
    const unsigned number = map < 8 ? mat->getTexNo(map) : 0xffffu;
    if (!textures || number >= textures->getNum()) return false;
    const ResTIMG* h = textures->getResTIMG(u16(number));
    if (!h || s32(h->imageOffset) == 0) return false;
    out.format = h->format;
    out.width = h->width;
    out.height = h->height;
    out.mipCount = h->mipmapCount != 0 ? h->mipmapCount : 1;
    out.wrapS = h->wrapS;
    out.wrapT = h->wrapT;
    out.minFilter = h->minFilter;
    out.magFilter = h->magFilter;
    out.minLod = f32(h->minLOD) / 8.0f;
    out.maxLod = f32(h->maxLOD) / 8.0f;
    out.lodBias = f32(s16(h->LODBias)) / 100.0f;
    std::size_t bytes = 0;
    for (unsigned level = 0; level < out.mipCount && level < 8; ++level)
        bytes += dusk::pica::warp::levelBytes(out.format, std::max(1u, unsigned(out.width) >> level),
                                              std::max(1u, unsigned(out.height) >> level));
    out.texels = {reinterpret_cast<const std::uint8_t*>(h) + s32(h->imageOffset), bytes};
    return dusk::pica::warp::valid(out);
}
// The warp image's coordinate (UnitWarp::source, rows, projective): an
// MTX2x4 texgen from a UV channel (nativeTexCoordinate), or an MTX2x4/3x4
// texgen from the position through a mode 9 (ViewProjmap) matrix without
// post matrices: as for unit 0's projection, texture * effect on the posed
// (view-space) position, J3DDifferedTexMtx having multiplied the model-view in.
static bool nativeWarpCoordinate(const J3DNativeMaterial& mat, J3DModelData* data, unsigned index,
                                 dusk::pica::UnitWarp& warp) noexcept {
    const auto* coord = index < 8 && index < mat->getTexGenNum() ? mat->getTexCoord(index) : nullptr;
    if (!coord) return false;
    if (coord->getTexGenSrc() == GX_TG_POS &&
        (coord->getTexGenType() == GX_TG_MTX2x4 || coord->getTexGenType() == GX_TG_MTX3x4)) {
        auto* matrix = mat->getTexMtx(index);
        if (!matrix || (matrix->getTexMtxInfo().mInfo & 0x3f) != 9 || data->checkFlag(0x20) ||
            coord->getTexGenMtx() != GX_TEXMTX0 + 3u * index || coord->getTexMtxReg() != coord->getTexGenMtx())
            return false;
        J3DTexMtx generator(matrix->getTexMtxInfo());
        generator.calcTexMtx(j3dDefaultMtx);
        const auto& m = generator.getMtx();
        warp.source = dusk::pica::UnitWarp::posedSource;
        warp.projective = coord->getTexGenType() == GX_TG_MTX3x4;
        for (unsigned a = 0; a < 3; ++a) warp.rows[a] = {m[a][0], m[a][1], m[a][2], m[a][3]};
        return true;
    }
    dusk::pica::UvTransform uv;
    if (nativeTexCoordinate(mat, data, index, uv)) return false;
    warp.source = std::uint8_t(uv.source);
    warp.projective = 0;
    for (unsigned a = 0; a < 2; ++a) warp.rows[a] = {uv.rows[a][0], uv.rows[a][1], uv.rows[a][2], 0.f};
    warp.rows[2] = {0.f, 0.f, 1.f, 0.f};
    return true;
}
// What a warp image gives on average (warp::meanOf), kept: some twenty draws of
// a character ask for the same three images in every picture, and working one
// out reads 256 texels. By where the texels are and whose they are: an address
// can hold another model's image after a change of rooms.
static const dusk::pica::warp::Mean& nativeWarpMean(J3DModelData* data, const dusk::pica::warp::Image& image) noexcept {
    struct Kept { const u8* texels; unsigned long long model; dusk::pica::warp::Mean mean; };
    static std::array<Kept, 16> kept{};
    static unsigned next;
    unsigned long long model = 0;
    const auto& sha = data->getNativeSource().sha256;
    for (unsigned b = 0; b < 8; ++b) model = (model << 8) | sha[b];
    for (const auto& one : kept)
        if (one.texels == image.texels.data() && one.model == model) return one.mean;
    auto& one = kept[next++ % kept.size()];
    one = {image.texels.data(), model, dusk::pica::warp::meanOf(image)};
    return one.mean;
}
// The indirect warp of the unit that samples texture coordinate `index`,
// read from the live material as the GX build's vertex route read the
// registers J3D loads from it (runtime/gx_indirect.hpp planVertexIndirect,
// runtime/gx_indirect_gpu.hpp planIndirectConstant and planVertexWarp):
// eight-bit samples, a static matrix, no bump alpha, wrap, LOD or
// previous-coordinate accumulation, a textured stage, a coordinate scale of
// at most 2^8, the warp coordinate an MTX2x4 texgen from a UV channel or a
// view-projected (mode 9) texgen from the position, and the warped unit's
// own coordinate a UV channel or unit 0's shader-generated coordinate. A
// coordinate from the normal on the other two units moves as a whole instead
// (`unit`, 2 + WarpRefusal::whole).
// Every stage that reads the coordinate must agree, as the GX route's
// shared-texture rule asks. 0: no warp; 1: `out` filled; 2 + WarpRefusal.
static unsigned nativeUnitWarp(const J3DNativeMaterial& mat, J3DModelData* data, unsigned index,
                               dusk::pica::UvTransform& unit, bool firstUnit,
                               dusk::pica::UnitWarp& out) noexcept {
    using dusk::pica::WarpRefusal;
    auto refuse = [](WarpRefusal why) { return 2u + unsigned(why); };
    auto* tev = mat->getTevBlock();
    if (!tev) return 0;
    bool found = false, warped = false, conflict = false;
    u32 state = 0;
    unsigned map = 0;
    const unsigned stages = std::min<unsigned>(tev->getTevStageNum(), 16);
    for (unsigned stage = 0; stage < stages; ++stage) {
        const auto* order = tev->getTevOrder(stage);
        if (!order || order->mTexCoord != index || order->getTexMap() >= 8) continue;
        const auto* indirect = tev->getIndTevStage(stage);
        const u32 bits = indirect ? indirect->mInfo & 0x1fffffu : 0u;
        warped |= bits != 0;
        if (!found) { found = true; state = bits; map = order->getTexMap(); }
        else if (bits != state || order->getTexMap() != map) conflict = true;
    }
    if (!warped) return 0;
    if (conflict) return refuse(WarpRefusal::shared);
    auto* block = mat->getIndBlock();
    const unsigned stage = state & 3, matrix = (state >> 9) & 15;
    if ((state & ~0x1e73u) || matrix < 1 || matrix > 3 || !block || stage >= block->getIndTexStageNum())
        return refuse(WarpRefusal::form);
    auto* order = block->getIndTexOrder(stage);
    auto* scale = block->getIndTexCoordScale(stage);
    auto* mtx = block->getIndTexMtx(matrix - 1);
    if (!order || !scale || !mtx || order->mMap >= 8 || scale->getScaleS() > 8 || scale->getScaleT() > 8)
        return refuse(WarpRefusal::form);
    // Unit zero can carry an independent offset to the vertex shader,
    // which computes environment coordinates and projection before adding
    // the offset times Q. The other two units need affine input UVs. One made
    // from the normal has no input at all: a shine that a noise image shifts
    // (the wet skin of the Zoras) keeps the mean of the shift, which costs
    // the draw nothing, and loses its grain. Without it the shine is on
    // another side of the body (I-PICA-64).
    const bool whole = !firstUnit && dusk::pica::UvTransform::fromNormal(unit.source);
    if (!firstUnit && unit.source > 2 && !whole) return refuse(WarpRefusal::source);
    dusk::pica::UnitWarp warp;
    if (!whole && !nativeWarpCoordinate(mat, data, order->mCoord, warp)) return refuse(WarpRefusal::coordinate);
    float rows[2][3];
    for (unsigned r = 0; r < 2; ++r)
        for (unsigned c = 0; c < 3; ++c) rows[r][c] = mtx->field_0x0[r][c];
    if (!dusk::pica::warp::hardwareMatrix(rows, mtx->field_0x18, warp.effect.matrix)) return refuse(WarpRefusal::form);
    warp.effect.sourceScale = {std::ldexp(1.0f, -int(scale->getScaleS())), std::ldexp(1.0f, -int(scale->getScaleT()))};
    warp.effect.bias = (state >> 4) & 7;
    dusk::pica::warp::Image source, destination;
    if (!nativeWarpImage(mat, data, order->mMap, source) || !nativeWarpImage(mat, data, map, destination))
        return refuse(WarpRefusal::image);
    if (whole) {
        // An image that shifts its places by more than a third of a repeat
        // either way has no mean place: the coordinate stays where it is.
        const auto move = dusk::pica::warp::moveOf(warp.effect, nativeWarpMean(data, source), destination.width, destination.height);
        if (!(std::max(move.stray[0], move.stray[1]) <= 0.35f)) return refuse(WarpRefusal::source);
        for (unsigned axis = 0; axis < 2; ++axis) unit.offset[axis] += move.offset[axis];
        return refuse(WarpRefusal::whole);
    }
    warp.setImage(source);
    warp.width = destination.width;
    warp.height = destination.height;
    out = warp;
    return 1;
}
// Whether any stage of the material has an indirect form: without one no unit
// has a warp, and nativeUnitWarp need not walk the stages for each of them.
static bool nativeIndirect(const J3DNativeMaterial& mat) noexcept {
    auto* tev = mat->getTevBlock();
    if (!tev) return false;
    // A block keeps its stages in one array.
    const auto* stage = tev->getIndTevStage(0);
    u32 bits = 0;
    if (stage)
        for (unsigned left = std::min<unsigned>(tev->getTevStageNum(), 16); left; --left) bits |= stage++->mInfo;
    return (bits & 0x1fffffu) != 0;
}
// Channels (bits 0-2 RGB, bit 3 alpha) of TEV register `reg` (0..2, GX
// TEVREG0..2) that a stage of the live material reads as its a, b or c
// input. The TEV keeps only their low eight bits there; d (the adder)
// keeps the whole signed value (Dolphin: tevin & 255 for a/b/c only).
static unsigned nativeRegisterProductReads(const J3DNativeMaterial& mat, unsigned reg) noexcept {
    auto* tev = mat->getTevBlock();
    if (!tev) return 15;
    unsigned mask = 0;
    const unsigned stages = std::min<unsigned>(tev->getTevStageNum(), 16);
    for (unsigned n = 0; n < stages; ++n) {
        const auto* s = tev->getTevStage(n);
        if (!s) return 15;
        const unsigned color[3] = {unsigned(s->mTevColorAB >> 4), unsigned(s->mTevColorAB & 15), unsigned(s->mTevColorCD >> 4)};
        const unsigned alpha[3] = {unsigned(s->mTevAlphaAB >> 5) & 7u, unsigned(s->mTevAlphaAB >> 2) & 7u,
                                   (unsigned(s->mTevAlphaAB & 3) << 1) | (unsigned(s->mTevSwapModeInfo >> 7) & 1u)};
        for (unsigned x : color) mask |= x == GX_CC_C0 + 2 * reg ? 7u : x == GX_CC_A0 + 2 * reg ? 8u : 0u;
        for (unsigned x : alpha) mask |= x == GX_CA_A0 + reg ? 8u : 0u;
    }
    return mask;
}
static bool nativeMotionAngle(int angle, int expected) noexcept {
    return ((unsigned(angle) & 65535u) >> 3) == ((unsigned(expected) & 65535u) >> 3);
}
// The palette's normal rows of a draw with a coordinate from the posed normal
// (UvTransform::normalSource, normal_coordinates.hpp): copyNativePalette's
// carry a free factor per joint, which the lighting's own normalization takes
// out, and an unlit material's or a posed slot's do not exist. False: more
// matrices than have rows (the converter cuts such a shape at eight).
static bool nativeNormalRows(J3DModel* model, const dusk::pica::UniformBinding& binding,
                             dusk::pica::Palette& palette) noexcept {
    using Form = dusk::pica::NormalForm;
    auto* data = model->getModelData();
    // Without a ConcatView shape matrix the rows are the game's own normal
    // matrices already; a billboard's load() gives the coordinate no matrix.
    if (!data->checkFlag(0x10)) return palette.form == Form::rows;
    if (data->checkBBoardFlag()) {
        constexpr u32 bboardType = 0x534d4242u; // 'SMBB'
        auto* shapeMtx = data->getMaterialNodePointer(binding.material - 1)->getShape()->getShapeMtx(0);
        if (!shapeMtx || shapeMtx->getType() == bboardType) return palette.form == Form::rows;
    }
    if (palette.count > dusk::pica::separateNormals) return false;
    if (palette.form != Form::rows) {
        for (unsigned n = 0; n < 3 * palette.count; ++n) {
            palette.normal[n] = {};
            palette.normal[n][n % 3] = 1.f;
        }
        palette.form = Form::rows;
    }
    const u8* unscaled = model->getMtxBuffer()->getScaleFlagArray();
    for (unsigned slot = 0; slot < palette.count; ++slot) {
        // loadNrmMtx looks the flag up by the draw matrix's index, the joint's
        // or, for an envelope, the envelope's: one past the joints has none.
        const unsigned index = data->getDrawMtxIndex(binding.palette[slot] - 1);
        dusk::pica::normal_coordinates::posed(&palette.position[3 * slot],
            unscaled && index < data->getJointNum() && unscaled[index] == 1, &palette.normal[3 * slot]);
    }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
    dusk::pica::queued_normals::trial.source.selected = false; // These rows travel.
#endif
    return true;
}
// The model-view a coordinate from the vertex's own normal goes through
// (UvTransform::ownNormalSource). A skinned packet loads up to ten matrices
// and J3DDifferedTexMtx writes the same texture matrix with each: the last
// one is what every vertex of the packet gets, whichever bone poses it.
static void nativeNormalModelView(J3DModel* model, const dusk::pica::UniformBinding& binding,
                                  const dusk::pica::Palette& palette, float out[3][3]) noexcept {
    for (unsigned r = 0; r < 3; ++r)
        for (unsigned c = 0; c < 3; ++c) out[r][c] = palette.position[r][c];
    if (!model || !model->getModelData()->checkFlag(0x10)) return;
    auto* data = model->getModelData();
    auto* shape = data->getMaterialNodePointer(binding.material - 1)->getShape();
    constexpr u32 skinnedType = 0x534d4d43u; // 'SMMC'
    constexpr unsigned loads = 10, none = 0xffff;
    if (!shape->getShapeMtx(0) || shape->getShapeMtx(0)->getType() != skinnedType) return;
    unsigned held[loads], last = none;
    for (unsigned& id : held) id = none;
    for (unsigned group = 0; group < shape->getMtxGroupNum(); ++group) {
        auto* matrices = shape->getShapeMtx(group);
        for (unsigned i = 0; i < matrices->getUseMtxNum() && i < loads; ++i) {
            const unsigned id = matrices->getUseMtxIndex(i);
            if (id != none) last = held[i] = id; // Else what an earlier packet left there.
        }
        // The slot holds a packet's matrices, or some of a packet of ten.
        bool whole = last != none;
        for (unsigned slot = 0; slot < palette.count && whole; ++slot)
            whole = std::find(held, held + loads, binding.palette[slot] - 1) != held + loads;
        if (!whole) continue;
        for (unsigned slot = 0; slot < palette.count; ++slot) {
            if (binding.palette[slot] - 1 != last) continue;
            for (unsigned r = 0; r < 3; ++r)
                for (unsigned c = 0; c < 3; ++c) out[r][c] = palette.position[3 * slot + r][c];
            return;
        }
        // One of its other matrices: composed here as copyNativePalette does.
        if (last >= data->getDrawMtxNum()) return;
        const bool envelope = data->getDrawMtxFlag(last) != 0;
        const unsigned index = data->getDrawMtxIndex(last);
        auto* base = model->getShapePacket(shape->getIndex())->getBaseMtxPtr();
        if (!base || index >= (envelope ? data->getWEvlpMtxNum() : data->getJointNum())) return;
        float composed[3][4];
        MTXConcat(*base, envelope ? model->getWeightAnmMtx(index) : model->getMtxBuffer()->getUserAnmMtx(index), composed);
        for (unsigned r = 0; r < 3; ++r)
            for (unsigned c = 0; c < 3; ++c) out[r][c] = composed[r][c];
        return;
    }
}
// Whether a coordinate of the record comes from the posed normal.
static bool nativeReadsPosedNormal(const dusk::pica::DrawUniforms& next) noexcept {
    if (next.projective.enabled && next.projective.source == dusk::pica::PositionSource::normal) return true;
    for (const auto& uv : next.uvTransforms)
        if (uv.source == dusk::pica::UvTransform::normalSource) return true;
    return false;
}
bool nativeGameParameters(const void* instance, const dusk::pica::UniformBinding& binding,
                          dusk::pica::DrawUniforms& out, void* user) noexcept {
    g_j3dNativeRefusalLine = 0;
    // user: a loose material shape (instance is then its model data), else none.
    const auto* loose = static_cast<const J3DNativeLooseShape*>(user);
    // The model entered: an instance batch poses others of its data for it.
    const auto* entered = loose ? nullptr : static_cast<const J3DModel*>(instance);
    if (dusk::pica::posedInstance) instance = dusk::pica::posedInstance;
    auto* model = loose ? nullptr : const_cast<J3DModel*>(static_cast<const J3DModel*>(instance));
    g_j3dNativeRefusalSource = 0;
    g_j3dNativeRefusalModel = loose ? loose->data : model ? model->getModelData() : nullptr;
    if ((!model && !loose) || !binding.mapped) return nativeRefuse(__LINE__);
    // GameDraw hands over a default-initialized record (game_draw.cpp) and
    // rejects the whole shape when this returns false: fill it in place
    // instead of building and copying a 1.4 KB temporary.
    dusk::pica::DrawUniforms& next = out;
    {
    DUSK_PAINT_SPAN(paletteSpan, palette);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if (!loose && dusk::pica::chain::packets && model->getModelData() &&
        model->getModelData()->getNativeSource().sha256 == dusk::pica::chain::key) {
        next.palette = *dusk::pica::chain::packets;
    } else
#endif
    if (loose ? !copyLoosePalette(*loose, binding, next.palette) : !model->copyNativePalette(binding, next.palette))
        return false;
    }
    DUSK_PAINT_LAPS(laps);
    if (dusk::pica::matricesOnly) {
        // The slot before drew the same material a moment ago and `next` still
        // holds it (GameDraw::prepareQueued).
        if (model && nativeReadsPosedNormal(next) && !nativeNormalRows(model, binding, next.palette))
            return nativeRefuse(__LINE__);
        return true;
    }
    if (!dusk::pica::game::applyCamera(next)) return nativeRefuse(__LINE__);
    {
        auto* data = loose ? loose->data : model->getModelData();
        if (!data || !binding.material || binding.material > data->getMaterialNum()) return nativeRefuse(__LINE__);
        auto* material = loose && loose->material ? loose->material : data->getMaterialNodePointer(binding.material - 1);
        if (!material) return nativeRefuse(__LINE__);
        // The values are those of this model's own entry (J3DNativeValues.h).
        const J3DNativeMaterial mat(material, model);
        // The faces drawn are the file's (the bank's). The sky and the placed scenery ask for both sides on the live
        // material, but their lists are made at the load and J3DMaterial::diff leaves the culling as it was.
        if (binding.motionCode==6) {
            auto* transform=mat->getTexMtx(1);
            if (!transform || mat->getTexGenNum()!=2) return nativeRefuse(__LINE__);
            const auto& anim=transform->getTexMtxInfo().mSRT;
            if (anim.mScaleX!=1.f || anim.mScaleY!=1.f || anim.mTranslationX!=0.f ||
                !(anim.mTranslationY>=0.f && anim.mTranslationY<=5.f)) return nativeRefuse(__LINE__);
            next.motionWidth=64;
            next.motionPhase=anim.mTranslationY*.2f;
        } else if (binding.motionCode==4 || binding.motionCode==5) {
            auto* mask=mat->getTexMtx(1);
            if (!mask || mat->getTexGenNum()<2) return nativeRefuse(__LINE__);
            const auto& anim=mask->getTexMtxInfo().mSRT;
            // The bank's track holds the warp at the authored scale (8, or 7
            // for F_SP104's spring); any other live scale would not match it.
            const float scale=binding.warpScale7?7.f:8.f;
            if (!nativeMotionAngle(anim.mRotation, binding.motionCode==4?32766:-10924) ||
                anim.mScaleX!=scale || anim.mScaleY!=scale ||
                !(anim.mTranslationX>=0.f && anim.mTranslationX<=8.f) ||
                anim.mTranslationX!=anim.mTranslationY) return nativeRefuse(__LINE__);
            next.motionWidth=32;
            next.motionPhase=anim.mTranslationX-float(unsigned(anim.mTranslationX));
        } else if (binding.motionCode) {
            if (!binding.vertexColor || mat->getTexGenNum() < 3) return nativeRefuse(__LINE__);
            // The static bank carries samples of the moving mask. The game
            // controls its phase even when the animation pauses or changes speed.
            auto* a = mat->getTexMtx(0);
            auto* b = mat->getTexMtx(2);
            if (!a || !b) return nativeRefuse(__LINE__);
            const auto& base = a->getTexMtxInfo().mSRT;
            const auto& motion = b->getTexMtxInfo().mSRT;
            // Codes 1 (width 128) and 7 (width 256) turn by 32766, 2 and 3 by
            // -10924. The baked track uses the angle at 2^13 steps, so the
            // authored 32767 initial value matches 32766 too.
            const int rotation = (binding.motionCode == 1 || binding.motionCode == 7) ? 32766 : -10924;
            if (!nativeMotionAngle(motion.mRotation, rotation) || motion.mScaleX != 1.f || motion.mScaleY != 1.f ||
                motion.mTranslationX != motion.mTranslationY ||
                !(motion.mTranslationX >= 0.f && motion.mTranslationX <= 1.f)) return nativeRefuse(__LINE__);
            if (binding.motionCode != 3 && (!nativeMotionAngle(base.mRotation, rotation) || base.mScaleX != 1.f ||
                base.mScaleY != 1.f || base.mTranslationX != motion.mTranslationX ||
                base.mTranslationY != motion.mTranslationY)) return nativeRefuse(__LINE__);
            next.motionWidth = binding.motionCode == 1 ? 128u : 256u;
            next.motionPhase = motion.mTranslationX;
        }
        if (binding.vertexColor) {
            // Authored vertex color is already in the resident mesh. Animation
            // may change either channel, so verify both before submission.
            if (!mat->getColorBlock() || !mat->getColorBlock()->getColorChanNum()) return nativeRefuse(__LINE__);
            for (unsigned i = 0; i < 2; ++i) {
                const auto* channel = mat->getColorChan(i);
                if (!channel || channel->getEnable() || channel->getMatSrc() != 1) return nativeRefuse(__LINE__);
            }
        }
        DUSK_PAINT_LAP(laps, setup);
        if (binding.sceneInputs & dusk::pica::lightingInput) {
            auto* block = mat->getColorBlock();
            if (!block || !block->getColorChanNum()) return nativeRefuse(__LINE__);
            const auto* rgb = mat->getColorChan(0);
            const auto* alpha = mat->getColorChan(1);
            if (!rgb || !alpha) return nativeRefuse(__LINE__);
#if defined(__3DS__)
            auto& fogTable=dusk::pica::actorFog;
            const auto* scenery=fogTable.watchLights && !loose ?
                fogTable.lookup(J3DModel::sNativePaintSerial,model,data,binding.material-1):nullptr;
#endif
            constexpr float unorm = 1.f / 255;
            // GX ALPHA0 lit (the disc's 360 such materials, 21 models: register
            // material and ambient, clamp diffuse, spot attenuation, the colour's
            // own light mask but one whose colour is unlit): the vertex program
            // takes the light alpha with the colour's diffuse and attenuation
            // terms (renderer.cpp, rows 54+.w and 68.w). Other functions, and a
            // loose shape (its caller hands over no ambient or light alpha),
            // are left out and logged once.
            const bool alphaLit = alpha->getEnable() != 0;
            if (alphaLit && (loose || alpha->getAmbSrc() != 0 || alpha->getDiffuseFn() != 2 || alpha->getAttnFn() != 1)) {
                g_j3dNativeRefusalValue = (loose ? 0x1000u : 0u) | (unsigned(alpha->getAmbSrc()) << 8) |
                                          (unsigned(alpha->getDiffuseFn()) << 4) | unsigned(alpha->getAttnFn());
                if (!g_j3dNativeAlphaLights++)
                    OSReport("Native lighting: a lit alpha channel left out (value 0x%x: loose<<12, ambient source<<8, diffuse<<4, attenuation)\n",
                             g_j3dNativeRefusalValue);
                return nativeRefuse(__LINE__);
            }
            if (!rgb->getMatSrc() || !alpha->getMatSrc()) {
                next.channelMask = (!rgb->getMatSrc() ? 1u : 0u) | (!alpha->getMatSrc() ? 2u : 0u);
                if (loose) {
                    // GXSetChanMatColor(GX_COLOR0A0, g_whiteColor) after the shared list.
                    next.channelColor = 0xffffffffu;
                } else {
                    const auto* color = mat->getMatColor();
                    if (!color) return nativeRefuse(__LINE__);
                    next.channelColor = unsigned(color->r) | (unsigned(color->g) << 8) |
                                        (unsigned(color->b) << 16) | (unsigned(color->a) << 24);
                }
            }
            if ((binding.parameterColors & 128) && alpha->getMatSrc()) return nativeRefuse(__LINE__);
            const bool rgbLit = rgb->getEnable() != 0;
#if defined(__3DS__)
            auto& channels=dusk::pica::vertexDefault;
            if(channels.requested && !loose && rgbLit && !rgb->getAmbSrc() &&
               rgb->getMatSrc() && !alpha->getMatSrc() && mat->getShape() &&
               channels.missing(mat->getShape()->getVtxDesc(),GX_VA_CLR0,GX_VA_NULL)){
                channels.apply(next);
            }
#endif
            next.lit = rgbLit || alphaLit;
            if (next.lit) {
                const auto* ambient = mat->getAmbColor();
                if (!ambient) return nativeRefuse(__LINE__);
                if (rgbLit) {
                    if (rgb->getDiffuseFn() != 2 || rgb->getAttnFn() != 1) return nativeRefuse(__LINE__);
                    if (rgb->getAmbSrc() != 0) {
                        // The lava pillar uses its vertex RGB for *both*
                        // GX inputs, with alpha still from the register.
                        if (!rgb->getMatSrc() || loose) return nativeRefuse(__LINE__);
                        next.channelMask |= 8u;
                    }
                    next.ambient = {ambient->r*unorm, ambient->g*unorm, ambient->b*unorm};
#if defined(__3DS__)
                    if(scenery && !rgb->getAmbSrc())
                        dusk::pica::actorLights<J3DLightInfo>.applyAmbient(fogTable,*scenery,
                                                                        binding.material-1,next.ambient);
#endif
                    if (loose) next.ambient = {loose->ambient[0], loose->ambient[1], loose->ambient[2]};
                    else if (g_ambientOverrideOn)
                        next.ambient = {g_ambientOverride[0], g_ambientOverride[1], g_ambientOverride[2]};
                } else {
                    // Colour unlit: min(1, 1 + lights) = 1 keeps its source
                    // colour exactly (its lights below add no colour).
                    next.ambient = {1.f, 1.f, 1.f};
                }
                if (alphaLit) {
                    // GFSetChanAmbColor(GX_COLOR0) of the mirror sets the colour
                    // ambient only: the alpha ambient stays the material's.
                    next.alphaLit = true;
                    next.alphaAmbient = ambient->a;
                }
            }
            if (loose) {
                // The scene lights GX held (dKy_GlobalLight_set: eight at
                // most), view space, through the channel's light mask.
                for (int i = 0; next.lit && i < loose->lightCount && next.pointCount < next.points.size(); ++i) {
                    const J3DNativeLight& l = loose->lights[i];
                    if (!(rgb->getLightMask() & l.mask)) continue;
                    // No distance coefficient: the reference light adds nothing
                    // (m_Do_ext: attenuation 0 when the falloff is 0).
                    if (!nativeFalloffUsable(l.distance[0], l.distance[1], l.distance[2])) continue;
                    auto& point = next.points[next.pointCount++];
                    point.color = {l.color[0], l.color[1], l.color[2]};
                    point.position = {l.position[0], l.position[1], l.position[2]};
                    point.falloff = {l.distance[0], l.distance[1], l.distance[2]};
                    point.direction = {l.direction[0], l.direction[1], l.direction[2]};
                    point.angle = {l.angle[0], l.angle[1], l.angle[2]};
                }
            } else {
            // Read once, when a slot first needs them (below).
            J3DNativeLight held[8];
            int heldCount = -1;
            // GX's eight slots, one record each (DrawUniforms::points).
            const unsigned rgbLights = rgbLit ? rgb->getLightMask() : 0u;
            const unsigned alphaLights = alphaLit ? alpha->getLightMask() : 0u;
            for (unsigned left = rgbLights | alphaLights; left; left &= left - 1) {
                // Each light under the colour's mask adds colour, under the
                // alpha's mask alpha (the same diffuse and attenuation terms).
                const unsigned i = unsigned(__builtin_ctz(left));
                const bool inRgb = (rgbLights >> i & 1u) != 0;
                const bool inAlpha = (alphaLights >> i & 1u) != 0;
                auto* light = mat->getLight(i);
                if (!light) {
                    // No light object in this slot (setLightTevColorType is an
                    // empty stub: d_a_mirror, d_a_swhit0): J3DColorBlockLightOn
                    // loads nothing and GX lights the channel with the light
                    // the registers still hold. The scene lights
                    // (dKy_GlobalLight_set, as for loose shapes) stand in for
                    // them; the slot's own colour only (GX light alpha unused).
                    const J3DNativeLight* l = nullptr;
                    if (DUSK_DRAW_VALUES) {
                        if (dKy_nativeGlobalLights(held, 1, 1u << i)) l = held;
                    } else {
                        if (heldCount < 0) heldCount = dKy_nativeGlobalLights(held, 8, 0xffu);
                        for (int k = 0; k < heldCount; ++k) if (held[k].mask == (1u << i)) l = &held[k];
                    }
                    if (!l || !inRgb || !nativeFalloffUsable(l->distance[0], l->distance[1], l->distance[2])) continue;
                    auto& point = next.points[next.pointCount++];
                    point.color = {l->color[0], l->color[1], l->color[2]};
                    point.alpha = 0.f;
                    point.position = {l->position[0], l->position[1], l->position[2]};
                    point.falloff = {l->distance[0], l->distance[1], l->distance[2]};
                    point.direction = {l->direction[0], l->direction[1], l->direction[2]};
                    point.angle = {l->angle[0], l->angle[1], l->angle[2]};
                    continue;
                }
#if defined(__3DS__)
                const auto& info = scenery ?
                    dusk::pica::actorLights<J3DLightInfo>.choose(fogTable,*scenery,binding.material-1,i,
                                                               *light) : *light;
#else
                const auto& info = *light;
#endif
                const auto& col = info.mColor;
                if (!((inRgb && (col.r || col.g || col.b)) || (inAlpha && col.a))) continue;
                if (!nativeFalloffUsable(info.mDistAtten.x, info.mDistAtten.y, info.mDistAtten.z)) continue;
                auto& point = next.points[next.pointCount++];
                point.color = inRgb ? std::array<float, 3>{col.r*unorm,col.g*unorm,col.b*unorm} : std::array<float, 3>{};
                point.alpha = inAlpha ? col.a*unorm : 0.f;
                point.position = {info.mLightPosition.x,info.mLightPosition.y,info.mLightPosition.z};
                point.falloff = {info.mDistAtten.x,info.mDistAtten.y,info.mDistAtten.z};
                point.direction = {info.mLightDirection.x,info.mLightDirection.y,info.mLightDirection.z};
                point.angle = {info.mCosAtten.x,info.mCosAtten.y,info.mCosAtten.z};
            }
            }
        }
        DUSK_PAINT_LAP(laps, lights);
        if ((binding.sceneInputs & dusk::pica::fogInput) && loose) {
            // dKy_GxFog_tevstr_set after the shared list (the caller's fog).
            auto& linear = next.linearFog;
            const float canvas = linear.canvasWidth, viewport = linear.viewportWidth;
            linear = loose->fog;
            linear.canvasWidth = canvas;
            linear.viewportWidth = viewport;
        } else if (binding.sceneInputs & dusk::pica::fogInput) {
            const auto* fog = mat->getFog();
            if (!fog || fog->mAdjEnable > 1) return nativeRefuse(__LINE__);
            auto& linear = next.linearFog;
            using Curve = dusk::pica::FogCurve;
            switch (fog->mType) {
            case 0: case 2: break;
            case 4: linear.curve = Curve::exponential; break;
            case 5: linear.curve = Curve::squared; break;
            case 6: linear.curve = Curve::reverseExponential; break;
            case 7: linear.curve = Curve::reverseSquared; break;
            default: return nativeRefuse(__LINE__);
            }
            linear.supplied = true;
            linear.enabled = fog->mType != 0;
            if (linear.enabled && fog->mAdjEnable) {
                linear.radial = true;
                linear.center = float(fog->mCenter);
                for (unsigned i=0; i<10; ++i) {
                    const unsigned radius = fog->mFogAdjTable.r[i];
                    if (!radius || radius > 4095) return nativeRefuse(__LINE__);
                    linear.radius[i] = float(radius) / 64.f;
                }
            }
            linear.start = fog->mStartZ;
            linear.end = fog->mEndZ;
            if (linear.enabled && linear.end == linear.start) {
                // GXSetFog with end == start sets A = C = 0: every pixel keeps
                // a zero fog factor, so this is exactly fog off (the menus).
                linear.enabled = false;
                linear.radial = false;
            } else if (linear.enabled && !(linear.end - linear.start >= .01f)) {
                static bool reported;
                if (!reported) {
                    reported = true;
                    OSReport("Native fog range refused: type=%u start=%f end=%f\n",
                             unsigned(fog->mType), fog->mStartZ, fog->mEndZ);
                }
                return nativeRefuse(__LINE__);
            }
            linear.color = unsigned(fog->mColor.r) | (unsigned(fog->mColor.g) << 8) |
                           (unsigned(fog->mColor.b) << 16) | 0xff000000u;
#if defined(__3DS__)
            if(linear.enabled && dusk::pica::actorFog.requested)
                dusk::pica::actorFog.resolve(J3DModel::sNativePaintSerial,model,data,binding.material-1,
                    fog->mType,linear.start,linear.end,linear.color,
                    [](const char* fmt,auto...args){OSReport(fmt,args...);});
#endif
        }
        DUSK_PAINT_LAP(laps, fog);
        // Binding IDs are assigned offline. Registers the program reads in
        // signed form keep their raw values; every other vector is RGBA8.
        for (unsigned i = 0; binding.parameterSigned && i < 3; ++i) {
            if (!(binding.parameterSigned & (1u << i))) continue;
            const auto* color = mat->getTevColor(i);
            if (!color) return nativeRefuse(__LINE__);
            const int raw[4] = {color->r, color->g, color->b, color->a};
            for (unsigned c = 0; c < 4; ++c) {
                if (raw[c] < -1024 || raw[c] > 1023) return nativeRefuse(__LINE__);
                next.material.registers[i * 4 + c] = std::int16_t(raw[c]);
            }
        }
        // A live register the offline program reads as RGBA8 may hold a value
        // outside 0..255 (dKy writes, signed S10 registers). The TEV reads its
        // a/b/c inputs as the low eight bits (Dolphin: tevin & 255); the
        // native program takes those bits rather than leaving the whole shape
        // out (logged once per material with the raw value). A channel the
        // material reads only as d keeps its sign in GX. Above 255 the
        // nearest byte gives the same clamped sum. Below zero the byte is 0
        // and `registers` carries the value: the stages that add it subtract
        // its magnitude (native/signed_sum.hpp: Midna's skin in demo21 at
        // -63, Link's wet clothes at -1..-13).
        const unsigned materialId = unsigned(binding.material);
        auto pack = [materialId, mat, data, &next](auto* color, std::uint32_t& target, unsigned reg = 3) {
            if (!color) return nativeRefuse(__LINE__);
            // All four in a byte, as nearly always: `target` packs them in the
            // order they have in memory.
            if constexpr (sizeof(*color) == 4) {
                if (DUSK_DRAW_VALUES) {
                    std::memcpy(&target, color, 4);
                    return true;
                }
            } else if constexpr (sizeof(*color) == 8) {
                std::uint32_t half[2];
                std::memcpy(half, color, 8);
                if (DUSK_DRAW_VALUES && !((half[0] | half[1]) & 0xff00ff00u)) {
                    target = ((half[0] | half[0] >> 8) & 0xffffu) | (half[1] | half[1] >> 8) << 16;
                    return true;
                }
            }
            const int raw[4] = {int(color->r), int(color->g), int(color->b), int(color->a)};
            unsigned v[4], below = 0;
            bool outside = false;
            unsigned products = 15;
            for (unsigned c = 0; c < 4; ++c) {
                int x = raw[c] & 255;
                if (x != raw[c]) {
                    if (!outside && reg < 3) products = nativeRegisterProductReads(mat, reg);
                    if (!(products & (1u << c))) {
                        x = raw[c] < 0 ? 0 : 255;
                        if (raw[c] < 0) below |= 1u << c;
                    }
                    outside = true;
                }
                v[c] = unsigned(x);
            }
            if (below) {
                for (unsigned c = 0; c < 4; ++c)
                    next.material.registers[reg * 4 + c] =
                        std::int16_t(below & (1u << c) ? std::max(raw[c], -1024) : int(v[c]));
                next.material.belowZero = std::uint8_t(next.material.belowZero | (1u << reg));
            }
            if (outside) {
                static unsigned reported[32];
                static unsigned count;
                const auto& key = data->getNativeSource().sha256;
                const unsigned model = (unsigned(key[0]) << 24) | (unsigned(key[1]) << 16) | (unsigned(key[2]) << 8) | key[3];
                const unsigned name = model ^ (materialId * 0x01000193u) ^ (reg << 30);
                bool seen = false;
                for (unsigned n = 0; n < count && n < 32; ++n) seen |= reported[n] == name;
                if (!seen && count < 32) {
                    reported[count++] = name;
                    OSReport("Native register outside a byte: model %08x material %u register %u value %d %d %d %d (low bits %x, sign kept %x)\n",
                             model, materialId, reg, raw[0], raw[1], raw[2], raw[3], products, below);
                }
            }
            target = v[0] | (v[1] << 8) | (v[2] << 16) | (v[3] << 24);
            return true;
        };
        for (unsigned left = binding.parameterColors & ~binding.parameterSigned & 127u; left; left &= left - 1) {
            const unsigned i = unsigned(__builtin_ctz(left));
            auto& value = next.material.colors[i];
            if (!(i < 3 ? pack(mat->getTevColor(i), value, i) : pack(mat->getTevKColor(i - 3), value))) return nativeRefuse(__LINE__);
        }
        if (binding.parameterColors & 128) {
            const auto* color = mat->getMatColor();
            if (!color || !(binding.sceneInputs & dusk::pica::lightingInput)) return nativeRefuse(__LINE__);
            next.material.colors[7] = (loose ? 255u : unsigned(color->a)) << 24;
        }
        next.material.suppliedMask = binding.parameterColors;
        // The image a pattern (BTP) shows, where the bank has others than the
        // one at rest: the model's own number, not the shared material's.
        if (binding.pattern) {
            const unsigned shown = loose ? loose->pattern : entered->getMatPacket(binding.material - 1)->mNativePattern;
            if (shown && shown != binding.pattern) next.material.pattern = std::uint8_t(std::min(shown, 255u));
        }
        for (unsigned unit = 0; unit < 3; ++unit) {
            if (!binding.coordinates[unit]) continue;
            const unsigned index = binding.coordinates[unit] - 1;
            if (index >= 8 || index >= mat->getTexGenNum()) return nativeRefuse(__LINE__);
            const auto* coord = mat->getTexCoord(index);
            // The water's ViewProjmap also carries the game's live light
            // projection (including the horizontal bias of MA02).
            if (coord && unit == 0 && coord->getTexGenType() == 0 && coord->getTexGenSrc() == 0) {
                auto* matrix = mat->getTexMtx(index);
                // Mode 8 (Projmap) and mode 9
                // (ViewProjmap): calc() leaves texture * effect * (view *)
                // model in the matrix, applied to the object position.
                const unsigned mode = matrix ? (matrix->getTexMtxInfo().mInfo & 0x3f) : 0u;
                if (!matrix || !(mode == 8 || mode == 9) ||
                    coord->getTexGenMtx() != GX_TEXMTX0 + 3u * index) {
                    static unsigned reported;
                    if (reported++ < 4)
                        OSReport("Native projective refused: material %u unit %u coord %u mode %d mtx %u reg %u post %d\n",
                                 unsigned(binding.material), unit, index,
                                 matrix ? int(matrix->getTexMtxInfo().mInfo & 0x3f) : -1,
                                 unsigned(coord->getTexGenMtx()), unsigned(coord->getTexMtxReg()),
                                 int(data->checkFlag(0x20)));
                    return nativeRefuse(__LINE__);
                }
                const bool post = data->checkFlag(0x20);
                if (coord->getTexMtxReg() != (post ? 0u : unsigned(coord->getTexGenMtx()))) return nativeRefuse(__LINE__);
                if (mode == 9 && !post) {
                    // texture * effect applied to the view-space position
                    // (J3DDifferedTexMtx multiplies the shape's model-view in).
                    J3DTexMtx generator(matrix->getTexMtxInfo());
                    generator.calcTexMtx(j3dDefaultMtx);
                    auto& proj = next.projective;
                    proj.enabled = true;
                    proj.source = dusk::pica::PositionSource::posed;
                    const auto& m = generator.getMtx();
                    for (unsigned a = 0; a < 3; ++a)
                        proj.rows[a] = {m[a][0],m[a][1],m[a][2],m[a][3]};
                    continue;
                }
                // A pre-transform includes the model matrix. A post-transform
                // applies to the posed position. For mode 8 this includes
                // inverse view, for ViewProjmap (9) J3D used identity.
                auto& proj = next.projective;
                proj.enabled = true;
                proj.source = post ? dusk::pica::PositionSource::posed : dusk::pica::PositionSource::object;
                // The matrix of a shared list was made without a model: the
                // marks of the Bulblin gate stay on its wood, wherever in the
                // world it stands. The entry has left the model's in this one.
                J3DTexMtx shared(matrix->getTexMtxInfo());
                const bool own = post || !entered || J3DNativeOwnTexMtx(entered);
                if (!own) shared.calcTexMtx(j3dDefaultMtx);
                const auto& m = own ? matrix->getMtx() : shared.getMtx();
                for (unsigned a = 0; a < 3; ++a)
                    proj.rows[a] = {m[a][0],m[a][1],m[a][2],m[a][3]};
                continue;
            }
            if (coord && unit == 0 && coord->getTexGenType() == GX_TG_MTX3x4 && coord->getTexGenSrc() == GX_TG_NRM) {
                // A projected sphere map from the normal (the item bottles):
                // the matrix the environment-map branch below uses, all three
                // rows, applied to the vertex's own normal (w = 1); the PICA
                // divides by the third row as GX does for an MTX3x4 coordinate.
                auto* matrix = mat->getTexMtx(index);
                const unsigned mode = matrix ? (matrix->getTexMtxInfo().mInfo & 0x3f) : 0u;
                if (!matrix || (mode != 1 && mode != 6 && mode != 7) || data->checkFlag(0x20) ||
                    coord->getTexGenMtx() != GX_TEXMTX0 + 3u * index) return nativeRefuse(__LINE__);
                J3DTexMtx generator(matrix->getTexMtxInfo());
                generator.calcTexMtx(j3dDefaultMtx);
                const auto& m = generator.getMtx();
                auto& proj = next.projective;
                proj.enabled = true;
                proj.source = dusk::pica::PositionSource::ownNormal;
                float modelView[3][3];
                nativeNormalModelView(model, binding, next.palette, modelView);
                dusk::pica::normal_coordinates::own(m, modelView, 3, proj.rows);
                for (unsigned a = 0; a < 3; ++a) proj.rows[a][3] = m[a][3];
                dusk::pica::slotSpecific = true;
                continue;
            }
            if (coord && coord->getTexGenType() == GX_TG_SRTG && coord->getTexGenSrc() == GX_TG_COLOR0) {
                // (S,T) = (R,G) of color channel 0 after lighting (a lighting
                // ramp); GX applies no matrix to an SRTG coordinate.
                auto& uv = next.uvTransforms[unit];
                uv.source = dusk::pica::UvTransform::colorSource;
                uv.rows = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}}};
                uv.offset = {};
                continue;
            }
            if (coord && coord->getTexGenType() == GX_TG_MTX2x4 && coord->getTexGenSrc() == GX_TG_NRM) {
                // Environment map from the normal. J3D multiplies the matrix
                // calc() gives for an identity model-view by the shape's
                // model-view (J3DDifferedTexMtx::loadExecute) and GX applies
                // the product to the vertex's own normal, neither normalized
                // (normal_coordinates.hpp).
                // The coordinate names the matrix slot it reads: J3DTexGenBlock*::load
                // puts mTexMtx[k] into TEXMTX k, and only when coordinate k
                // itself is not an identity texgen (else the slot is stale).
                const unsigned envSelector = coord->getTexGenMtx();
                if (data->checkFlag(0x20)) {
                    // Post-matrix mode (J3DSysFlag_PostTexMtx, BMDE/BMDV models).
                    // The first stage reads the coordinate's texMtxReg:
                    // J3DTexGenBlockPatched::calcPostTexMtx gives the
                    // environment modes 1, 5, 6, 7, 10 and 11 TEXMTX0 (30),
                    // which J3DShapeMtx*::loadNrmMtx fills with the view normal
                    // matrix (texture-matrix load type 0x2000, translation 0).
                    // A 2x4 first stage leaves (x, y, 1) of the view normal:
                    // its z is replaced by 1 before the post matrix
                    // (gx_vertex_transform.cpp, Dolphin's dual-texture path).
                    // loadTexCoordGens then selects the post matrix: identity
                    // (61) for an identity selector, else mTexMtx[i] (i * 3),
                    // the matrix calcPostTexMtx left in it at entry, which the
                    // material's display list loads (modes 5, 10 and 11 fold
                    // the inverse view rotation in; 1, 6 and 7 equal
                    // calcTexMtx(identity)). So s = P00 x + P01 y + P02 + P03:
                    // the third column takes the constant 1, not the normal's z.
                    // Another texMtxReg (identity: the object normal; 0: a
                    // position projection) is not converted.
                    if (coord->getTexMtxReg() != GX_TEXMTX0) return nativeRefuse(__LINE__);
                    auto& uv = next.uvTransforms[unit];
                    uv.source = dusk::pica::UvTransform::normalSource;
                    if (envSelector == GX_IDENTITY) {
                        uv.rows = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}}};
                        uv.offset = {0.f, 0.f};
                        continue;
                    }
                    auto* matrix = mat->getTexMtx(index);
                    const unsigned mode = matrix ? (matrix->getTexMtxInfo().mInfo & 0x3f) : 0u;
                    if (!matrix || !(mode == 1 || mode == 5 || mode == 6 || mode == 7 || mode == 10 || mode == 11)) {
                        g_j3dNativeRefusalValue = (matrix ? mode : 255u) | (index << 16);
                        return nativeRefuse(__LINE__);
                    }
                    const auto& m = matrix->getMtx();
                    for (unsigned axis = 0; axis < 2; ++axis) {
                        uv.rows[axis] = {m[axis][0], m[axis][1], 0.f};
                        uv.offset[axis] = m[axis][2] + m[axis][3];
                    }
                    continue;
                }
                if (envSelector < GX_TEXMTX0 || (envSelector - GX_TEXMTX0) % 3u || (envSelector - GX_TEXMTX0) / 3u >= 8u)
                    return nativeRefuse(__LINE__);
                const unsigned envSlot = (envSelector - GX_TEXMTX0) / 3u;
                auto* loader = mat->getTexCoord(envSlot);
                if (envSlot != index && (!loader || loader->getTexGenMtx() == GX_IDENTITY)) return nativeRefuse(__LINE__);
                auto* matrix = mat->getTexMtx(envSlot);
                const unsigned mode = matrix ? (matrix->getTexMtxInfo().mInfo & 0x3f) : 0u;
                if (!matrix || (mode != 1 && mode != 6 && mode != 7) || data->checkFlag(0x20)) {
                    const auto& sha = data->getNativeSource().sha256;
                    unsigned long long head = 0;
                    for (unsigned b = 0; b < 8; ++b) head = (head << 8) | sha[b];
                    g_j3dNativeRefusalValue = (matrix ? mode : 255u) | (data->checkFlag(0x20) ? 0x100u : 0u) | (envSlot << 12) | (index << 16);
                    g_j3dNativeRefusalSource = head;
                    return nativeRefuse(__LINE__);
                }
                J3DTexMtx generator(matrix->getTexMtxInfo());
                generator.calcTexMtx(j3dDefaultMtx);
                const auto& m = generator.getMtx();
                auto& uv = next.uvTransforms[unit];
                uv.source = dusk::pica::UvTransform::ownNormalSource;
                float modelView[3][3];
                nativeNormalModelView(model, binding, next.palette, modelView);
                dusk::pica::normal_coordinates::own(m, modelView, 2, uv.rows);
                for (unsigned axis = 0; axis < 2; ++axis) uv.offset[axis] = m[axis][3];
                dusk::pica::slotSpecific = true;
                continue;
            }
            if (!coord || coord->getTexGenType() != GX_TG_MTX2x4 ||
                coord->getTexGenSrc() < GX_TG_TEX0 || coord->getTexGenSrc() > GX_TG_TEX2) return nativeRefuse(__LINE__);
            auto& uv = next.uvTransforms[unit];
            if (binding.phaseAtlas && unit==0 && binding.coordinates[1]==3) {
                auto* scroll=mat->getTexMtx(1);
                if (!scroll || index!=1) return nativeRefuse(__LINE__);
                const auto& srt=scroll->getTexMtxInfo().mSRT;
                if (!(srt.mTranslationY>=-3.f && srt.mTranslationY<=1.f) ||
                    srt.mScaleX!=1.5f || srt.mScaleY!=1.f || srt.mRotation!=0) return nativeRefuse(__LINE__);
                const unsigned page=unsigned((srt.mTranslationY+3.f)*16.f+.5f)&15;
                uv.source=1;
                uv.rows[0]={1.f,0.f,0.f};
                uv.rows[1]={0.f,62.f/1024,(float(page)*64.f+1.f)/1024};
                continue;
            }
            if (binding.phaseAtlas && unit==0) {
                uv.source = coord->getTexGenSrc() - GX_TG_TEX0;
                if (unit != 0 || index != 1 || uv.source != 0) return nativeRefuse(__LINE__);
                auto* animated = mat->getTexMtx(index);
                if (!animated) return nativeRefuse(__LINE__);
                const auto& srt = animated->getTexMtxInfo().mSRT;
                // Only the scrolling axis varies in this baked animation.
                // Test the full domain before converting a float to an index.
                const float phase = srt.mTranslationY;
                if (!(phase >= 0.f && phase <= 1.f) || srt.mTranslationX != 0.f ||
                    srt.mRotation != 0 || srt.mScaleX != .1f || srt.mScaleY != 3.f) return nativeRefuse(__LINE__);
                const unsigned cell = unsigned(phase * 64.f + .5f) & 63;
                uv.rows[0] = {1.f/16, 0.f, (float(cell & 7) + .25f) / 8.f};
                uv.rows[1] = {0.f, 1.f/16, (float(cell >> 3) + .25f) / 8.f};
                continue;
            }
            if (const unsigned line = nativeTexCoordinate(mat, data, index, uv)) return nativeRefuse(line);
        }
        if (model && nativeReadsPosedNormal(next) && !nativeNormalRows(model, binding, next.palette))
            return nativeRefuse(__LINE__);
        DUSK_PAINT_LAP(laps, tail);
        // Indirect warps, per vertex as the GX build drew them. A warp that
        // cannot be served leaves its unit unwarped and is counted. The
        // converter's own recipes (water motion, cursor, sun atlas, castle
        // barrier) already stand for their material's indirect stages.
        const bool warped = !binding.motionCode && !binding.phaseAtlas && !dusk::pica::bakedIndirect(binding) &&
                            (!DUSK_DRAW_VALUES || nativeIndirect(mat));
        for (unsigned unit = 0; unit < 3 && warped; ++unit) {
            if (!binding.coordinates[unit]) continue;
            dusk::pica::UnitWarp warp;
            const unsigned why = nativeUnitWarp(mat, data, binding.coordinates[unit] - 1u, next.uvTransforms[unit],
                                                unit == 0,
                                                warp);
            if (why == 1 && next.warpCount < next.warps.size()) {
                warp.unit = std::uint8_t(unit);
                next.warps[next.warpCount++] = warp;
            } else if (why == 1) next.warpRefusals |= std::uint16_t(1u << unsigned(dusk::pica::WarpRefusal::excess));
            else if (why > 1) next.warpRefusals |= std::uint16_t(1u << (why - 2));
        }
    }
    DUSK_PAINT_LAP(laps, warp);
    return true;
}
}
#if defined(__3DS__)
#include "J3DNativePlain.h"
#endif
bool J3DModel::drawNativeShape(unsigned shape) {
    const dusk::pica::SourceIdentity empty;
    return dusk::pica::game::drawSourceShape(this, shape,
        mModelData ? mModelData->getNativeSource() : empty,
        nativeGameParameters, nullptr, dusk::pica::poseInput | dusk::pica::orderingInput |
        dusk::pica::texgenInput | dusk::pica::colorInput | dusk::pica::lightingInput | dusk::pica::fogInput);
}
namespace {
constexpr unsigned looseInputs = dusk::pica::poseInput | dusk::pica::orderingInput | dusk::pica::texgenInput |
                                 dusk::pica::colorInput | dusk::pica::lightingInput | dusk::pica::fogInput;
}
// A loose shape whose model data has no native asset (or whose binding
// fails) is left out and counted like a refused shape (J3DNativePass), not fatal.
bool J3DNativeDrawLoose(J3DNativeLooseShape& loose, unsigned shape) {
    if (!loose.data) return nativeRefuse(__LINE__);
    if (dusk::pica::game::drawSourceShape(loose.data, shape, loose.data->getNativeSource(), nativeGameParameters,
                                          &loose, looseInputs)) return true;
    if (!g_j3dNativeRefusalLine) g_j3dNativeRefusalLine = __LINE__;
    return false;
}
dusk::pica::game::Queued J3DNativeQueueLoose(J3DNativeLooseShape& loose, unsigned shape) {
    if (!loose.data) { nativeRefuse(__LINE__); return dusk::pica::game::Queued::failed; }
    const auto queued = dusk::pica::game::queueSourceShape(loose.data, shape, loose.data->getNativeSource(),
                                                           nativeGameParameters, &loose, looseInputs);
    if (queued == dusk::pica::game::Queued::failed && !g_j3dNativeRefusalLine) g_j3dNativeRefusalLine = __LINE__;
    return queued;
}
namespace {
J3DNativeLooseShape g_looseShape{};
J3DNativePass* g_loosePass;
// The run of loose and single-packet draws (J3DNativeLooseFinish ends it).
J3DNativePass& loosePass() {
    static J3DNativePass pass;
    g_loosePass = &pass;
    return pass;
}
}
J3DNativeLooseShape& J3DNativeLoose() { return g_looseShape; }
void J3DNativeLooseDraw(unsigned shape) {
    loosePass().loose(g_looseShape, shape);
}
void J3DNativeShapePacketDraw(const J3DShapePacket& packet) {
    loosePass().shape(packet);
}
// An actor's blend and Z mode reach the GX with the model's differed list
// (J3DPEBlockFull::diff), and only in a model made for it: a cutscene actor
// without an animation of its own keeps what its file says
// (daDemo00_c::createHeap). A model without a shared list (loaderBasicBmd: BMDV,
// BMDE) sends its whole material at every entry: Deku Toad's spit. The alpha
// compare is in no differed list. The bank bakes the pixel operations, so the
// shape's packet carries these. All of the game's test the depth with GX_LEQUAL.
void J3DModel::setNativePixels(J3DMaterial* material) {
    if (checkFlag(J3DMdlFlag_DifferedDLBuffer | J3DMdlFlag_UseSharedDL) && !(mDiffFlag & J3DDiffFlag_Blend)) return;
    using dusk::pica::PixelBlend;
    const J3DBlend& blend = *material->getBlend();
    PixelBlend kind = PixelBlend::replace;
    if (blend.getBlendMode() != GX_BM_NONE) kind = blend.getDstFactor() == GX_BL_ONE ? PixelBlend::add : PixelBlend::over;
    getShapePacket(material->getShape()->getIndex())
        ->setNativePixels(dusk::pica::writtenPixels(kind, material->getZMode()->getUpdateEnable() != 0));
}
// Whether every fragment of the shape has alpha 1 in this picture.
static bool nativeShapeSolid(J3DModel* model, const J3DShapePacket& packet) {
    // A ghost whose actor adds it to the picture (Death Sword) hides nothing.
    if (const u32 written = packet.getNativePixels();
        written != dusk::pica::ownPixels && dusk::pica::writtenBlend(written) == dusk::pica::PixelBlend::add) return false;
    // Nothing thins it out: the distance fade, a room's fade, or a face
    // program that chooses its own picture.
    if (model->mNativeFadePhase == dNativeLod::drawPhase && model->mNativeFade < 255) return false;
    if (packet.mRoomDetail != J3DShapePacket::distantBackdrop && packet.mRoomOpacity < 255) return false;
    auto* data = model->getModelData();
    auto* shared = packet.getShape()->getMaterial();
    if (!data || !shared || packet.checkFlag(J3DShpFlag_Hidden) || J3DNativeInstancesOf(model) ||
        dusk::pica::face::patterns(data->getNativeSource().sha256)) return false;
    const unsigned alpha = dusk::pica::game::solidAlpha(model, packet.getShape()->getIndex());
    if (alpha == dusk::pica::opaqueAlpha) return true;
    // Stage::constantBindings: component c of TEV colour 0-2 or K colour 0-3.
    if (!alpha || alpha > 28) return false;
    const J3DNativeMaterial material(shared, model);
    const unsigned vector = (alpha - 1) / 4, c = (alpha - 1) % 4;
    if (vector < 3) {
        const auto* color = material->getTevColor(vector);
        if (!color) return false;
        const int raw[4] = {color->r, color->g, color->b, color->a};
        return raw[c] == 255;
    }
    const auto* color = material->getTevKColor(vector - 3);
    if (!color) return false;
    const int raw[4] = {color->r, color->g, color->b, color->a};
    return raw[c] == 255;
}
bool J3DNativeDepthWithColour(const J3DShapePacket& packet) {
    auto& bodies = dusk::pica::solidShapes;
    auto* model = packet.getModel();
    if (!bodies.enabled || !model || !packet.getShape() || packet.getShape()->getIndex() >= bodies.shapes) return false;
    auto* body = bodies.find(model, J3DModel::sNativePaintSerial);
    if (!body) return false;
    ++bodies.asked;
    const unsigned long long bit = 1ull << packet.getShape()->getIndex();
    if ((body->coloured & bit) || !nativeShapeSolid(model, packet)) return false;
    body->solid |= bit;
    ++bodies.merged;
    return true;
}
void J3DNativeAmbientOverride(const f32* rgb) {
    g_ambientOverrideOn = rgb != nullptr;
    if (rgb) {
        for (int i = 0; i < 3; i++) g_ambientOverride[i] = rgb[i];
    }
}
void J3DNativeLooseFinish() {
    if (g_loosePass) g_loosePass->reset();
}
// Where copyNativePalette takes a slot's matrices from, for the test that
// leaves out what is not in view (game::ShapePose). False: no such test.
static bool nativePoseOpen(const void* instance, const dusk::pica::UniformBinding& slot,
                           const float (*&base)[4]) noexcept {
    auto* model = const_cast<J3DModel*>(static_cast<const J3DModel*>(instance));
    auto* data = model->getModelData();
    auto* matrices = model->getMtxBuffer();
    if (!data || !matrices || matrices->mCurrentViewNo >= matrices->mMtxNum) return false;
    base = nullptr;
    if (!data->checkFlag(0x10)) return matrices->mpDrawMtxArr[1] != nullptr && model->getDrawMtxPtr() != nullptr;
    if (!slot.material || slot.material > data->getMaterialNum()) return false;
    auto* material = data->getMaterialNodePointer(slot.material - 1);
    auto* shape = material ? material->getShape() : nullptr;
    if (!shape || shape->getIndex() >= data->getShapeNum()) return false;
    if (data->checkBBoardFlag()) {
        // Turned to the camera after the matrices are composed ('SMBB', 'SMYB').
        auto* shapeMtx = shape->getShapeMtx(0);
        if (!shapeMtx || shapeMtx->getType() == 0x534d4242u || shapeMtx->getType() == 0x534d5942u) return false;
    }
    auto* view = model->getShapePacket(shape->getIndex())->getBaseMtxPtr();
    if (!view) return false;
    base = *view;
    return true;
}
static const float (*nativePoseMatrix(const void* instance, unsigned id) noexcept)[4] {
    auto* model = const_cast<J3DModel*>(static_cast<const J3DModel*>(instance));
    auto* data = model->getModelData();
    if (!id || id > data->getDrawMtxNum()) return nullptr;
    if (!data->checkFlag(0x10)) return model->getDrawMtxPtr()[id - 1];
    const auto flag = data->getDrawMtxFlag(id - 1);
    const unsigned index = data->getDrawMtxIndex(id - 1);
    auto* matrices = flag ? model->getMtxBuffer()->mpWeightEvlpMtx : model->getMtxBuffer()->mpUserAnmMtx;
    if (flag > 1 || !matrices || index >= (flag ? data->getWEvlpMtxNum() : data->getJointNum())) return nullptr;
    return matrices[index];
}
dusk::pica::game::Queued J3DModel::queueNativeShape(unsigned shape, std::span<const void* const> others) {
    static constexpr dusk::pica::SourceIdentity empty;
#if defined(__3DS__)
    static constexpr dusk::pica::game::ShapePose pose{nativePoseOpen, nativePoseMatrix, nativePlainRecord};
#else
    static constexpr dusk::pica::game::ShapePose pose{nativePoseOpen, nativePoseMatrix};
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    // A run of chain links poses four models at once.
    const bool posed = !dusk::pica::chain::packets;
#else
    constexpr bool posed = true;
#endif
    return dusk::pica::game::queueSourceShape(this, shape,
        mModelData ? mModelData->getNativeSource() : empty,
        nativeGameParameters, nullptr, dusk::pica::poseInput | dusk::pica::orderingInput |
        dusk::pica::texgenInput | dusk::pica::colorInput | dusk::pica::lightingInput | dusk::pica::fogInput,
        others, posed ? &pose : nullptr);
}
#endif

void J3DModel::initialize() {
    mModelData = NULL;
    mFlags = 0;
    mDiffFlag = 0;
    mCalcCallBack = NULL;
    mUserArea = 0;
#if defined(DUSK_TARGET_3DS)
    mNativeShadowSlot = 0;
    mNativeEnvelopePending = 0;
    mNativeOwner = 0;
    mNativeShadowUnitPixels = 0.0f;
    mNativeFadePhase = 0;
    mNativeFade = 255;
    mNativeFarSheen = false;
    mNativeJointState = 0;
    mNativeJointIndex = 0;
    mNativeCalcSerial = 0;
    mNativeDiffOwners = 0;
#endif

    mBaseScale.x = 1.0f;
    mBaseScale.y = 1.0f;
    mBaseScale.z = 1.0f;

    MTXIdentity(mBaseTransformMtx);
    MTXIdentity(mInternalView);
    IF_DUSK(MTXIdentity(mPresentationBase));

    mMtxBuffer = NULL;
    mMatPacket = NULL;
    mShapePacket = NULL;
    mDeformData = NULL;
    mSkinDeform = NULL;
    mVtxColorCalc = NULL;
    mUnkCalc1 = NULL;
    mUnkCalc2 = NULL;
}

s32 J3DModel::entryModelData(J3DModelData* pModelData, u32 mdlFlags, u32 mtxNum) {
    J3D_ASSERTMSG(83, pModelData != NULL, "Error : null pointer.");
    J3D_ASSERTMSG(84, mtxNum != 0, "Error : non-zero argument is specified 0.");
    int ret = kJ3DError_Success;

    mModelData = pModelData;
    mMtxBuffer = JKR_NEW J3DMtxBuffer();

    if (mMtxBuffer == NULL) {
        return kJ3DError_Alloc;
    }

    ret = mMtxBuffer->create(pModelData, mtxNum);
    if (ret != kJ3DError_Success) {
        return ret;
    }

    ret = createShapePacket(pModelData);
    if (ret != kJ3DError_Success) {
        return ret;
    }

    ret = createMatPacket(pModelData, mdlFlags);
    if (ret != kJ3DError_Success) {
        return ret;
    }

    mVertexBuffer.setVertexData(&pModelData->getVertexData());
    prepareShapePackets();

    if (mdlFlags & J3DMdlFlag_Unk1) {
        onFlag(J3DMdlFlag_Unk1);
    }
    if (mdlFlags & J3DMdlFlag_UseDefaultJ3D) {
        onFlag(J3DMdlFlag_UseDefaultJ3D);
    }
    if (mdlFlags & J3DMdlFlag_EnableLOD) {
        onFlag(J3DMdlFlag_EnableLOD);
    }
    if (mdlFlags & J3DMdlFlag_UseSharedDL) {
        onFlag(J3DMdlFlag_UseSharedDL);
    }
    if (mdlFlags & J3DMdlFlag_UseSingleDL) {
        onFlag(J3DMdlFlag_UseSingleDL);
    }
    if (mdlFlags & J3DMdlFlag_DifferedDLBuffer) {
        onFlag(J3DMdlFlag_DifferedDLBuffer);
    }
    if (mdlFlags & J3DMdlFlag_SkinPosCpu) {
        J3D_WARN1(149, "%s", "Don't forget to call J3DModel::setSkinDeform\n if you set J3DMdlFlag_SkinPosCpu.");
        onFlag(J3DMdlFlag_SkinPosCpu);
    }
    if (mdlFlags & J3DMdlFlag_SkinNrmCpu) {
        J3D_WARN1(154, "%s", "Don't forget to call J3DModel::setSkinDeform\n if you set J3DMdlFlag_SkinNrmCpu.");
        onFlag(J3DMdlFlag_SkinNrmCpu);
    }

#if defined(DUSK_PICA_GAME_DRAW)
    pModelData->countNativeModel();
#endif
#if defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)
    dusk::pica::prefetch::hint(pModelData->getNativeSource());
#endif
    return kJ3DError_Success;
}

#if TARGET_PC
void J3DModel::calc_presentation_base_mtx() {
    Mtx identity;
    MTXIdentity(identity);
    J3DCalcViewBaseMtx(identity, mBaseScale, mBaseTransformMtx, mPresentationBase);
    dusk::interp::record_final_mtx(mPresentationBase);
    prepare_presentation_view();
}

void J3DModel::prepare_presentation_view() {
    Mtx replacement;
    MtxP presentationBase = mPresentationBase;
    if (dusk::interp::lookup_replacement(mPresentationBase, replacement)) {
        presentationBase = replacement;
    }
    MTXConcat(j3dSys.getViewMtx(), presentationBase, mInternalView);
}

#if defined(DUSK_TARGET_3DS)
MtxP J3DModel::getAnmMtx(int jointNo) {
    if (mNativeJointState != 0) {
        dNativeJoints_Access(this, jointNo, false);
    }
    return mMtxBuffer->getAnmMtx(jointNo);
}
#endif

void J3DModel::setAnmMtx(int jointNo, Mtx m) {
#if defined(DUSK_TARGET_3DS)
    if (mNativeJointState != 0) {
        dNativeJoints_Access(this, jointNo, true);
    }
#endif
    mMtxBuffer->setAnmMtx(jointNo, m);
    dusk::interp::record_final_mtx(mMtxBuffer->getAnmMtx(jointNo));
}

void J3DModel::forgetMtx() {
    dusk::interp::vertex::reset(&mVertexBuffer);
    dusk::interp::forget_mtx(mPresentationBase);
    for (u16 i = 0; i < mModelData->getJointNum(); ++i) {
        dusk::interp::forget_mtx(getAnmMtx(i));
    }
    for (u16 i = 0; i < mModelData->getWEvlpMtxNum(); ++i) {
        dusk::interp::forget_mtx(getWeightAnmMtx(i));
    }
}
#endif

s32 J3DModel::createShapePacket(J3DModelData* pModelData) {
    J3D_ASSERTMSG(173, pModelData != NULL, "Error : null pointer.");

    if (pModelData->getShapeNum() != 0) {
        mShapePacket = JKR_NEW_ARRAY(J3DShapePacket, pModelData->getShapeNum());

        if (mShapePacket == NULL) {
            return kJ3DError_Alloc;
        }

        for (int i = 0; i < pModelData->getShapeNum(); i++) {
            mShapePacket[i].setShape(pModelData->getShapeNodePointer(i));
            mShapePacket[i].setModel(this);
        }
    }

    return kJ3DError_Success;
}

s32 J3DModel::createMatPacket(J3DModelData* pModelData, u32 mdlFlags) {
    J3D_ASSERTMSG(207, pModelData != NULL, "Error : null pointer.");
    s32 ret = 0;
#if defined(DUSK_TARGET_3DS)
    // New material packets: the kept diff looks at their shape packets again.
    mNativeDiffOwners = 0;
#endif

    if (pModelData->getMaterialNum() != 0) {
        mMatPacket = JKR_NEW_ARRAY(J3DMatPacket, pModelData->getMaterialNum());

        if (mMatPacket == NULL) {
            return kJ3DError_Alloc;
        }
    }
    
    u16 matNum = pModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        J3DMaterial* materialNode = pModelData->getMaterialNodePointer(i);
        J3DMatPacket* matPacket = mMatPacket + i;
        J3DShapePacket* shapePacket = mShapePacket + materialNode->getShape()->getIndex();

        matPacket->setMaterial(materialNode);
        matPacket->setInitShapePacket(shapePacket);
        matPacket->addShapePacket(shapePacket);
        matPacket->setTexture(pModelData->getTexture());
        matPacket->setMaterialID(materialNode->mMaterialID);

        if (pModelData->getModelDataType() == 1) {
            matPacket->lock();
        }

        if (mdlFlags & J3DMdlFlag_DifferedDLBuffer) {
            J3DDisplayListObj* dlobj = materialNode->getSharedDisplayListObj();
            J3D_ASSERTMSG(253, dlobj != NULL, "Error : User need to call J3DModelData::newSharedDisplayList()  before using DifferedDLBuffer.");
            matPacket->setDisplayListObj(dlobj);
        } else {
            if (pModelData->getModelDataType() == 1) {
                if (mdlFlags & J3DMdlFlag_UseSingleDL) {
                    J3DDisplayListObj* dlobj = materialNode->getSharedDisplayListObj();
                    matPacket->setDisplayListObj(dlobj);
                } else {
                    J3DDisplayListObj* dlobj = materialNode->getSharedDisplayListObj();
                    ret = dlobj->single_To_Double();
                    if (ret != kJ3DError_Success)
                        return ret;

                    matPacket->setDisplayListObj(dlobj);
                }
            } else if (mdlFlags & J3DMdlFlag_UseSharedDL) {
                if (mdlFlags & J3DMdlFlag_UseSingleDL) {
                    ret = materialNode->newSingleSharedDisplayList(materialNode->countDLSize());
                    if (ret != kJ3DError_Success)
                        return ret;

                    J3DDisplayListObj* dlobj = materialNode->getSharedDisplayListObj();
                    matPacket->setDisplayListObj(dlobj);
                } else {
                    ret = materialNode->newSharedDisplayList(materialNode->countDLSize());
                    if (ret != kJ3DError_Success)
                        return ret;

                    J3DDisplayListObj* dlobj = materialNode->getSharedDisplayListObj();
                    ret = dlobj->single_To_Double();
                    if (ret != kJ3DError_Success)
                        return ret;

                    matPacket->setDisplayListObj(dlobj);
                }
            } else {
                if (mdlFlags & J3DMdlFlag_UseSingleDL) {
                    ret = matPacket->newSingleDisplayList(materialNode->countDLSize());
                    if (ret != kJ3DError_Success)
                        return ret;
                } else {
                    ret = matPacket->newDisplayList(materialNode->countDLSize());
                    if (ret != kJ3DError_Success)
                        return ret;
                }
            }
        }
    }

    return kJ3DError_Success;
}

s32 J3DModel::newDifferedDisplayList(u32 diffFlags) {
    mDiffFlag = diffFlags;

    u16 shapeNum = getModelData()->getShapeNum();
    for (u16 i = 0; i < shapeNum; i++) {
        s32 ret = getShapePacket(i)->newDifferedDisplayList(diffFlags);
        if (ret != kJ3DError_Success)
            return ret;
    }

    return kJ3DError_Success;
}

void J3DModel::ptrToIndex() {
    j3dSys.setModel(this);
    j3dSys.setTexture(mModelData->getTexture());

#if !defined(DUSK_PICA_GAME_DRAW)
    u16 matNum = mModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        J3DMatPacket* matPacket = getMatPacket(i);

        GDLObj dlobj;
#if defined(DUSK_TARGET_3DS)
        matPacket->getDisplayListObj()->mNativeMaterialRevision = 0;
#endif
        GDInitGDLObj(&dlobj, matPacket->getDisplayList(0), matPacket->getDisplayListSize());
        GDSetCurrent(&dlobj);

        mModelData->getMaterialNodePointer(i)->getTevBlock()->ptrToIndex();

        GDSetCurrent(NULL);
    }
#endif
}

void J3DModel::lock() {
    int matNum = mModelData->getMaterialNum();
    for (int i = 0; i < matNum; i++) {
        mMatPacket[i].lock();
    }
}

void J3DModel::unlock() {
    int matNum = mModelData->getMaterialNum();
    for (int i = 0; i < matNum; i++) {
        mMatPacket[i].unlock();
    }
}

void J3DModel::makeDL() {
    j3dSys.setModel(this);
    j3dSys.setTexture(mModelData->getTexture());

    u16 matNum = mModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        j3dSys.setMatPacket(&mMatPacket[i]);
        mModelData->getMaterialNodePointer(i)->makeDisplayList();
    }
}

void J3DModel::calcMaterial() {
    J3D_TICK_PROFILE(tick_profile, "j3d.calcMaterial");
#if defined(DUSK_TARGET_3DS)
    // logic.txt jointmask: a partial calc pending makes the whole calc first.
    if (mNativeJointState != 0) {
        dNativeJoints_BeforeDraw(this);
    }
#endif
    j3dSys.setModel(this);

    if (checkFlag(J3DMdlFlag_SkinPosCpu)) {
        j3dSys.onFlag(4);
    } else {
        j3dSys.offFlag(4);
    }

    if (checkFlag(J3DMdlFlag_SkinNrmCpu)) {
        j3dSys.onFlag(8);
    } else {
        j3dSys.offFlag(8);
    }

    mModelData->syncJ3DSysFlags();
    j3dSys.setTexture(mModelData->getTexture());

    u16 matNum = mModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        j3dSys.setMatPacket(&mMatPacket[i]);

        J3DMaterial* material = mModelData->getMaterialNodePointer(i);
        if (material->getMaterialAnm() != NULL) {
            material->getMaterialAnm()->calc(material);
        }

        MtxP jointMtx = getAnmMtx(material->getJoint()->getJntNo());
#if TARGET_PC
        Mtx presentedJoint;
        if (dusk::interp::is_presentation_active() &&
            dusk::interp::lookup_replacement(jointMtx, presentedJoint))
        {
            jointMtx = presentedJoint;
        }
#endif
        material->calc(jointMtx);
    }
}

void J3DModel::calcDiffTexMtx() {
#if defined(DUSK_TARGET_3DS)
    // logic.txt jointmask: a partial calc pending makes the whole calc first.
    if (mNativeJointState != 0) {
        dNativeJoints_BeforeDraw(this);
    }
#endif
    j3dSys.setModel(this);

    u16 matNum =  mModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        j3dSys.setMatPacket(&mMatPacket[i]);
        J3DMaterial* materialNode = mModelData->getMaterialNodePointer(i);
        materialNode->calcDiffTexMtx(getAnmMtx(materialNode->getJoint()->getJntNo()));
    }

    u16 shapeNum = getModelData()->getShapeNum();
    for (u16 i = 0; i < shapeNum; i++) {
        J3DShapePacket* shapePacket = getShapePacket(i);
        J3DTexGenBlock* texGenBlock = mModelData->getShapeNodePointer(i)->getMaterial()->getTexGenBlock();

        for (u16 j = 0; (int)j < 8; j++) {
            J3DTexMtx* texMtxNode = texGenBlock->getTexMtx(j);
            J3DTexMtxObj* texMtxObj = shapePacket->getTexMtxObj();
            if (texMtxNode != NULL && texMtxObj != NULL) {
                texMtxObj->setMtx(j, texMtxNode->getMtx());
            }
        }
    }
}

#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
// J3DMaterial.cpp: the native Link's kept diff (J3DNativeLinkDiff.h). Enter
// is true for a model the player actor draws with link-native.txt `diff`,
// outside a reference picture, whose material packets each have a first
// shape packet of their own; its materials then keep the parts of their
// lists whose values are those the parts were written from.
bool J3DNativeLinkDiffEnter(J3DModel* model);
void J3DNativeLinkDiffLeave();
#endif

void J3DModel::diff() {
#if !defined(DUSK_PICA_GAME_DRAW)
    J3D_TICK_PROFILE(tick_profile, "j3d.diff");
#if defined(DUSK_TARGET_3DS)
    const bool linkDiff = J3DNativeLinkDiffEnter(this);
#endif
    u16 matNum = mModelData->getMaterialNum();
    for (u16 i = 0; i < matNum; i++) {
        j3dSys.setMatPacket(&mMatPacket[i]);
        mModelData->getMaterialNodePointer(i)->diff(mDiffFlag);
    }
#if defined(DUSK_TARGET_3DS)
    if (linkDiff)
        J3DNativeLinkDiffLeave();
#endif
#else
    // A native draw reads the live material; of these lists it needs only
    // the texture, where they have one.
    if (getDiffFlag_TexNoNum(mDiffFlag) != 0) {
        const u16 matNum = mModelData->getMaterialNum();
        for (u16 i = 0; i < matNum; i++) {
            mModelData->getMaterialNodePointer(i)->takeNativePattern(mMatPacket[i]);
        }
    }
#endif
}

s32 J3DModel::setDeformData(J3DDeformData* p_deformData, u32 param_1) {
    mDeformData = p_deformData;

    if (p_deformData == NULL) {
        return kJ3DError_Success;
    }

    s32 ret = mVertexBuffer.copyLocalVtxArray(param_1);
    if (ret) {
        return ret;
    }

    if (param_1 & 4) {
        p_deformData->offAllFlag(1);
    }

    return kJ3DError_Success;
}

s32 J3DModel::setSkinDeform(J3DSkinDeform* p_skinDeform, u32 flags) {
    mSkinDeform = p_skinDeform;

    if (p_skinDeform == NULL) {
        offFlag(J3DMdlFlag_SkinPosCpu);
        offFlag(J3DMdlFlag_SkinNrmCpu);
        return 5;
    }

    mSkinDeform->initMtxIndexArray(mModelData);

    if (mModelData->checkFlag(0x100)) {
        mSkinDeform->changeFastSkinDL(mModelData);
        flags &= ~2;
        flags &= ~4;
        mSkinDeform->transformVtxPosNrm(mModelData);
        mSkinDeform->initSkinInfo(mModelData);
    }

    s32 ret = kJ3DError_Success;
    if ((~flags & 2)) {
        ret = mVertexBuffer.allocTransformedVtxPosArray();
        if (ret != kJ3DError_Success) {
            offFlag(J3DMdlFlag_SkinPosCpu);
            return ret;
        }
        onFlag(J3DMdlFlag_SkinPosCpu);
    } else {
        offFlag(J3DMdlFlag_SkinPosCpu);
    }

    if ((~flags & 4)) {
        ret = mVertexBuffer.allocTransformedVtxNrmArray();
        if (ret != kJ3DError_Success) {
            offFlag(J3DMdlFlag_SkinNrmCpu);
            return ret;
        }
        onFlag(J3DMdlFlag_SkinNrmCpu);
    } else {
        offFlag(J3DMdlFlag_SkinNrmCpu);
    }

    return ret;
}

void J3DModel::calcAnmMtx() {
    j3dSys.setModel(this);

    if (checkFlag(J3DMdlFlag_UseDefaultJ3D)) {
        getModelData()->getJointTree().calc(mMtxBuffer, j3dDefaultScale, j3dDefaultMtx);
    } else {
        getModelData()->getJointTree().calc(mMtxBuffer, mBaseScale, mBaseTransformMtx);
    }
}

#if defined(DUSK_TARGET_3DS)
u32 J3DModel::sNativePaintSerial = 1;
bool J3DModel::sNativeDeferEnvelope;
bool J3DModel::sNativeTickNoDraw;
u32 J3DModel::sNativeEnvelopeCount[3];
#endif

void J3DModel::calcWeightEnvelopeMtx() {
#if defined(DUSK_TARGET_3DS)
    mNativeEnvelopePending = 0;
#endif
    if (getModelData()->getWEvlpMtxNum() != 0 && !checkFlag(J3DMdlFlag_EnableLOD)) {
        if (!getModelData()->checkFlag(0x100)) {
            mMtxBuffer->calcWeightEnvelopeMtx();
#if defined(DUSK_TARGET_3DS)
            sNativeEnvelopeCount[0]++;
#endif
        }
    }
}

void J3DModel::update() {
    calc();
    entry();
}

#if defined(DUSK_TARGET_3DS)
void J3DNativeRecursiveCalcMasked(J3DJoint* joint, unsigned long long visit);  // J3DJoint.cpp

bool J3DModel::nativeCalcPartial(unsigned long long visit) {
    if (mDeformData || mSkinDeform || mVtxColorCalc || mUnkCalc1 || mUnkCalc2 || mCalcCallBack != NULL ||
        checkFlag(J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu) || getModelData()->getJointNum() > 64)
    {
        return false;
    }
    // A calc of logic.txt culljoints may still be pending when the Keese's
    // execute makes its own partial one.
    if (mNativeJointState != 0) {
        dNativeJoints_BeforePartial(this, visit);
    }
    J3D_TICK_PROFILE(tick_profile, "j3d.calc");
    NativeCalcTimer census_timer;
    j3dSys.setModel(this);
    j3dSys.offFlag(J3DSysFlag_SkinPosCpu);
    j3dSys.offFlag(J3DSysFlag_SkinNrmCpu);
    mModelData->syncJ3DSysFlags();
    mNativeCalcSerial = sNativePaintSerial;
    mVertexBuffer.frameInit();
    {
        J3D_TICK_PROFILE(anm_profile, "j3d.calc.anmMtx");
        J3DJointTree& tree = getModelData()->getJointTree();
        if (checkFlag(J3DMdlFlag_UseDefaultJ3D)) {
            tree.getBasicMtxCalc()->init(j3dDefaultScale, j3dDefaultMtx);
        } else {
            tree.getBasicMtxCalc()->init(mBaseScale, mBaseTransformMtx);
        }
        tree.getBasicMtxCalc()->setMtxBuffer(mMtxBuffer);
        if (J3DJoint* root = tree.getRootNode()) {
            root->setCurrentMtxCalc(tree.getBasicMtxCalc());
            J3DNativeRecursiveCalcMasked(root, visit);
        }
    }
    // The skin matrices read joints this calc left out: they wait for the next
    // whole calc, or viewCalc() if a picture draws first (it never does: the
    // rule's caller makes the whole calc before its draw).
    mNativeEnvelopePending = getModelData()->getWEvlpMtxNum() != 0;
    return true;
}
#endif

void J3DModel::calc() {
    J3D_TICK_PROFILE(tick_profile, "j3d.calc");
#if defined(DUSK_TARGET_3DS)
    if (mNativeJointState != 0) {
        dNativeJoints_BeforeCalc(this);
    }
    NativeCalcTimer census_timer;
    // The share of the calcs made on ticks whose picture is not drawn.
    static const unsigned nodraw_index = dusk::native::registerGxNamedProfile("j3d.calc.nodraw");
    dusk::native::GxTickProfileScope nodraw_profile(sNativeTickNoDraw ? nodraw_index : ~0u);
#endif
    j3dSys.setModel(this);

    if (checkFlag(J3DMdlFlag_SkinPosCpu)) {
        j3dSys.onFlag(J3DSysFlag_SkinPosCpu);
    } else {
        j3dSys.offFlag(J3DSysFlag_SkinPosCpu);
    }

    if (checkFlag(J3DMdlFlag_SkinNrmCpu)) {
        j3dSys.onFlag(J3DSysFlag_SkinNrmCpu);
    } else {
        j3dSys.offFlag(J3DSysFlag_SkinNrmCpu);
    }

    mModelData->syncJ3DSysFlags();
#if defined(DUSK_TARGET_3DS)
    // The second-core worker may still draw this model's last picture from the
    // arrays rewritten below (CPU skinning, deformers, vertex colours; their
    // double buffers cover one calc, not two in one picture): it draws them
    // first (4, only while it still draws the last picture).
    //
    // logic.txt calcwait: every one of those writers swaps its pair of arrays
    // and writes the one the previous calc did not write (J3DDeformData::
    // deform, J3DSkinDeform::deformVtxPos/Nrm, J3DVtxColorCalc::calc). The
    // painted shapes read the arrays current when the painter ran, which the
    // last calc before it made; nothing calcs between the draw phase and the
    // painter. So the first calc of the model after the painter started
    // writes the other array of each pair, and only a second calc in the same
    // picture comes back to the painted ones. mUnkCalc1/2 (never set by the
    // game) keep the wait.
    J3DVertexBuffer::NativeArrays before{};
    bool calcWaitCheck = false;
    if (mDeformData || mSkinDeform || mVtxColorCalc || mUnkCalc1 || mUnkCalc2) {
        const unsigned calcWaitMode = dNativeLogic::config().calcWait;
        const bool first = mNativeCalcSerial != sNativePaintSerial && mUnkCalc1 == NULL && mUnkCalc2 == NULL;
        if (first) {
            dNativeLogic::census.calcFirst++;
        } else {
            dNativeLogic::census.calcAgain++;
        }
        if (calcWaitMode != dNativeLogic::On || !first) {
#if defined(DUSK_PICA_GAME_DRAW)
            for (const auto& pair : mVertexBuffer.nativeArrays().pair) {
                for (void* array : pair) {
                    if (array != NULL) {
                        // A record that reads an array reads its first byte.
                        dusk::native::syncDrawQueueOverlap(4, array, (u8*)array + 1);
                    }
                }
            }
#else
            dusk::native::syncGxOverlap(4);
#endif
        }
        if (calcWaitMode == dNativeLogic::Verify && first) {
            before = mVertexBuffer.nativeArrays();
            calcWaitCheck = true;
        }
    }
    mNativeCalcSerial = sNativePaintSerial;
#endif
    mVertexBuffer.frameInit();

    if (mUnkCalc2 != NULL) {
        mUnkCalc2->calc(mModelData);
    }

    if (mDeformData != NULL) {
        mDeformData->deform(this);
    }

    if (mVtxColorCalc != NULL) {
        mVtxColorCalc->calc(this);
    }

    if (mUnkCalc1 != NULL) {
        mUnkCalc1->calc(this);
    }

    {
        J3D_TICK_PROFILE(anm_profile, "j3d.calc.anmMtx");
        calcAnmMtx();
    }
    {
        J3D_TICK_PROFILE(envelope_profile, "j3d.calc.envelope");
#if defined(DUSK_TARGET_3DS)
        // A logic tick whose picture is not drawn: nothing reads the skin
        // matrices before the next calc(), which makes them again. A model
        // calculated on such a tick and drawn without a calc on the drawing
        // tick gets them from viewCalc() instead, from its joint matrices as
        // they are then. Made here as before for models whose calc reads them
        // (CPU skinning, deformers, a calc callback).
        if (sNativeDeferEnvelope && mSkinDeform == NULL && mUnkCalc1 == NULL && mUnkCalc2 == NULL &&
            mCalcCallBack == NULL && getModelData()->getWEvlpMtxNum() != 0)
        {
            mNativeEnvelopePending = 1;
            sNativeEnvelopeCount[1]++;
        } else
#endif
        calcWeightEnvelopeMtx();
    }

    if (mSkinDeform != NULL) {
        mSkinDeform->deform(this);
    }

    if (mCalcCallBack != NULL) {
        mCalcCallBack(this, 0);
    }

#if defined(DUSK_TARGET_3DS)
    if (calcWaitCheck) {
        // Every pair that swapped was written at its new first array: none of
        // them may be an array the painted shapes read (the current ones
        // before this calc).
        const J3DVertexBuffer::NativeArrays after = mVertexBuffer.nativeArrays();
        bool hazard = false;
        for (int pair = 0; pair < J3DVertexBuffer::NativeArrays::pairs; pair++) {
            void* written = after.pair[pair][0];
            if (written != before.pair[pair][0] && written != NULL &&
                (written == before.currentPos || written == before.currentNrm || written == before.currentCol))
            {
                hazard = true;
            }
        }
        dNativeLogic::census.calcChecks++;
        if (hazard && dNativeLogic::census.calcMismatches++ < 8) {
            OSReport("Native logic calcwait mismatch: model %p wrote an array its painted shapes read\n", (void*)this);
        }
    }
#endif

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    dusk::interp::vertex::capture(&mVertexBuffer, mDeformData);

    for (u16 i = 0; i < mModelData->getJointNum(); ++i) {
        dusk::interp::record_final_mtx(getAnmMtx(i));
    }

    for (u16 i = 0; i < mModelData->getWEvlpMtxNum(); ++i) {
        dusk::interp::record_final_mtx(getWeightAnmMtx(i));
    }
#endif
}

void J3DModel::entry() {
    DUSK_TICK_PROFILE(tick_profile, "j3d.entry");
#if defined(DUSK_TARGET_3DS)
    // logic.txt jointmask: a partial calc pending makes the whole calc first.
    if (mNativeJointState != 0) {
        dNativeJoints_BeforeDraw(this);
    }
#endif
    j3dSys.setModel(this);
#if defined(DUSK_TARGET_3DS)
    mNativeOwner = dusk::native::gxEntryOwner;
#endif

    if (checkFlag(J3DMdlFlag_SkinPosCpu)) {
        j3dSys.onFlag(J3DSysFlag_SkinPosCpu);
    } else {
        j3dSys.offFlag(J3DSysFlag_SkinPosCpu);
    }

    if (checkFlag(J3DMdlFlag_SkinNrmCpu)) {
        j3dSys.onFlag(J3DSysFlag_SkinNrmCpu);
    } else {
        j3dSys.offFlag(J3DSysFlag_SkinNrmCpu);
    }

    mModelData->syncJ3DSysFlags();
    j3dSys.setTexture(mModelData->getTexture());

    for (u16 i = 0; i < mModelData->getJointNum(); i++) {
        J3DJoint* joint = mModelData->getJointNodePointer(i);
        if (joint->getMesh() != NULL) {
            joint->entryIn();
        }
    }

#if TARGET_PC
    if (mModelData->needsInterpCallBack()) {
        dusk::interp::material::record_model(this);
    }
#endif
}

void J3DModel::viewCalc() {
    J3D_TICK_PROFILE(tick_profile, "j3d.viewCalc");
#if defined(DUSK_TARGET_3DS)
    // logic.txt jointmask: a partial calc pending makes the whole calc first.
    if (mNativeJointState != 0) {
        dNativeJoints_BeforeDraw(this);
    }
#endif
#if defined(DUSK_TARGET_3DS)
    if (mNativeEnvelopePending) {
        sNativeEnvelopeCount[2]++;
        calcWeightEnvelopeMtx();
    }
#endif
    mMtxBuffer->swapDrawMtx();
    mMtxBuffer->swapNrmMtx();

    if (getModelData()->checkFlag(0x10)) {
        if (getMtxCalcMode() == 2) {
#if TARGET_PC
            calc_presentation_base_mtx();
#else
            J3DCalcViewBaseMtx(j3dSys.getViewMtx(), mBaseScale, mBaseTransformMtx,
                               (MtxP)&mInternalView);
#endif
        }
    } else if (isCpuSkinningOn()) {
        if (getMtxCalcMode() == 2) {
#if TARGET_PC
            calc_presentation_base_mtx();
#else
            J3DCalcViewBaseMtx(j3dSys.getViewMtx(), mBaseScale, mBaseTransformMtx,
                               (MtxP)&mInternalView);
#endif
        }
    } else if (checkFlag(J3DMdlFlag_SkinPosCpu)) {
        mMtxBuffer->calcDrawMtx(getMtxCalcMode(), mBaseScale, mBaseTransformMtx);
        calcNrmMtx();
        calcBumpMtx();
        DCStoreRangeNoSync(getDrawMtxPtr(), mModelData->getDrawMtxNum() * sizeof(Mtx));
        DCStoreRange(getNrmMtxPtr(), mModelData->getDrawMtxNum() * sizeof(Mtx33));
    } else if (checkFlag(J3DMdlFlag_SkinNrmCpu)) {
        mMtxBuffer->calcDrawMtx(getMtxCalcMode(), mBaseScale, mBaseTransformMtx);
        calcBBoardMtx();
        DCStoreRange(getDrawMtxPtr(), mModelData->getDrawMtxNum() * sizeof(Mtx));
    } else {
        {
            J3D_TICK_PROFILE(draw_profile, "j3d.viewCalc.drawMtx");
            mMtxBuffer->calcDrawMtx(getMtxCalcMode(), mBaseScale, mBaseTransformMtx);
        }
        {
            J3D_TICK_PROFILE(nrm_profile, "j3d.viewCalc.nrmMtx");
            calcNrmMtx();
        }
        calcBBoardMtx();
        calcBumpMtx();
        DCStoreRangeNoSync(getDrawMtxPtr(), mModelData->getDrawMtxNum() * sizeof(Mtx));
        DCStoreRange(getNrmMtxPtr(), mModelData->getDrawMtxNum() * sizeof(Mtx33));
    }

    prepareShapePackets();
}

void J3DModel::calcNrmMtx() {
    mMtxBuffer->calcNrmMtx();
}

void J3DModel::calcBumpMtx() {
    if (getModelData()->checkBumpFlag()) {
        u32 bumpMtxIdx = 0;
        u16 materialNum = getModelData()->getMaterialNum();

        for (u16 i = 0; i < materialNum; i++) {
            J3DMaterial* material = getModelData()->getMaterialNodePointer(i);
            if (material->getNBTScale()->mbHasScale == TRUE) {
                material->getShape()->calcNBTScale(*material->getNBTScale()->getScale(),
                                                   getNrmMtxPtr(), getBumpMtxPtr(bumpMtxIdx));
                DCStoreRange(getBumpMtxPtr(bumpMtxIdx), mModelData->getDrawMtxNum() * sizeof(Mtx33));
                bumpMtxIdx++;
            }
        }
    }
}

void J3DModel::calcBBoardMtx() {
    if (getModelData()->checkBBoardFlag()) {
        mMtxBuffer->calcBBoardMtx();
    }
}

void J3DModel::prepareShapePackets() {
    u16 shapeNum = mModelData->getShapeNum();

    for (u16 i = 0; i < shapeNum; i++) {
        J3DShape* shapeNode = mModelData->getShapeNodePointer(i);
        J3DShapePacket* shapePacket = &mShapePacket[i];
        shapePacket->setMtxBuffer(mMtxBuffer);

        if (getMtxCalcMode() == 2) {
            shapePacket->setBaseMtxPtr(&mInternalView);
        } else {
            shapePacket->setBaseMtxPtr((Mtx*)j3dSys.getViewMtx());
        }
    }
}
