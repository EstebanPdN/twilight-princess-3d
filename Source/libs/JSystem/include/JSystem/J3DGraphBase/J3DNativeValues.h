#ifndef J3DNATIVEVALUES_H
#define J3DNATIVEVALUES_H

// Each model's own material values (New 3DS port, native build: J3DJoint.cpp
// entryIn keeps them, J3DModel.cpp nativeGameParameters reads them).
//
// The models of one data share its J3DMaterial. Before it enters a model, an
// actor writes that model's values into it: the tevStr's ambient, registers,
// lights and fog (setLightTevColorType_MAJI), a colour of its own, the
// matrices of an animation. The original copies them into the model's display
// list at that moment (J3DModel::diff, J3DMaterial::makeDisplayList). The
// native painter reads the material when it paints, after every model of the
// picture has been entered, so all of them showed the last one's values: two
// rupees of one colour, a group of enemies flashing with the one that was hit,
// each pot lit as if it stood where the last one does.
//
// What an entry leaves is therefore kept until the next draw phase, for data
// that has given a second model (J3DModelData::keepsNativeValues). A model
// alone in its data reads the material as before and pays a test per joint,
// unless its values change again before the paint: an actor that takes a colour
// back after the entry (a bomb's red blink, daNbomb_c::draw) asks for it, and
// so does a tevStr that is set again for the actor's next model
// (dKy_tevstr_c::nativeSet).

#if defined(DUSK_PICA_GAME_DRAW)
#include <cstring>
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"

// What the producer reads of the parts that J3DModel::diff sends.
struct J3DNativeValues {
    J3DLightInfo* light[8];  // NULL: no light object in the slot.
    J3DTexMtx* texMtx[8];    // NULL: the shared material's.
    J3DFogInfo fog;
    J3DGXColorS10 tevColor[3];
    J3DGXColor tevKColor[4];
    J3DGXColor matColor;
    J3DGXColor ambColor;
};

// Only the models that ask for them have texture matrices in their differed
// lists; the others show those of the shared list, made once when the data was
// loaded (simpleCalcMaterial with an identity model matrix).
inline bool J3DNativeOwnTexMtx(const J3DModel* model) {
    return getDiffFlag_TexGenNum(model->mDiffFlag) != 0 ||
           !model->checkFlag(J3DMdlFlag_DifferedDLBuffer | J3DMdlFlag_UseSharedDL);
}

// Game thread only, like the entries and the painter.
class J3DNativeValueStore {
public:
    // A material takes 156 bytes, a texture matrix 148, a lit light 52. An
    // entry without room shows the shared material (`full`, in the log).
    enum { capacity = 96 * 1024 };

    // The next draw phase: the lists of the last one have been painted.
    void begin() {
        if (used > most) most = used;
        picture++;
        used = 0;
        litModel = NULL;
    }

    // `model`'s entry has just left its values in the material of `packet`.
    void keep(J3DModel* model, J3DMatPacket* packet) {
        packet->mNativeValues = NULL;
        packet->mNativeValuesPicture = picture;
        if (off) return;
        if (capacity - used < largest) {
            full++;
            return;
        }
        J3DMaterial* material = packet->getMaterial();
        J3DColorBlock* block = material->getColorBlock();
        J3DNativeValues* own = place<J3DNativeValues>();
        for (u32 i = 0; i < 8; i++) {
            // The materials of a model share its lights: one copy.
            J3DLightObj* light = block->getLight(i);
            if (litModel != model || litBy[i] != light) {
                litBy[i] = light;
                lit[i] = light != NULL ? lightOf(light->getLightInfo()) : NULL;
            }
            own->light[i] = lit[i];
        }
        litModel = model;
        const u32 coordinates = J3DNativeOwnTexMtx(model) ? material->getTexGenNum() : 0;
        for (u32 i = 0; i < 8; i++) {
            const J3DTexMtx* matrix = i < coordinates ? material->getTexMtx(i) : NULL;
            own->texMtx[i] = matrix != NULL ? copy(*matrix) : NULL;
        }
        // A value the block does not have is not read (J3DNativeMaterial).
        if (const J3DFogInfo* fog = material->getFog()) own->fog = *fog;
        for (u32 i = 0; i < 3; i++)
            if (const J3DGXColorS10* color = material->getTevColor(i)) own->tevColor[i] = *color;
        for (u32 i = 0; i < 4; i++)
            if (const J3DGXColor* color = material->getTevKColor(i)) own->tevKColor[i] = *color;
        if (const J3DGXColor* color = block->getMatColor(0)) own->matColor = *color;
        if (const J3DGXColor* color = block->getAmbColor(0)) own->ambColor = *color;
        packet->mNativeValues = own;
        kept++;
    }

    // `from` was entered for `to` as well (an instance batch).
    static void share(const J3DMatPacket* from, J3DMatPacket* to) {
        to->mNativePattern = from->mNativePattern;
        to->mNativeValues = from->mNativeValues;
        to->mNativeValuesPicture = from->mNativeValuesPicture;
    }

    // What the packet's entry of this picture kept, or NULL.
    const J3DNativeValues* of(const J3DMatPacket* packet) const {
        return packet->mNativeValuesPicture == picture ? packet->mNativeValues : NULL;
    }

    // Since the start: materials kept, those without room, and the bytes of
    // the fullest picture.
    u32 kept, full, most;
#if defined(DUSK_GAME_DIAGNOSTICS)
    bool off;  // A/B "sharedvalues": B reads the shared material, as before.
#else
    static constexpr bool off = false;
#endif

private:
    enum { largest = sizeof(J3DNativeValues) + 8 * sizeof(J3DLightInfo) + 8 * sizeof(J3DTexMtx) + 32 };

    template <class T> T* place() {
        used = (used + alignof(T) - 1) & ~u32(alignof(T) - 1);
        T* at = reinterpret_cast<T*>(bytes + used);
        used += sizeof(T);
        return at;
    }
    template <class T> T* copy(const T& value) {
        T* at = place<T>();
        std::memcpy(static_cast<void*>(at), &value, sizeof(T));
        return at;
    }
    // Most slots of a room are black: the producer reads no more of those.
    J3DLightInfo* lightOf(const J3DLightInfo* info) {
        const GXColor& color = info->mColor;
        return (color.r | color.g | color.b | color.a) != 0 ? copy(*info) : &dark;
    }

    // All zero until the first draw phase: the arena stays out of the image.
    u32 picture, used;
    const J3DModel* litModel;
    J3DLightObj* litBy[8];
    J3DLightInfo* lit[8];
    J3DLightInfo dark;
    alignas(8) u8 bytes[capacity];
};
inline J3DNativeValueStore j3dNativeValues;

// A material as `model` was entered with it: its kept values, and the shared
// material's for the rest and for a model alone in its data.
class J3DNativeMaterial {
public:
    // Without a model (a loose shape) all of it is the shared material's.
    J3DNativeMaterial(J3DMaterial* material, const J3DModel* model)
        : shared(material), own(model != NULL ? j3dNativeValues.of(model->getMatPacket(material->getIndex())) : NULL) {}
    const J3DNativeMaterial* operator->() const { return this; }

    J3DLightInfo* getLight(u32 i) const {
        if (own != NULL) return own->light[i];
        J3DLightObj* light = shared->getColorBlock()->getLight(i);
        return light != NULL ? light->getLightInfo() : NULL;
    }
    J3DTexMtx* getTexMtx(u32 i) const {
        return own != NULL && own->texMtx[i] != NULL ? own->texMtx[i] : shared->getTexMtx(i);
    }
    const J3DFogInfo* getFog() const { return pick<J3DFogInfo>(shared->getFog(), own != NULL ? &own->fog : NULL); }
    const J3DGXColorS10* getTevColor(u32 i) const {
        return pick<J3DGXColorS10>(shared->getTevColor(i), own != NULL ? &own->tevColor[i] : NULL);
    }
    const J3DGXColor* getTevKColor(u32 i) const {
        return pick<J3DGXColor>(shared->getTevKColor(i), own != NULL ? &own->tevKColor[i] : NULL);
    }
    // Channel 0's, the only one the producer draws.
    const J3DGXColor* getMatColor() const {
        return pick<J3DGXColor>(shared->getMatColor(0), own != NULL ? &own->matColor : NULL);
    }
    const J3DGXColor* getAmbColor() const {
        return pick<J3DGXColor>(shared->getColorBlock()->getAmbColor(0), own != NULL ? &own->ambColor : NULL);
    }

    J3DShape* getShape() const { return shared->getShape(); }
    J3DColorBlock* getColorBlock() const { return shared->getColorBlock(); }
    J3DColorChan* getColorChan(u32 i) const { return shared->getColorChan(i); }
    u32 getTexGenNum() const { return shared->getTexGenNum(); }
    J3DTexCoord* getTexCoord(u32 i) const { return shared->getTexCoord(i); }
    u16 getTexNo(u32 i) const { return shared->getTexNo(i); }
    J3DTevBlock* getTevBlock() const { return shared->getTevBlock(); }
    J3DIndBlock* getIndBlock() const { return shared->getIndBlock(); }

private:
    template <class T> static const T* pick(const T* live, const T* kept) {
        return live != NULL && kept != NULL ? kept : live;
    }
    J3DMaterial* shared;
    const J3DNativeValues* own;
};
#endif

#endif /* J3DNATIVEVALUES_H */
