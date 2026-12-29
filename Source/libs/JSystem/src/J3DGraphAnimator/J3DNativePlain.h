// A plain material's slot written straight into the queue record.
//
// nativeGameParameters knows every material of the disc: it fills a
// DrawUniforms of 1.7 KB through the material's virtual getters, and
// packed::pack then looks through all of it for what differs from the default
// record. On the New 3DS that runs 21 KB of code a record on the game's core,
// whose instruction cache holds 16. The GameCube ran a display list that the
// loader had written.
// Most slots need a short part of it: joints the joint table holds, a lit or
// unlit colour channel under the lights of the shapes before, their fog,
// registers in a byte, coordinates from a UV channel and unit 0's projected
// from the position (the clouds' shadow on a field). This writes that part,
// byte for byte what the two leave (Tools/3ds/test_repeated_work.py
// values; the console's proof is plain-records.txt 2). A slot that asks for
// anything else, or that the general way would refuse, is left to it: null.
//
// Included by J3DModel.cpp alone, after the general way. Game thread only.
namespace {
namespace plain {
namespace pica = dusk::pica;
static_assert(sizeof(J3DFogInfo) == 44 && offsetof(J3DLightObj, mInfo) == 0 && sizeof(pica::PointLight) == 64 &&
              sizeof(pica::LinearFog) == 72 && sizeof(pica::UvTransform) == 36 && sizeof(pica::MaterialParameters) == 60 &&
              sizeof(pica::ProjectiveTransform) == 52 && offsetof(pica::ProjectiveTransform, source) == 48 &&
              offsetof(pica::ProjectiveTransform, enabled) == 49);

// A part of the record where it stands (words, as the queue aligns them).
template <class T> T& part(std::byte* at) {
    static_assert(alignof(T) == 4 && std::is_trivially_copyable_v<T>);
    return *reinterpret_cast<T*>(at);
}
// Up to 64 bytes: with the alignment spelled out GCC moves four registers at
// a time.
template <unsigned bytes> std::byte* words(std::byte* to, const void* from) {
    std::memcpy(std::assume_aligned<4>(to), std::assume_aligned<4>(static_cast<const std::byte*>(from)), bytes);
    return to + bytes;
}
// A transform that leaves its channel as it is (the default record's bits).
inline bool still(const pica::UvTransform& transform) {
    const auto& bits = reinterpret_cast<const std::array<u32, 6>&>(transform.rows);
    constexpr u32 one = 0x3f800000u;
    return !((bits[0] ^ one) | bits[1] | bits[2] | bits[3] | (bits[4] ^ one) | bits[5]);
}
inline const void* tableOf(const void* object) {
    const void* table;
    std::memcpy(&table, object, sizeof table);
    return table;
}

// The blocks of a plain material by their function tables: what is read of
// them then needs no call.
struct Classes {
    // Where a TEV block keeps its stage count, registers, constants and
    // indirect stages; 0: it has none (and one stage).
    struct Tev {
        const void* table;
        u16 count, registers, constants, indirect;
    };
    const void *lit, *unlit, *ambient, *coordinates[3], *fog;
    Tev tev[5];

    template <class Block> static const void* one() {
        Block block;
        return tableOf(&block);
    }
    template <class Block> static Tev registers() {
        Block block;
        const auto offset = [&](const void* member) {
            return member ? u16(static_cast<const u8*>(member) - reinterpret_cast<const u8*>(&block)) : u16(0);
        };
        Tev at{tableOf(&block), 0, offset(block.getTevColor(0)), offset(block.getTevKColor(0)), offset(block.getIndTevStage(0))};
        if constexpr (requires { block.mTevStageNum; }) at.count = offset(&block.mTevStageNum);
        return at;
    }
    [[gnu::noinline]] void read() {
        lit = one<J3DColorBlockLightOn>();
        unlit = one<J3DColorBlockLightOff>();
        ambient = one<J3DColorBlockAmbientOn>();
        coordinates[0] = one<J3DTexGenBlockBasic>();
        coordinates[1] = one<J3DTexGenBlock4>();
        coordinates[2] = one<J3DTexGenBlockPatched>();
        tev[0] = registers<J3DTevBlock2>();
        tev[1] = registers<J3DTevBlock4>();
        tev[2] = registers<J3DTevBlock16>();
        tev[3] = registers<J3DTevBlock1>();
        tev[4] = registers<J3DTevBlockPatched>();
        fog = one<J3DPEBlockFull>();
    }
};
Classes classes;

// What the shapes before left for the next; a miss runs out of line. Only
// painting runs inside a queued pass, so a model, its matrices and its lights
// stay as they are until the next one; pass 0 is none.
struct Joints {
    const J3DModel* model;
    const Mtx* base;
    u32 pass;
    pica::JointTable::Group* group;  // Null: a model for the general way.
};
struct Lights {
    const J3DLightInfo* from[8];
    u32 pass, mask, count;
    pica::PointLight points[8];
    u32 serial;  // Another one for other values.
};
struct Fog {
    u32 from[11];
    bool held;
    pica::LinearFog linear;
    u32 serial;
};
// PassView::rest: the view, the head's words, the lights, the fog and the
// coordinates of the slot before.
struct Rest {
    u32 id, view[16], head[10], lights, fog, sections;
    float canvas[2];
    u32 coordinates[(3 * sizeof(pica::UvTransform) + sizeof(pica::ProjectiveTransform)) / 4];
};
Rest heldRest;
Joints heldJoints;
Lights heldLights;
Fog heldFog;
pica::LinearFog noFog;  // All of it zero but the canvas.

// copyNativePalette's conditions on the model, and the joint table's rows of
// it under this base.
[[gnu::noinline]] pica::JointTable::Group* findJoints(J3DModel* model, J3DModelData* data, const Mtx* base, u32 pass) {
    Joints& held = heldJoints;
    held = {model, base, pass, nullptr};
    auto* matrices = model->getMtxBuffer();
    if (!matrices || matrices->mCurrentViewNo >= matrices->mMtxNum || !data->checkFlag(0x10) || data->checkFlag(0x100) ||
        data->checkBBoardFlag() || model->checkFlag(J3DMdlFlag_Unk1 | J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu) ||
        model->mSkinDeform || model->mVtxColorCalc || model->mUnkCalc1 || model->mUnkCalc2 || !pica::jointTable.active())
        return nullptr;
#if defined(DUSK_GAME_DIAGNOSTICS)
    // The older palette trial owns its slots, and the table may only compare.
    if (pica::jointReuse.enabled || pica::jointTable.mode != 1) return nullptr;
#endif
#if defined(__3DS__)
    // Movable scenery keeps the fog and lights of its own entry.
    if (pica::actorFog.lookup(J3DModel::sNativePaintSerial, model, data, 0)) return nullptr;
#endif
    held.group = pica::jointTable.group(model, J3DModel::sNativePaintSerial, *base, data->getDrawMtxNum(),
                                        matrices->mpUserAnmMtx, matrices->mpWeightEvlpMtx);
    return held.group;
}
inline pica::JointTable::Group* joints(J3DModel* model, J3DModelData* data, const Mtx* base, u32 pass) {
    const Joints& held = heldJoints;
    return held.model == model && held.base == base && held.pass == pass ? held.group : findJoints(model, data, base, pass);
}

// The slot's rows (copyNativePalette) of the model in heldJoints: their count,
// and their form from bit 8, as packMatrices writes them. 0: the general way's.
[[gnu::noinline]] u32 writePalette(J3DModel* model, const pica::UniformBinding& slot, std::byte* rows) {
    const auto normals = !(slot.sceneInputs & pica::lightingInput) ? pica::JointTable::unlit :
        pica::leavesNormals(slot) ? pica::JointTable::posed :
        slot.paletteCount == 1 || slot.independentNormals ? pica::JointTable::independent : pica::JointTable::blended;
    const J3DModelData* data = model->getModelData();
    const J3DMtxBuffer* buffer = model->getMtxBuffer();
    pica::NormalForm form;
    ++pica::jointTable.slots;
    if (!pica::jointTable.write(*heldJoints.group, *heldJoints.base, slot.palette.data(), slot.paletteCount, normals,
            [&](unsigned id) -> const Mtx* {
                const unsigned weighted = data->getDrawMtxFlag(id - 1), index = data->getDrawMtxIndex(id - 1);
                const Mtx* from = weighted ? buffer->mpWeightEvlpMtx : buffer->mpUserAnmMtx;
                if (weighted > 1 || !from || index >= (weighted ? data->getWEvlpMtxNum() : data->getJointNum())) return nullptr;
                return from + index;
            },
            [&](unsigned id) {
                return !data->getDrawMtxFlag(id - 1) && buffer->getScaleFlagArray()[data->getDrawMtxIndex(id - 1)] == 1;
            },
            [](const auto& a, const auto& b, auto& c) { MTXConcat(a, b, c); },
            rows, rows + 3 * sizeof(pica::Row) * slot.paletteCount, form)) return 0;
    return slot.paletteCount | unsigned(form) << 8;
}

// The lights under the colour's mask as nativeGameParameters takes them.
[[gnu::noinline]] void takeLights(const J3DLightInfo* const* from, u32 mask, u32 pass) {
    Lights& held = heldLights;
    pica::PointLight before[8];
    const u32 had = held.count;
    for (u32 i = 0; i < had; ++i) words<64>(reinterpret_cast<std::byte*>(before + i), held.points + i);
    held.pass = pass;
    held.mask = mask;
    held.count = 0;
    for (unsigned i = 0; i < 8; ++i) held.from[i] = from[i];
    constexpr float unorm = 1.f / 255;
    for (u32 left = mask; left; left &= left - 1) {
        const unsigned i = unsigned(__builtin_ctz(left));
        auto& point = held.points[held.count];
        point.alpha = 0.f;
        if (const J3DLightInfo* light = from[i]) {
            const auto& color = light->mColor;
            const auto& falloff = light->mDistAtten;
            if (!(color.r || color.g || color.b) || !nativeFalloffUsable(falloff.x, falloff.y, falloff.z)) continue;
            point.color = {color.r * unorm, color.g * unorm, color.b * unorm};
            point.position = {light->mLightPosition.x, light->mLightPosition.y, light->mLightPosition.z};
            point.falloff = {falloff.x, falloff.y, falloff.z};
            point.direction = {light->mLightDirection.x, light->mLightDirection.y, light->mLightDirection.z};
            point.angle = {light->mCosAtten.x, light->mCosAtten.y, light->mCosAtten.z};
        } else {
            J3DNativeLight scene;
            if (!dKy_nativeGlobalLights(&scene, 1, 1u << i) ||
                !nativeFalloffUsable(scene.distance[0], scene.distance[1], scene.distance[2])) continue;
            point.color = {scene.color[0], scene.color[1], scene.color[2]};
            point.position = {scene.position[0], scene.position[1], scene.position[2]};
            point.falloff = {scene.distance[0], scene.distance[1], scene.distance[2]};
            point.direction = {scene.direction[0], scene.direction[1], scene.direction[2]};
            point.angle = {scene.angle[0], scene.angle[1], scene.angle[2]};
        }
        ++held.count;
    }
    if (had != held.count || std::memcmp(before, held.points, had * sizeof before[0]) != 0) ++held.serial;
}
inline const Lights& lights(const J3DLightInfo* const* from, u32 mask, u32 pass) {
    const Lights& held = heldLights;
    const auto at = [](const J3DLightInfo* light) { return reinterpret_cast<std::uintptr_t>(light); };
    std::uintptr_t different = (held.pass ^ pass) | (held.mask ^ mask);
    for (unsigned i = 0; i < 8; i += 4)
        different |= (at(held.from[i]) ^ at(from[i])) | (at(held.from[i + 1]) ^ at(from[i + 1])) |
                     (at(held.from[i + 2]) ^ at(from[i + 2])) | (at(held.from[i + 3]) ^ at(from[i + 3]));
    if (different) takeLights(from, mask, pass);
    return held;
}

// The fog as nativeGameParameters converts it, but for the canvas; null: one
// it refuses.
[[gnu::noinline]] pica::LinearFog* convertFog(const J3DFogInfo& fog) {
    Fog& held = heldFog;
    held.held = false;
    ++held.serial;
    if (fog.mAdjEnable > 1) return nullptr;
    auto& linear = held.linear;
    std::memset(static_cast<void*>(&linear), 0, sizeof linear);
    using Curve = pica::FogCurve;
    switch (fog.mType) {
    case 0: case 2: break;
    case 4: linear.curve = Curve::exponential; break;
    case 5: linear.curve = Curve::squared; break;
    case 6: linear.curve = Curve::reverseExponential; break;
    case 7: linear.curve = Curve::reverseSquared; break;
    default: return nullptr;
    }
    linear.supplied = true;
    linear.enabled = fog.mType != 0;
    if (linear.enabled && fog.mAdjEnable) {
        linear.radial = true;
        linear.center = float(fog.mCenter);
        for (unsigned i = 0; i < 10; ++i) {
            const unsigned radius = fog.mFogAdjTable.r[i];
            if (!radius || radius > 4095) return nullptr;
            linear.radius[i] = float(radius) / 64.f;
        }
    }
    linear.start = fog.mStartZ;
    linear.end = fog.mEndZ;
    if (linear.enabled && linear.end == linear.start) {
        linear.enabled = false;
        linear.radial = false;
    } else if (linear.enabled && !(linear.end - linear.start >= .01f)) return nullptr;
    linear.color = unsigned(fog.mColor.r) | (unsigned(fog.mColor.g) << 8) | (unsigned(fog.mColor.b) << 16) | 0xff000000u;
    std::memcpy(held.from, &fog, sizeof held.from);
    held.held = true;
    return &linear;
}
inline pica::LinearFog* linearFog(const J3DFogInfo& fog) {
    Fog& held = heldFog;
    const auto* now = reinterpret_cast<const u32*>(&fog);
    u32 different = !held.held;
    for (unsigned i = 0; i < 11; ++i) different |= held.from[i] ^ now[i];
    return different ? convertFog(fog) : &held.linear;
}
}  // namespace plain

// The number of what this slot holds beside its matrices and material; the
// coordinates it brings are the `moved` words at `from`.
inline u32 restOf(const dusk::pica::game::PassView& view, const dusk::pica::packed::Head& head, u32 lights, u32 fog,
                  const std::byte* from, unsigned moved) {
    plain::Rest& held = plain::heldRest;
    const auto* rows = reinterpret_cast<const u32*>(view.rows);
    const auto* words = reinterpret_cast<const u32*>(&head) + 3;  // From channelColor on.
    static_assert(offsetof(dusk::pica::packed::Head, channelColor) == 12 && sizeof head == 52);
    u32 different = !held.id | (held.lights ^ lights) | (held.fog ^ fog) | u32(held.canvas[0] != view.canvasWidth) |
                    u32(held.canvas[1] != view.viewportWidth);
    for (unsigned i = 0; i < 10; ++i) different |= held.head[i] ^ words[i];
    for (unsigned i = 0; i < 16; ++i) different |= held.view[i] ^ rows[i];
    const u32 sections = head.sections & (dusk::pica::packed::uv0 * 7 | dusk::pica::packed::projective);  // They give `moved`.
    const auto* coordinates = reinterpret_cast<const u32*>(from);
    if (different |= held.sections ^ sections; !different)
        for (unsigned i = 0; i < moved; ++i) different |= held.coordinates[i] ^ coordinates[i];
    if (different) {
        if (!++held.id) ++held.id;
        for (unsigned i = 0; i < 16; ++i) held.view[i] = rows[i];
        for (unsigned i = 0; i < 10; ++i) held.head[i] = words[i];
        held.lights = lights;
        held.fog = fog;
        held.canvas[0] = view.canvasWidth;
        held.canvas[1] = view.viewportWidth;
        held.sections = sections;
        for (unsigned i = 0; i < moved; ++i) held.coordinates[i] = coordinates[i];
    }
    return held.id;
}

// game::ShapePose::plain. `at` has room for packed::maxBytes.
std::byte* nativePlainRecord(const void* instance, const dusk::pica::UniformBinding& slot,
                             const dusk::pica::game::PassView& view, std::byte* at, bool matrices) noexcept {
    using namespace plain;
    namespace packed = pica::packed;
    if (!classes.fog) classes.read();
    if (!slot.mapped || slot.motionCode || slot.phaseAtlas || slot.sceneSnapshot || slot.depthSnapshot ||
        (slot.parameterSigned & ~slot.parameterColors)) return nullptr;
    auto* model = const_cast<J3DModel*>(static_cast<const J3DModel*>(instance));
    auto* data = model->getModelData();
    if (!data || !slot.material || slot.material > data->getMaterialNum() || !model->mShapePacket) return nullptr;
    J3DMaterial* material = data->getMaterialNodePointer(slot.material - 1);
    J3DShape* shape = material ? material->getShape() : nullptr;
    if (!shape || shape->getIndex() >= data->getShapeNum()) return nullptr;
    const Mtx* base = model->getShapePacket(shape->getIndex())->getBaseMtxPtr();
    if (!base || !joints(model, data, base, view.pass)) return nullptr;
    std::byte* const rows = at + (matrices ? sizeof(u32) : sizeof(packed::Head));
    const u32 palette = writePalette(model, slot, rows);
    if (!palette) return nullptr;
    const unsigned count = palette & 0xff, form = palette >> 8;
    std::byte* to = rows + packed::paletteBytes(count, pica::NormalForm(form));
    if (matrices) {
        part<u32>(at) = palette;
        return to;
    }

    // The entry's own values, where the models of the data have some.
    const J3DNativeValues* own = j3dNativeValues.of(model->getMatPacket(material->getIndex()));

    // The colour channel.
    const J3DColorBlock* colors = material->getColorBlock();
    if (!colors) return nullptr;
    const void* const kind = tableOf(colors);
    const J3DColorBlockLightOn* lit = nullptr;
    const J3DGXColor* registerColor;
    const J3DColorChan* channel;
    unsigned channels;
    if (kind == classes.lit) {
        lit = static_cast<const J3DColorBlockLightOn*>(colors);
        registerColor = lit->mMatColor, channel = lit->mColorChan, channels = lit->mColorChanNum;
    } else if (kind == classes.unlit || kind == classes.ambient) {
        const auto* unlit = static_cast<const J3DColorBlockLightOff*>(colors);
        registerColor = unlit->mMatColor, channel = unlit->mColorChan, channels = unlit->mColorChanNum;
    } else return nullptr;
    if (own) registerColor = &own->matColor;
    const u32 rgb = channel[0].mColorChanID, alpha = channel[1].mColorChanID, wanted = slot.parameterColors;
    // Authored colours: both channels unlit, from the vertex.
    if (slot.vertexColor && (!channels || (rgb & 3) != 1 || (alpha & 3) != 1)) return nullptr;
    auto& head = part<packed::Head>(at);
    head.paletteCount = count;
    head.channelColor = head.channelMask = head.pointCount = head.motionWidth = 0;
    head.motionPhase = 0.f;
    head.ambient = {1.f, 1.f, 1.f};
    head.warpRefusals = 0;
    head.lit = head.samplerMask = head.warpCount = head.alphaLit = head.alphaAmbient = 0;
    head.flags = std::uint8_t(form << 4) | (view.mirrored ? packed::mirrored : 0);
    to = words<64>(to, view.rows);
    if (slot.sceneInputs & pica::lightingInput) {
        // An alpha channel with lights of its own is the general way's.
        if (!channels || (alpha & 2) || ((wanted & 128) && (alpha & 1))) return nullptr;
        if (const u32 mask = (~rgb & 1) | (~alpha & 1) << 1) {
            head.channelMask = mask;
            std::memcpy(&head.channelColor, registerColor, 4);
        }
        if (rgb & 2) {
            // Register ambient, clamped diffuse and spot attenuation.
            if (!lit || (rgb & 0x7c2) != 0x702 || g_ambientOverrideOn) return nullptr;
#if defined(__3DS__)
            auto& channelDefault = pica::vertexDefault;
            if (channelDefault.requested && (rgb & 1) && !(alpha & 1) &&
                channelDefault.missing(shape->getVtxDesc(), GX_VA_CLR0, GX_VA_NULL)) channelDefault.apply(head);
#endif
            constexpr float unorm = 1.f / 255;
            const J3DGXColor& ambient = own ? own->ambColor : lit->mAmbColor[0];
            head.ambient = {ambient.r * unorm, ambient.g * unorm, ambient.b * unorm};
            head.lit = 1;
            const Lights& points = lights(own ? own->light : reinterpret_cast<J3DLightInfo* const*>(lit->mLight),
                                          channel[0].getLightMask(), view.pass);
            head.pointCount = points.count;
            for (unsigned i = 0; i < points.count; ++i) to = words<64>(to, &points.points[i]);
        }
    } else if (wanted & 128) return nullptr;

    pica::LinearFog* linear = &noFog;
    if (slot.sceneInputs & pica::fogInput) {
        const J3DPEBlock* pixels = material->getPEBlock();
        if (!pixels || tableOf(pixels) != classes.fog) return nullptr;
        linear = linearFog(own ? own->fog : static_cast<const J3DPEBlockFull*>(pixels)->mFog);
        if (!linear) return nullptr;
    }
    linear->canvasWidth = view.canvasWidth;
    linear->viewportWidth = view.viewportWidth;
    to = words<48>(to, linear);
    to = words<24>(to, reinterpret_cast<const std::byte*>(linear) + 48);
    u32 sections = packed::viewProjection | packed::fog;
    const std::byte* const coordinates = to;

    // Coordinates from a UV channel (nativeTexCoordinate). One that is the
    // unit's own channel unchanged does not travel.
    if (slot.coordinates[0] | slot.coordinates[1] | slot.coordinates[2]) {
        const J3DTexGenBlock* generators = material->getTexGenBlock();
        if (!generators) return nullptr;
        const void* const table = tableOf(generators);
        if (table != classes.coordinates[0] && table != classes.coordinates[1] && table != classes.coordinates[2]) return nullptr;
        const auto* block = static_cast<const J3DTexGenBlockPatched*>(generators);
        const bool post = data->checkFlag(0x20);
        J3DTexMtx* projection = nullptr;
        for (unsigned unit = 0; unit < 3; ++unit) {
            if (!slot.coordinates[unit]) continue;
            const unsigned index = slot.coordinates[unit] - 1;
            if (index >= 8 || index >= block->mTexGenNum) return nullptr;
            const J3DTexCoord& coordinate = block->mTexCoord[index];
            const unsigned type = coordinate.getTexGenType(), source = unsigned(coordinate.getTexGenSrc()) - GX_TG_TEX0;
            const unsigned selector = coordinate.getTexGenMtx(), active = coordinate.getTexMtxReg();
            J3DTexMtx* const matrix = own && own->texMtx[index] ? own->texMtx[index] : block->mTexMtx[index];
            if (type != GX_TG_MTX2x4 || source > 2) {
                // Projmap, or ViewProjmap in a model of post matrices: the
                // matrix as the game left it, on the position.
                if (unit || type != GX_TG_MTX3x4 || source + GX_TG_TEX0 != GX_TG_POS || !matrix) return nullptr;
                const unsigned mode = matrix->getTexMtxInfo().mInfo & 0x3f;
                if (!(mode == 8 || (mode == 9 && post)) || selector != GX_TEXMTX0 + 3u * index || active != (post ? 0u : selector))
                    return nullptr;
                projection = matrix;
                continue;
            }
            auto& transform = part<pica::UvTransform>(to);
            if (selector == GX_IDENTITY && active == GX_IDENTITY) {
                if (source == unit) continue;
                transform.rows = {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}}};
            } else {
                if (selector != GX_TEXMTX0 + 3u * index || !matrix) return nullptr;
                if (post ? active != GX_IDENTITY || (matrix->getTexMtxInfo().mInfo & 0x3f) : active != selector) return nullptr;
                const auto& m = matrix->getMtx();
                for (unsigned axis = 0; axis < 2; ++axis)
                    transform.rows[axis] = {m[axis][0], m[axis][1], m[axis][2] + m[axis][3]};
                if (source == unit && still(transform)) continue;
            }
            transform.source = source;
            transform.offset = {};
            to += sizeof transform;
            sections |= packed::uv0 << unit;
        }
        if (projection) {
            if (post || J3DNativeOwnTexMtx(model)) {
                to = words<48>(to, projection->getMtx());
            } else {
                // A shared list's, made without a model (J3DModel.cpp).
                J3DTexMtx shared(projection->getTexMtxInfo());
                shared.calcTexMtx(j3dDefaultMtx);
                to = words<48>(to, shared.getMtx());
            }
            part<u32>(to) = unsigned(post ? pica::PositionSource::posed : pica::PositionSource::object) | 1u << 8;  // Enabled.
            to += sizeof(u32);
            sections |= packed::projective;
        }
    }

    const unsigned moved = unsigned(to - coordinates) / 4;

    // Registers and constants, and no indirect stage.
    const J3DTevBlock* stages = material->getTevBlock();
    if (!stages) return nullptr;
    const auto* const tev = reinterpret_cast<const u8*>(stages);
    const Classes::Tev* layout = classes.tev;
    for (const void* const table = tableOf(stages); layout->table != table;)
        if (++layout == classes.tev + 5) return nullptr;
    u32 indirect = 0;
    const auto* stage = reinterpret_cast<const J3DIndTevStage*>(tev + layout->indirect);
    for (unsigned left = layout->count ? std::min<unsigned>(tev[layout->count], 16) : 1; left; --left) indirect |= stage++->mInfo;
    if (indirect & 0x1fffffu) return nullptr;
    unsigned pattern = 0;
    if (slot.pattern) {
        const unsigned shown = model->getMatPacket(slot.material - 1)->mNativePattern;
        if (shown && shown != slot.pattern) pattern = std::min(shown, 255u);
    }
    if (wanted | pattern) {
        if ((wanted & 127) && !layout->registers) return nullptr;
        auto& parameters = part<pica::MaterialParameters>(to);
        for (auto& word : part<std::array<u32, sizeof parameters / 4>>(to)) word = 0;
        const u8* const registers = own ? reinterpret_cast<const u8*>(own->tevColor) : tev + layout->registers;
        const u8* const constants = own ? reinterpret_cast<const u8*>(own->tevKColor) : tev + layout->constants;
        for (u32 left = wanted & 127; left; left &= left - 1) {
            const unsigned i = unsigned(__builtin_ctz(left));
            if (slot.parameterSigned >> i & 1) {
                // One the program reads with its sign.
                std::memcpy(&parameters.registers[4 * i], registers + 8 * i, 8);
                for (unsigned c = 4 * i; c < 4 * i + 4; ++c)
                    if (parameters.registers[c] < -1024 || parameters.registers[c] > 1023) return nullptr;
                continue;
            }
            u32 half[2];
            if (i >= 3) {
                std::memcpy(&parameters.colors[i], constants + 4 * (i - 3), 4);
                continue;
            }
            std::memcpy(half, registers + 8 * i, 8);
            if ((half[0] | half[1]) & 0xff00ff00u) return nullptr;  // Below zero or past 255.
            parameters.colors[i] = ((half[0] | half[0] >> 8) & 0xffffu) | (half[1] | half[1] >> 8) << 16;
        }
        if (wanted & 128) parameters.colors[7] = u32(registerColor->a) << 24;
        parameters.suppliedMask = std::uint8_t(wanted);
        parameters.pattern = std::uint8_t(pattern);
        to += sizeof parameters;
        sections |= packed::material;
    }
    head.bytes = u32(to - at);
    head.sections = sections;
    if (view.rest)
        *view.rest = restOf(view, head, head.pointCount ? heldLights.serial : 0, linear == &noFog ? 0 : heldFog.serial, coordinates, moved);
    return to;
}
}  // namespace
