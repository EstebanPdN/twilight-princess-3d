// A collision mesh that turns while it has no slot in the checks (logic.txt bgwait, d_bg_w.cpp
// cBgW::MoveUnregistered): the blades of a fast fan, d_a_obj_fan.cpp. The game's own collision mesh,
// compiled for this computer as the 3DS compiles it, moves twice on the same matrices: `now` as the
// fan moves it, `then` with a whole Move on every tick, as the original. Whenever a check could read
// the mesh (it has a slot) both must be the same to the last bit: vertices, planes, classes, boxes,
// matrices, counter; and at the end too, once the tables have caught up. The list the checks walk
// (logic.txt slotboxes, d_bg_s.cpp) must have been told every box of a mesh with a slot.
//   repeated_work_blades_test RUNS [FILE.dzb ...]   the meshes of a disc's archives too
#include "repeated_work_collision.hpp"
#include <array>
#include <map>

namespace dNativeLogic {
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
namespace {
unsigned long long noted;
unsigned startCounter;
// The box of a mesh with a slot, as the list has it.
using Box = std::array<cXyz, 2>;
std::map<const cBgW*, Box> listed;
Box rootBox(const cBgW* mesh) {
    const cM3dGAab& box = mesh->pm_grp[mesh->m_rootGrpIdx].m_aab;
    return {*box.GetMinP(), *box.GetMaxP()};
}
}  // namespace
void dBgS_NativeNoteChange(const cBgW_BgId* mesh, const char*) { noted += mesh->ChkUsed(); }
void dBgS_NativeBoxChanged(const cBgW* mesh) {
    if (mesh->ChkUsed() && mesh->pm_vtx_tbl) listed[mesh] = rootBox(mesh);
}
void dBgW_Base::SetOldShapeAngleY(s16) {}
void dBgW_Base::includeWallPriority() const {}
f32 cM_rndF(f32) { return f32(startCounter); }

namespace {
struct {
    unsigned long long ticks, turns, held, waited, caught, registered;
} totals;

template <typename T>
bool same(const T* a, const T* b, int count) {
    return std::memcmp(static_cast<const void*>(a), static_cast<const void*>(b), sizeof(T) * std::size_t(count)) == 0;
}

void compare(const dBgW& now, const dBgW& then, unsigned long long seed, unsigned tick) {
    const cBgD_t& data = *now.pm_bgd;
    expect(same(now.pm_vtx_tbl, then.pm_vtx_tbl, data.m_v_num), "vertices", seed, tick);
    for (int i = 0; i < data.m_t_num; i++) {
        expect(std::memcmp(now.pm_tri[i].m_plane.GetNP(), then.pm_tri[i].m_plane.GetNP(), sizeof(Vec)) == 0 &&
                   std::memcmp(&now.pm_tri[i].m_plane.mD, &then.pm_tri[i].m_plane.mD, sizeof(f32)) == 0,
               "a plane", seed, tick, i);
    }
    // The classes as a check walks them.
    for (int i = 0; i < data.m_b_num; i++) {
        const u16 of[2][3] = {{now.pm_blk[i].m_roof_idx, now.pm_blk[i].m_wall_idx, now.pm_blk[i].m_gnd_idx},
                              {then.pm_blk[i].m_roof_idx, then.pm_blk[i].m_wall_idx, then.pm_blk[i].m_gnd_idx}};
        for (int c = 0; c < 3; c++) {
            unsigned a = of[0][c], b = of[1][c];
            for (int n = 0; n <= data.m_t_num && a == b && a != 0xFFFF; n++) a = now.pm_rwg[a].m_next, b = then.pm_rwg[b].m_next;
            expect(a == b && a == 0xFFFF, "a class of a block", seed, tick, i);
        }
    }
    for (int i = 0; i < data.m_tree_num; i++) {
        expect(std::memcmp(now.pm_node_tree[i].GetMinP(), then.pm_node_tree[i].GetMinP(), 2 * sizeof(cXyz)) == 0, "the box of a node", seed, tick, i);
    }
    for (int i = 0; i < data.m_g_num; i++) {
        expect(std::memcmp(now.pm_grp[i].m_aab.GetMinP(), then.pm_grp[i].m_aab.GetMinP(), 2 * sizeof(cXyz)) == 0, "the box of a group", seed, tick, i);
    }
    expect(now.m_rootGrpIdx == then.m_rootGrpIdx, "the root", seed, tick);
}

// ---- the fan: its own lines around a stand-in for the list of the checks ----
struct Checks {
    void Regist(dBgW* mesh, void*) {
        mesh->Regist(slot);
        listed[mesh] = rootBox(mesh);
    }
    void Release(dBgW* mesh) { mesh->Release(); }
    int slot;
} l_checks;
#define dComIfG_Bgsp() l_checks
constexpr s16 l_max_rotspeed[3] = {0x2000, 0x2000, 0x0BB8};
struct Fan {
    dBgW* field_0x5ac;
    dBgW* mpBgW;
    int field_0xad4;
    s16 field_0xacc;
    void step() {
#include "cut_fan.inc"
    }
};
#define MoveOrWait Move
struct OldFan {
    dBgW* field_0x5ac;
    dBgW* mpBgW;
    int field_0xad4;
    s16 field_0xacc;
    void step() {
#include "cut_fan.inc"
    }
};
#undef MoveOrWait

void turnOf(Mtx m, Random& r, f32 angle, const cXyz& at, bool odd) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    const Mtx turned = {{c, -s, 0, at.x}, {s * 0.6f, c * 0.6f, -0.8f, at.y}, {s * 0.8f, c * 0.8f, 0.6f, at.z}};
    std::memcpy(m, turned, sizeof(Mtx));
    if (odd) m[r.below(3)][r.below(3)] *= 1.5f;
}

void spin(Random& r, unsigned long long seed, std::vector<u8> file, unsigned ticks) {
    cBgD_t* const data = loaded(file);
    Mtx base;
    f32 angle = 0;
    cXyz at(f32(r.below(9000)) - 4000, f32(r.below(3000)), f32(r.below(9000)) - 4000);
    turnOf(base, r, angle, at, false);
    startCounter = r.below(128);
    dBgW now, then, disc, oldDisc;
    // Flag 1 as the fan gives it; the others so that no way of Move goes unseen.
    const u32 flags = r.below(6) ? cBgW::MOVE_BG_e : cBgW::MOVE_BG_e | cBgW::CBGW_UNK_FLAG_40;
    expect(!now.Set(data, flags, &base) && !then.Set(data, flags, &base), "a mesh that is made", seed);
    disc.Set(data, cBgW::MOVE_BG_e, &base), oldDisc.Set(data, cBgW::MOVE_BG_e, &base);
    Fan fan{&now, &disc, int(r.below(3)), 0};
    OldFan old{&then, &oldDisc, fan.field_0xad4, 0};
    const s16 top = l_max_rotspeed[fan.field_0xad4];
    bool wind = r.below(2);
    unsigned still = 0;
    for (unsigned tick = 0; tick < ticks; tick++) {
        l_checks.slot = int(r.below(256));
        if (r.below(90) == 0) wind = !wind;
        fan.field_0xacc = old.field_0xacc = s16(std::min(std::max(fan.field_0xacc + (wind ? top / 40 : -top / 40), 0), int(top)));
        // The base is the matrix of the tick before (Execute sets it after the move); now and then
        // a mesh that stands still or only slides, a stop without a turn, a table asked to flush.
        const unsigned kind = r.below(12);
        if (still) {
            still--;
        } else if (r.below(300) == 0) {
            still = 1 + r.below(100);
        } else if (kind == 0) {
            at.x += f32(r.below(100)) - 50, at.y += f32(r.below(100)) * 0.25f;
            base[0][3] = at.x, base[1][3] = at.y;
        } else {
            angle += f32(fan.field_0xacc) * 9.58738e-5f;
            turnOf(base, r, angle, at, r.below(50) == 0);
        }
        if (r.below(150) == 0) {
            const u8 flush = u8(r.below(2) * 8);
            now.field_0x91 = u8((now.field_0x91 & ~8) | flush), then.field_0x91 = u8((then.field_0x91 & ~8) | flush);
        }
        if (r.below(200) == 0) r.below(2) ? (now.SetNoCalcVtx(), then.SetNoCalcVtx()) : (now.ClrNoCalcVtx(), then.ClrNoCalcVtx());
        const u8 behind = now.mTablesBehind;
        const unsigned long long before = noted;
        fan.step();
        const unsigned long long notes = noted - before;
        old.step();
        // The tick that gives a waiting mesh its slot may note one change more: the slot is new to every check then.
        const unsigned long long oldNotes = noted - before - notes;
        expect(notes == oldNotes || (behind && now.ChkUsed() && notes == oldNotes + 1), "the changes noted for a slot", seed, tick);
        expect(now.ChkUsed() == then.ChkUsed() && disc.ChkUsed() == oldDisc.ChkUsed(), "a slot", seed, tick);
        expect(std::memcmp(now.m_mtx, then.m_mtx, sizeof(Mtx)) == 0 && std::memcmp(now.m_inv_mtx, then.m_inv_mtx, sizeof(Mtx)) == 0, "a matrix", seed, tick);
        expect(now.mMoveCounter == then.mMoveCounter && now.mNeedsFullTransform == then.mNeedsFullTransform, "the counter", seed, tick);
        expect(now.m_flags == then.m_flags && now.mFlags == then.mFlags, "a flag", seed, tick);
        expect(!(now.ChkUsed() && now.mTablesBehind), "a mesh in the checks with old tables", seed, tick);
        for (const dBgW* mesh : {&now, &then, &disc, &oldDisc}) {
            const Box box = rootBox(mesh);
            expect(!mesh->ChkUsed() || std::memcmp(&listed[mesh], &box, sizeof(box)) == 0, "the box in the list of the checks", seed, tick);
        }
        if (!now.mTablesBehind) compare(now, then, seed, tick);
        totals.ticks++;
        totals.registered += now.ChkUsed();
        totals.waited += now.mTablesBehind;
        totals.caught += behind && !now.mTablesBehind;
    }
    now.CatchUpTables();
    compare(now, then, seed, ticks);
    expect(std::memcmp(now.m_mtx, then.m_mtx, sizeof(Mtx)) == 0 && now.pm_base == &base, "the matrix after the last tables", seed);
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    for (int i = 2; i < argc; i++) {
        const std::vector<u8> file = loadFile(argv[i]);
        for (unsigned seed = 1; seed <= 20; seed++) {
            Random r(seed);
            spin(r, seed, file, 900);
        }
        std::printf("%s: %zu bytes, %d differences\n", argv[i], file.size(), failures);
    }
    for (unsigned seed = 1; seed <= runs; seed++) {
        Random r(seed);
        MeshMaker make(r);
        spin(r, seed, make.dzb(), 600);
    }
    expect(totals.waited > totals.ticks / 5 && totals.caught > runs && totals.registered > totals.ticks / 10, "a world with every way of moving", 0,
           (long long)totals.waited, (long long)totals.caught);
    std::printf("blades: %u meshes, %llu ticks, %llu with a slot, tables left for later on %llu, caught up %llu times, %d differences\n", runs,
                totals.ticks, totals.registered, totals.waited, totals.caught, failures);
    return failures != 0;
}
