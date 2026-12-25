/**
 * f_pc_executor.cpp
 * Framework - Process Executor
 */

#if defined(DUSK_TARGET_3DS)
#include "../../platforms/3ds/runtime/gx_profile.hpp"
#include "../../platforms/3ds/runtime/clock.hpp"
#include "../../platforms/3ds/runtime/perf_features.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
#include "../../platforms/3ds/native/game_draw_api.hpp"
#include "../../platforms/3ds/runtime/logic_trial.hpp"
#endif
#endif
#include "f_pc/f_pc_executor.h"
#include "f_pc/f_pc_leaf.h"
#include "f_pc/f_pc_line.h"
#include "f_pc/f_pc_debug_sv.h"
#include "f_pc/f_pc_manager.h"
#include "f_pc/f_pc_node.h"
#include "f_pc/f_pc_pause.h"
#include "f_pc/f_pc_searcher.h"
#if defined(DUSK_TARGET_3DS)
#include "d/d_native_logic.h"
#include <type_traits>
#include "f_pc/f_pc_id_index.h"
#include "f_op/f_op_actor.h"
#include "f_op/f_op_actor_tag.h"
#include <dolphin/os.h>
#include <dolphin/ppc_math.h>
#include <dolphin/gd/GDBase.h>
#include <cstdio>
#include <cstring>

void dBgS_NativeReportChanges(f32 perPicture);
void dBgS_Acch_NativeReportSkip(f32 perPicture);
void daPy_NativeAnmCacheReport(f32 perPicture);
void dNativeJoints_Report();

namespace dNativeLogic {

Census census;
bool g_split;
#if defined(DUSK_GAME_DIAGNOSTICS)
unsigned char g_slotBoxes = On, g_jointWalk = On, g_drawValues = On, g_actorLights = On, g_poseWork = On;
#endif

namespace {
Config l_config;
// The rules as the session started (switchRule puts them back).
Config l_boot;
bool l_configRead;
unsigned l_pictures;

struct OtherJudge {
    void* judge;
    void* caller;
    unsigned calls, nodes;
    unsigned long long ticks;
};
OtherJudge l_otherJudges[24];
// fpcEx_Search (fpcM_Search: every process of every layer) by judge function.
OtherJudge l_processJudges[32];

// Per-profile census (package logic 2026-12-03): execute time less the
// processes executed inside it, and joint calc time, on drawn [1] and undrawn
// [0] ticks; calcs made in a draw method apart. Ticks of the system clock.
struct ProfileStat {
    s16 prof;
    bool used;
    unsigned exec[2], calc[2], calcInDraw, culled;
    unsigned execCalls[2], calcCalls[2], culledCalls;
};
enum { kProfileStats = 96 };
ProfileStat l_profiles[kProfileStats];
unsigned l_profilesRefused;
unsigned long long l_childTicks;

ProfileStat* profileStat(int prof) {
    if (prof < 0) {
        return NULL;
    }
    // Open addressing on the profile id.
    unsigned slot = (unsigned(prof) * 2654435761u) % kProfileStats;
    for (int probe = 0; probe < kProfileStats; probe++, slot = (slot + 1) % kProfileStats) {
        ProfileStat& e = l_profiles[slot];
        if (e.used && e.prof == prof) {
            return &e;
        }
        if (!e.used) {
            e = ProfileStat();
            e.used = true;
            e.prof = s16(prof);
            return &e;
        }
    }
    l_profilesRefused++;
    return NULL;
}

OtherJudge* judgeEntry(OtherJudge* table, unsigned size, void* judge) {
    for (unsigned i = 0; i < size; i++) {
        OtherJudge& entry = table[i];
        if (entry.judge == judge || entry.judge == NULL) {
            entry.judge = judge;
            return &entry;
        }
    }
    return NULL;
}

float toMs(unsigned long long ticks) {
    return float(ticks * 1000.0 / dusk::native::nativeTickFrequency);
}
}  // namespace

void reportLine(const char* text) {
    const int limit = 220;
    int length = int(std::strlen(text));
    bool first = true;
    while (length > 0) {
        int take = length;
        if (take > limit) {
            take = limit;
            while (take > limit / 2 && text[take] != ' ') take--;
        }
        OSReport("%s%.*s\n", first ? "" : "Native logic (cont.):", take, text);
        text += take;
        length -= take;
        first = false;
    }
}

bool g_timing;
bool g_tickDraws = true;
void* g_execProcess;
SectionTimes sections;

void beginTick(bool draws, bool profiled) {
    g_tickDraws = draws;
    g_timing = profiled || config().profileCensus;
    if (g_timing) {
        sections.timedTicks[draws]++;
    }
}

void countOtherJudge(void* judge, unsigned nodes, unsigned long long ticks) {
    if (!l_config.census) {
        return;
    }
    census.actorOther++;
    census.actorNodesOther += nodes;
    if (OtherJudge* entry = judgeEntry(l_otherJudges, 24, judge)) {
        entry->calls++;
        entry->nodes += nodes;
        entry->ticks += ticks;
    }
}

void countProcessJudge(void* judge, void* caller, unsigned nodes, unsigned long long ticks) {
    if (!l_config.census) {
        return;
    }
    if (OtherJudge* entry = judgeEntry(l_processJudges, 32, judge)) {
        if (entry->caller == NULL) {
            entry->caller = caller;
        }
        entry->calls++;
        entry->nodes += nodes;
        entry->ticks += ticks;
    }
}

int timedExecute(void* process) {
    base_process_class* proc = (base_process_class*)process;
    ProfileStat* stat = profileStat(proc->profname);
    const unsigned long long outerChild = l_childTicks;
    l_childTicks = 0;
    const unsigned long long start = hotClock();
    const int ret = fpcBs_Execute(proc);
    const unsigned long long elapsed = hotClock() - start;
    const unsigned long long own = elapsed - (l_childTicks < elapsed ? l_childTicks : elapsed);
    if (stat != NULL) {
        stat->exec[g_tickDraws] += unsigned(own);
        stat->execCalls[g_tickDraws]++;
    }
    l_childTicks = outerChild + elapsed;
    return ret;
}

void noteCulledExecute(int prof, unsigned long long ticks) {
    if (ProfileStat* stat = profileStat(prof)) {
        stat->culled += unsigned(ticks);
        stat->culledCalls++;
    }
}

void noteCalc(unsigned long long ticks) {
    sections.ticks[g_tickDraws][secCalc] += ticks;
    sections.calls[g_tickDraws][secCalc]++;
    ProfileStat* stat = NULL;
    bool inDraw = false;
    if (g_execProcess != NULL) {
        stat = profileStat(((base_process_class*)g_execProcess)->profname);
    } else if (dusk::native::gxEntryOwner != 0) {
        stat = profileStat(int(dusk::native::gxEntryOwner) - 1);
        inDraw = true;
    }
    if (stat == NULL) {
        return;
    }
    if (inDraw) {
        stat->calcInDraw += unsigned(ticks);
    } else {
        stat->calc[g_tickDraws] += unsigned(ticks);
        stat->calcCalls[g_tickDraws]++;
    }
}

const Config& config() {
    if (!l_configRead) {
        l_configRead = true;
        int refused = 0;
        bool present = false;
        if (FILE* file = std::fopen("sdmc:/3ds/zeldatp/logic.txt", "rb")) {
            char text[256] = {};
            (void)std::fread(text, 1, sizeof(text) - 1, file);
            std::fclose(file);
            present = true;
            refused = parseConfig(text, l_config);
        }
        l_boot = l_config;
        g_split = l_config.split;
#if defined(DUSK_GAME_DIAGNOSTICS)
        g_slotBoxes = l_config.slotBoxes;
        g_jointWalk = l_config.jointWalk;
        g_drawValues = l_config.drawValues;
        g_actorLights = l_config.actorLights;
        g_poseWork = l_config.poseWork;
#endif
        dusk_native_frsqrte_mode = l_config.frsqrte;
        dusk_native_fmaf_mode = l_config.fmaf;
        dusk_native_rnd_mode = l_config.rnd;
#if !defined(DUSK_PICA_GAME_DRAW)
        // GD list writer switches (the translator's display-list library).
        dusk_native_gd_bytewise = l_config.gdWrite == Off;
        dusk_native_tls_cache = l_config.tlsCache;
        if (l_config.tlsCache) OSReport("Native TLS cache: enabled (logic.txt tlscache=1)\n");
#endif
        static const char* const names[3] = {"off", "on", "verify"};
        char line[1024];
        std::snprintf(line, sizeof(line), "Native logic procindex=%s actorindex=%s envelope=%s frsqrte=%s fmaf=%s rnd=%s kytag12=%s mistlane=%s "
                 "ccpre=%s ccbox=%s chainrest=%s shoprest=%s weeds=%s lines=%s snowlane=%s snowdraw=%s fishhook=%s doorevents=%s crrskip=%s gdwrite=%s drawcalc=%s anmcache=%s anmheap=%s calcwait=%s rdjoints=%s crowd=%s census=%s split=%s "
                 "jointmask=%s culljoints=%s restdeco=%s pcensus=%s tobylist=%s namesearch=%s slotboxes=%s bgwait=%s jointwalk=%s drawvalues=%s actorlights=%s posework=%s hiddenmidna=%s objrest=%s nodrawtick=%s rodground=%s farrest=%s%s%s (SD switch logic.txt: none, verify, key=0|1|2)",
                 names[l_config.procIndex], names[l_config.actorIndex], names[l_config.envelope],
                 names[l_config.frsqrte], names[l_config.fmaf], names[l_config.rnd],
                 names[l_config.kytag12], names[l_config.mistLane], names[l_config.ccPre], names[l_config.ccBox], names[l_config.chainRest], names[l_config.shopRest], names[l_config.weeds], names[l_config.lines], names[l_config.snowLane], names[l_config.snowDraw], names[l_config.fishHook], names[l_config.doorEvents], names[l_config.crrSkip], names[l_config.gdWrite],
                 names[l_config.drawCalc], names[l_config.anmCache], names[l_config.anmHeap],
                 names[l_config.calcWait], names[l_config.rdJoints],
                 l_config.crowdVerify == Verify ? "verify" : "features",
                 l_config.census ? "on" : "off",
                 l_config.split ? "on" : "off",
                 names[l_config.jointMask], names[l_config.cullJoints], names[l_config.restDeco], l_config.profileCensus ? "on" : "off",
                 names[l_config.tobyList], names[l_config.nameSearch], names[l_config.slotBoxes], names[l_config.bgWait != Off], names[l_config.jointWalk != Off], names[l_config.drawValues != Off], names[l_config.actorLights], names[l_config.poseWork], names[l_config.hiddenMidna], names[l_config.objRest], names[l_config.noDrawTick], names[l_config.rodGround], names[l_config.farRest], present ? "" : "; no logic.txt", refused ? "; words refused in logic.txt" : "");
        reportLine(line);
    }
    return l_config;
}

bool switchRule(const char* name, bool flipped) {
    config();
    // The bytes the rule owns: those its key sets to 0 and to 1 differently
    // (Config is compared byte by byte, so fields added later need no change).
    static_assert(std::is_trivially_copyable<Config>::value, "switchRule compares Config byte by byte");
    char word[40];
    Config off = l_boot, on = l_boot;
    if (std::snprintf(word, sizeof(word), "%s=0", name) >= int(sizeof(word)) || parseConfig(word, off)) {
        return false;
    }
    std::snprintf(word, sizeof(word), "%s=1", name);
    if (parseConfig(word, on)) {
        return false;
    }
    const auto* a = reinterpret_cast<const unsigned char*>(&off);
    const auto* b = reinterpret_cast<const unsigned char*>(&on);
    const auto* boot = reinterpret_cast<const unsigned char*>(&l_boot);
    auto* now = reinterpret_cast<unsigned char*>(&l_config);
    bool owned = false;
    for (unsigned i = 0; i < sizeof(Config); ++i) {
        if (a[i] == b[i]) {
            continue;
        }
        owned = true;
        // Flipped: the key's other value (a rule in verify mode goes off).
        now[i] = !flipped ? boot[i] : boot[i] == a[i] ? b[i] : a[i];
    }
    g_split = l_config.split;
#if defined(DUSK_GAME_DIAGNOSTICS)
    g_slotBoxes = l_config.slotBoxes;
    g_jointWalk = l_config.jointWalk;
    g_drawValues = l_config.drawValues;
    g_actorLights = l_config.actorLights;
    g_poseWork = l_config.poseWork;
#endif
    dusk_native_frsqrte_mode = l_config.frsqrte;
    dusk_native_fmaf_mode = l_config.fmaf;
    dusk_native_rnd_mode = l_config.rnd;
#if !defined(DUSK_PICA_GAME_DRAW)
    dusk_native_gd_bytewise = l_config.gdWrite == Off;
#endif
    return owned;
}

namespace {
struct HotEntry {
    const char* tag;
    int id;
    unsigned long long ticks;
    unsigned calls;
};
HotEntry l_hot[48];
unsigned l_hotDropped;
void reportHot(float n) {
    HotEntry* order[48];
    unsigned count = 0;
    for (HotEntry& e : l_hot) {
        if (e.tag != NULL) order[count++] = &e;
    }
    for (unsigned i = 1; i < count; i++) {
        for (unsigned j = i; j > 0 && order[j]->ticks > order[j - 1]->ticks; j--) {
            HotEntry* t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
    }
    if (count != 0) {
        char line[512];
        int at = std::snprintf(line, sizeof(line), "Native logic hot, ms per picture (calls):");
        for (unsigned i = 0; i < count && i < 10 && at < int(sizeof(line)) - 48; i++) {
            at += std::snprintf(line + at, sizeof(line) - at, " %s#%d %.3f (%.1f)", order[i]->tag, order[i]->id,
                                order[i]->ticks * 1000.0 / dusk::native::nativeTickFrequency * n,
                                order[i]->calls * n);
        }
        OSReport("%s%s\n", line, l_hotDropped ? " (table full)" : "");
    }
    for (HotEntry& e : l_hot) e = HotEntry{};
    l_hotDropped = 0;
}
}  // namespace

unsigned long long hotClock() {
    return dusk::native::gxProfileTick();
}

void noteHot(const char* tag, int id, unsigned long long ticks) {
    if (!l_config.census) {
        return;
    }
    for (HotEntry& e : l_hot) {
        if (e.tag == tag && e.id == id) {
            e.ticks += ticks;
            e.calls++;
            return;
        }
        if (e.tag == NULL) {
            e = HotEntry{tag, id, ticks, 1};
            return;
        }
    }
    l_hotDropped++;
}

namespace {
// Package logic: the section timers, the per-profile census and
// the rules jointmask and restdeco, then everything is cleared.
void reportSections(float n) {
    const Census& c = census;
    const SectionTimes& t = sections;
    static const char* const names[secCount] = {"particle3D", "particle2D", "bgMove", "ccMove", "audio",
                                                "audioLock", "procSearch", "actorSearch", "calc"};
    {
        char line[512];
        int at = std::snprintf(line, sizeof(line),
                               "Native logic sections, timed ticks drawn %u undrawn %u; ms per tick drawn/undrawn (calls per tick):",
                               t.timedTicks[1], t.timedTicks[0]);
        for (int s = 0; s < secCount && at < int(sizeof(line)) - 64; s++) {
            const float d = t.timedTicks[1] ? toMs(t.ticks[1][s]) / t.timedTicks[1] : 0.0f;
            const float u = t.timedTicks[0] ? toMs(t.ticks[0][s]) / t.timedTicks[0] : 0.0f;
            const float dc = t.timedTicks[1] ? float(t.calls[1][s]) / t.timedTicks[1] : 0.0f;
            const float uc = t.timedTicks[0] ? float(t.calls[0][s]) / t.timedTicks[0] : 0.0f;
            at += std::snprintf(line + at, sizeof(line) - at, " %s %.3f/%.3f (%.1f/%.1f)", names[s], d, u, dc, uc);
        }
        reportLine(line);
    }
    {
        // Profiles by execute time per tick (drawn and undrawn weighted by
        // their counts): id=exec drawn/undrawn, of which calc drawn/undrawn,
        // calc in its draw method (ms per timed tick), executes per tick.
        ProfileStat* order[kProfileStats];
        unsigned count = 0;
        for (ProfileStat& e : l_profiles) {
            if (e.used && (e.execCalls[0] || e.execCalls[1] || e.calcInDraw)) order[count++] = &e;
        }
        for (unsigned i = 1; i < count; i++) {
            for (unsigned j = i; j > 0 && unsigned(order[j]->exec[0] + order[j]->exec[1] + order[j]->calcInDraw) >
                                              unsigned(order[j - 1]->exec[0] + order[j - 1]->exec[1] + order[j - 1]->calcInDraw);
                 j--) {
                ProfileStat* tmp = order[j];
                order[j] = order[j - 1];
                order[j - 1] = tmp;
            }
        }
        const float dd = t.timedTicks[1] ? 1.0f / t.timedTicks[1] : 0.0f;
        const float uu = t.timedTicks[0] ? 1.0f / t.timedTicks[0] : 0.0f;
        unsigned printed = 0;
        for (unsigned line0 = 0; line0 < 3 && printed < count; line0++) {
            char line[512];
            int at = std::snprintf(line, sizeof(line),
                                   line0 == 0 ? "Native logic profiles, ms per timed tick (id=exec drawn/undrawn calc drawn/undrawn draw-calc culled x executes per tick drawn/undrawn culled):"
                                              : "Native logic profiles, more:");
            const float all = (t.timedTicks[0] + t.timedTicks[1]) ? 1.0f / (t.timedTicks[0] + t.timedTicks[1]) : 0.0f;
            for (; printed < count && printed < 36 && at < int(sizeof(line)) - 88; printed++) {
                const ProfileStat& e = *order[printed];
                at += std::snprintf(line + at, sizeof(line) - at, " %d=%.3f/%.3f %.3f/%.3f %.3f %.3f x%.1f/%.1f/%.1f",
                                    int(e.prof), toMs(e.exec[1]) * dd, toMs(e.exec[0]) * uu, toMs(e.calc[1]) * dd,
                                    toMs(e.calc[0]) * uu, toMs(e.calcInDraw) * dd, toMs(e.culled) * all,
                                    e.execCalls[1] * dd, e.execCalls[0] * uu, e.culledCalls * all);
            }
            reportLine(line);
        }
        if (l_profilesRefused) OSReport("Native logic profiles: table full, %u refused\n", l_profilesRefused);
    }
    char jm[640];
    std::snprintf(jm, sizeof(jm),
             "Native logic jointmask, per picture: asked %.1f, off %.1f blend %.1f shape %.1f size %.1f event %.1f "
             "banned %.1f, learn %.1f served %.1f verify %.1f; joints made %.1f left %.1f; whole calcs owed: read %.2f "
             "draw %.2f pose %.2f lost %.2f; verify checks %u mismatches %u, reads outside %u, draw calcs %u/%u",
             c.jmAsked * n, c.jmOff * n, c.jmBlend * n, c.jmShape * n, c.jmSize * n, c.jmEvent * n, c.jmBanned * n,
             c.jmLearn * n, c.jmServed * n, c.jmVerify * n, c.jmJointsMade * n, c.jmJointsLeft * n, c.jmLateRead * n,
             c.jmCatchDraw * n, c.jmPoseKept * n, c.jmLost * n, c.jmChecks, c.jmMismatches, c.jmReadMismatches,
             c.jmCatchChecks, c.jmCatchMismatches);
    reportLine(jm);
    if (l_config.cullJoints != Off) {
        OSReport("Native logic culljoints, per picture: asked %.1f, learn %.1f served %.1f verify %.1f; whole calcs "
                 "owed: draw %.2f read %.2f old %.2f (logic.txt culljoints=%d; also counted in the jointmask line)\n",
                 c.cjAsked * n, c.cjLearn * n, c.cjServed * n, c.cjVerify * n, c.cjCatchDraw * n, c.cjCatchRead * n,
                 c.cjOld * n, int(l_config.cullJoints));
    }
    OSReport("Native logic hiddenmidna, per picture: ticks nothing showed her %.2f; draws that found her parts unplaced %u "
             "(logic.txt hiddenmidna=%d; her joints count in the jointmask line)\n",
             c.midnaHidden * n, c.midnaParts, int(l_config.hiddenMidna));
    dNativeJoints_Report();
    if (l_config.farRest != Off) {
        OSReport("Native logic farrest, per picture: executes of reviewed profiles not drawn %.1f, allowed to rest %.1f, "
                 "rested %.1f (logic.txt farrest=%d: 1 rests, 2 counts only; not exact)\n",
                 c.farRestAsked * n, c.farRestWould * n, c.farRestRested * n, int(l_config.farRest));
    }
    if (l_config.rodGround != Off) {
        OSReport("Native logic rodground, per picture: fishing line ground queries %.1f, answered from the tick before "
                 "%.1f; line passes whose kept answers a collision change dropped %.2f; verify checks %u mismatches %u "
                 "(logic.txt rodground=%d)\n",
                 c.rodPoints * n, c.rodServed * n, c.rodWorld * n, c.rodChecks, c.rodMismatches, int(l_config.rodGround));
    }
    OSReport("Native logic restdeco, per picture: mane updates of shadow beasts not drawn %.1f, rested %.1f; verify "
             "checks %u mismatches %u (logic.txt restdeco=%d)\n",
             c.decoCandidates * n, c.decoRested * n, c.decoChecks, c.decoMismatches, int(l_config.restDeco));
    OSReport("Native logic tobylist, per picture: lists %.1f, searches served %.1f, walked (list full) %.1f; verify "
             "checks %u mismatches %u (logic.txt tobylist=%d)\n",
             c.tobyLists * n, c.tobyServed * n, c.tobyFull * n, c.tobyChecks, c.tobyMismatches, int(l_config.tobyList));
    OSReport("Native logic namesearch, per picture: searches by name %.1f, lists made %.2f; verify checks %u "
             "mismatches %u (logic.txt namesearch=%d)\n",
             c.searchNamed * n, c.namedLists * n, c.namedChecks, c.namedMismatches, int(l_config.nameSearch));
    OSReport("Native logic slotboxes, per picture: objects the collision walks stopped at %.1f of %.0f registered; "
             "verify checks %u mismatches %u (logic.txt slotboxes=%d)\n",
             c.bgMet * n,
             (c.bgScanned[0] + c.bgScanned[1] + c.bgScanned[2] + c.bgScanned[3] + c.bgScanned[4] + c.bgScanned[5]) * n,
             c.boxChecks, c.boxMismatches, int(l_config.slotBoxes));
    OSReport("Native logic actorlights, per picture: calls for an actor's lights %.1f, of the actor of the call before "
             "%.1f, served by a kept answer %.1f; verify checks %u mismatches %u (logic.txt actorlights=%d)\n",
             c.lightCalls * n, c.lightsAgain * n, c.lightsGiven * n, c.lightChecks, c.lightMismatches,
             int(l_config.actorLights));
#if defined(DUSK_GAME_DIAGNOSTICS)
    OSReport("Native logic posework, per picture: joints sampled the short way %.0f, the former way %.1f, quaternions made "
             "for a blend %.1f; verify checks %u mismatches %u (logic.txt posework=%d)\n",
             c.poseShort * n, c.poseFormer * n, c.poseQuats * n, c.poseChecks, c.poseMismatches, int(l_config.poseWork));
#endif
    if (c.noDrawPasses) {
        OSReport("Native logic nodrawtick, per picture: undrawn-tick passes %.2f, actors tested %.1f, condition set %.2f "
                 "cleared %.2f, one-tick statuses %.2f (logic.txt nodrawtick=%d: 1 written, 2 counted only)\n",
                 c.noDrawPasses * n, c.noDrawActors * n, c.noDrawSet * n, c.noDrawCleared * n, c.noDrawStatus * n,
                 int(l_config.noDrawTick));
    }
    sections = SectionTimes{};
    for (ProfileStat& e : l_profiles) e = ProfileStat{};
    l_profilesRefused = 0;
}
}  // namespace

void endPicture() {
    census.ticks++;
    if (g_timing) census.timedPictures++;
    if (!config().census || ++l_pictures < 300) {
        return;
    }
    const Census& c = census;
    const float n = 1.0f / c.ticks;
    unsigned live = 0, peak = 0, broken = 0;
    fpcIdIdx_State(&live, &peak, &broken);
    OSReport("Native logic, last %u pictures, per picture: searches by id %.1f (table %.1f, none found "
             "%.1f) by judge %.1f actor list %.1f create list %.1f, nodes walked %.1f; id table live=%u "
             "peak=%u stopped=%u; verify checks %u mismatches %u\n",
             l_pictures, c.searchById * n, c.searchByIdIndexed * n, c.searchByIdMissing * n,
             c.searchByJudge * n, c.actorListJudge * n, c.createListJudge * n, c.nodesVisited * n, live,
             peak, broken, c.verifyChecks, c.verifyMismatches);
    unsigned actorLive = 0, actorPeak = 0, actorStopped = 0;
    fopAcTg_IndexState(&actorLive, &actorPeak, &actorStopped);
    OSReport("Native logic actor list, per picture: by id %.1f (table %.1f, walked nodes %.1f) by name "
             "%.1f (table %.1f, walked nodes %.1f) other judges %.1f (nodes %.1f); actor table live=%u "
             "peak=%u stopped=%u; verify checks %u mismatches %u\n",
             c.actorById * n, c.actorByIdIndexed * n, c.actorNodesById * n, c.actorByName * n,
             c.actorByNameIndexed * n, c.actorNodesByName * n, c.actorOther * n, c.actorNodesOther * n,
             actorLive, actorPeak, actorStopped, c.actorVerifyChecks, c.actorVerifyMismatches);
    {
        // The other judges, most nodes first (addr2line the addresses): calls
        // and nodes per picture, ms per timed picture. Then the same for
        // fpcEx_Search (every process), with the first caller seen.
        const float perTimed = c.timedPictures ? 1.0f / c.timedPictures : 0.0f;
        for (int table = 0; table < 2; table++) {
            OtherJudge* entries = table == 0 ? l_otherJudges : l_processJudges;
            const unsigned size = table == 0 ? 24u : 32u;
            char line[480];
            int at = std::snprintf(line, sizeof(line),
                                   table == 0 ? "Native logic other actor judges (calls/nodes per picture, ms per timed picture):"
                                              : "Native logic process judges (judge@caller=calls/nodes per picture, ms per timed picture):");
            for (int rank = 0; rank < 10 && at < int(sizeof(line)) - 56; rank++) {
                OtherJudge* best = NULL;
                for (unsigned i = 0; i < size; i++) {
                    OtherJudge& entry = entries[i];
                    if (entry.judge != NULL && entry.calls != 0 && (best == NULL || entry.nodes > best->nodes)) {
                        best = &entry;
                    }
                }
                if (best == NULL) {
                    break;
                }
                if (table == 0) {
                    at += std::snprintf(line + at, sizeof(line) - at, " %p=%.1f/%.0f/%.3f", best->judge,
                                        best->calls * n, best->nodes * n, toMs(best->ticks) * perTimed);
                } else {
                    at += std::snprintf(line + at, sizeof(line) - at, " %p@%p=%.1f/%.0f/%.3f", best->judge,
                                        best->caller, best->calls * n, best->nodes * n,
                                        toMs(best->ticks) * perTimed);
                }
                best->calls = 0;
            }
            reportLine(line);
            for (unsigned i = 0; i < size; i++) {
                entries[i] = OtherJudge{};
            }
        }
    }
    OSReport("Native logic math, per picture: random numbers %.1f; mist ticks %u particles %.1f; "
             "verify math checks %u mismatches %u, mist checks %u mismatches %u\n",
             c.rndCalls * n, c.kytagTicks, c.kytagParticles * n, dusk_native_math_checks,
             dusk_native_math_mismatches, c.kytagChecks, c.kytagMismatches);
    if (c.kytagTicks != 0) {
        OSReport("Native logic mistlane, per picture: particles taken in runs %.1f of %.1f; verify checks %u "
                 "mismatches %u\n",
                 c.mistTaken * n, c.kytagParticles * n, c.mistChecks, c.mistMismatches);
    }
    dusk_native_math_checks = dusk_native_math_mismatches = 0;
    OSReport("Native logic collision, per picture: kcl calls/triangles line %.1f/%.0f gnd %.1f/%.0f "
             "wallSort %.1f/%.0f wall %.1f/%.0f roof %.1f/%.0f spl %.1f/%.0f, corner rebuilds %.0f; "
             "collider pairs co %.0f (area %.0f, tested %.0f) at-tg %.0f (area %.0f, tested %.0f); "
             "joints %.0f\n",
             c.kclCalls[0] * n, c.kclPrisms[0] * n, c.kclCalls[1] * n, c.kclPrisms[1] * n,
             c.kclCalls[2] * n, c.kclPrisms[2] * n, c.kclCalls[3] * n, c.kclPrisms[3] * n,
             c.kclCalls[4] * n, c.kclPrisms[4] * n, c.kclCalls[5] * n, c.kclPrisms[5] * n,
             c.kclTriPnt * n, c.ccCoPairs * n, c.ccCoArea * n, c.ccCoShape * n, c.ccAtTgPairs * n,
             c.ccAtTgArea * n, c.ccAtTgShape * n, c.j3dJoints * n);
    OSReport("Native logic collision objects, per picture: walks/slots line %.1f/%.0f gnd %.1f/%.0f wall "
             "%.1f/%.0f roof %.1f/%.0f spl %.1f/%.0f other %.1f/%.0f; push pairs hit %.1f, pre-check left out %.1f "
             "(verify checks %u mismatches %u)\n",
             c.bgWalks[0] * n, c.bgScanned[0] * n, c.bgWalks[1] * n, c.bgScanned[1] * n,
             c.bgWalks[2] * n, c.bgScanned[2] * n, c.bgWalks[3] * n, c.bgScanned[3] * n,
             c.bgWalks[4] * n, c.bgScanned[4] * n, c.bgWalks[5] * n, c.bgScanned[5] * n,
             c.ccCoHits * n, c.ccPreSkipped * n, c.ccPreChecks, c.ccPreMismatches);
    if (l_config.ccBox == Verify) {
        OSReport("Native logic ccbox: verify checks %u (pushes) mismatches %u\n", c.ccCoHits, c.ccBoxMismatches);
    }
    if (c.chainTicks != 0) {
        OSReport("Native logic chainrest, per picture: door chains at rest %.1f of %.1f; verify checks %u mismatches %u\n",
                 c.chainRests * n, c.chainTicks * n, c.chainChecks, c.chainMismatches);
    }
    if (c.objTicks != 0) {
        OSReport("Native logic objrest, per picture: pots, boxes, barrels and skulls at rest %.1f of %.1f; verify checks %u mismatches %u\n",
                 c.objRests * n, c.objTicks * n, c.objChecks, c.objMismatches);
    }
    if (c.shopGroups != 0) {
        OSReport("Native logic shoprest, per picture: groups of the fishing shop at rest %.1f of %.1f; verify checks %u mismatches %u\n",
                 c.shopRests * n, c.shopGroups * n, c.shopChecks, c.shopMismatches);
    }
    if (c.weedTicks != 0) {
        OSReport("Native logic weeds, per picture: ticks %.1f, links that asked the functions %.1f; verify checks %u mismatches %u\n",
                 c.weedTicks * n, c.weedLeans * n, c.weedChecks, c.weedMismatches);
    }
    if (c.lineMaterials != 0) {
        OSReport("Native logic lines, per picture: line materials %.1f, points %.1f; verify checks %u mismatches %u\n",
                 c.lineMaterials * n, c.linePoints * n, c.lineChecks, c.lineMismatches);
    }
    if (c.snowFlakes != 0) {
        OSReport("Native logic snowlane, per picture: flakes taken in runs %.1f of %.1f; verify checks %u mismatches %u\n",
                 c.snowTaken * n, c.snowFlakes * n, c.snowChecks, c.snowMismatches);
    }
    if (c.flakesDrawn != 0 || c.flakeChecks != 0) {
        OSReport("Native logic snowdraw, per picture: flakes %.1f, quads of them drawn %.1f; verify checks %u mismatches %u\n",
                 c.flakesDrawn * n, c.flakeQuads * n, c.flakeChecks, c.flakeMismatches);
    }
    if (c.fishAsks != 0) {
        OSReport("Native logic fishhook, per picture: fish that asked for one on a hook %.1f, answered at once %.1f; verify checks %u mismatches %u\n",
                 c.fishAsks * n, c.fishNone * n, c.fishChecks, c.fishMismatches);
    }
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
    if (const auto k = dusk::pica::game::takeKeptDraws(); k.draws != 0) {
        OSReport("Native kept draws: %u draws, %u by the short way, %u states, %u rows, %u rests; verify checks %u mismatches %u\n",
                 k.draws, k.quick, k.states, k.rows, k.rests, k.checks, k.wrong);
    }
    {
        namespace trials = dusk::native::logic_trial;
        OSReport("Native logic attention/layers: asked %u/%u, short way %u/%u, verified %u/%u, mismatches %u/%u\n",
                 trials::attention.visited.load(), trials::layers.visited.load(), trials::attention.proposed.load(),
                 trials::layers.proposed.load(), trials::attention.verified.load(), trials::layers.verified.load(),
                 trials::attention.wrong.load(), trials::layers.wrong.load());
    }
#endif
    if (c.groupPairs) {
        OSReport("Native logic atgroups: pairs %u, passed over %u, verify mismatches %u\n",
                 c.groupPairs, c.groupPassedOver, c.groupWrong);
    }
    if (c.doorAsks != 0) {
        OSReport("Native logic doorevents, per picture: doors that asked for their events %.1f, answered with the last ones %.1f; verify checks %u mismatches %u\n",
                 c.doorAsks * n, c.doorKept * n, c.doorChecks, c.doorMismatches);
    }
    OSReport("Native logic crrskip, per picture: eligible %.1f same input and world %.1f skipped %.1f; "
             "collision object changes %.1f; verify checks %u mismatches %u\n",
             c.crrEligible * n, c.crrHits * n, c.crrSkipped * n, c.bgChanges * n, c.crrChecks,
             c.crrMismatches);
    dBgS_NativeReportChanges(n);
    dBgS_Acch_NativeReportSkip(n);
    OSReport("Native logic skin, per picture: models %.1f envelopes %.1f joint products %.1f; verify "
             "checks %u mismatches %u\n",
             c.envelopeModels * n, c.envelopeEntries * n, c.envelopeProducts * n, c.envelopeChecks,
             c.envelopeMismatches);
    OSReport("Native logic far, per picture: culled actors of the reviewed profiles %.1f, rested %.1f (features "
             "logic=%d)\n",
             c.farCandidates * n, c.farRested * n,
             int(dusk::native::features::on(dusk::native::features::Id::farLogic)));
    OSReport("Native logic crowd joints, per picture: made in execute %.1f, waited %.1f, made in draw %.1f, "
             "poses kept %.1f (features crowd=%d)\n",
             c.crowdMade * n - c.crowdMadeInDraw * n, c.crowdRested * n, c.crowdMadeInDraw * n,
             c.crowdPosesKept * n, int(dusk::native::features::on(dusk::native::features::Id::crowdJoints)));
    OSReport("Native logic drawcalc, per picture: face calcs left out of the execute %.1f, made in the draw "
             "method %.1f; verify checks %u mismatches %u\n",
             c.faceDeferred * n, c.faceMadeInDraw * n, c.faceChecks, c.faceMismatches);
    daPy_NativeAnmCacheReport(n);
    OSReport("Native logic calcwait, per picture: calcs of models with CPU-written arrays first after the painter "
             "%.1f (no wait), again %.1f (wait as before); verify checks %u mismatches %u\n",
             c.calcFirst * n, c.calcAgain * n, c.calcChecks, c.calcMismatches);
    OSReport("Native logic rdjoints, per picture: partial calcs %.1f, whole on undrawn ticks %.1f, poses kept %.2f, "
             "whole calcs owed to a draw %.2f; verify joints %u/%u poses %u/%u draw calcs %u/%u (checks/mismatches)\n",
             c.rdPartial * n, c.rdWhole * n, c.rdPoseKept * n, c.rdCatchUp * n, c.rdChecks, c.rdMismatches,
             c.rdPoseChecks, c.rdPoseMismatches, c.rdCatchChecks, c.rdCatchMismatches);
    if (l_config.crowdVerify == Verify) {
        OSReport("Native logic crowd joints verify, window: checks %u mismatches %u; eye estimates %u, error mean %.2f "
                 "max %.2f units\n",
                 c.crowdChecks, c.crowdMismatches, c.crowdEyeChecks,
                 c.crowdEyeChecks ? c.crowdEyeErrorSum / c.crowdEyeChecks : 0.0f, c.crowdEyeErrorMax);
    }
    reportSections(n);
    reportHot(n);
    census = Census{};
    l_pictures = 0;
}

}  // namespace dNativeLogic
#endif

#if defined(DUSK_TARGET_3DS)
static bool fpcEx_searchAllListed(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data, base_process_class** o_found);
#endif

base_process_class* fpcEx_Search(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data) {
#if defined(DUSK_TARGET_3DS)
    dNativeLogic::Census& census = dNativeLogic::census;
    census.searchByJudge++;
    // Census by judge function and caller (fpcM_Search is inline: the return
    // address is in the actor's code); timed on the timed pictures.
    const unsigned nodesBefore = census.nodesVisited;
    const bool timed = dNativeLogic::g_timing;
    const unsigned long long start = timed ? dNativeLogic::hotClock() : 0;
    base_process_class* found;
    if (!fpcEx_searchAllListed(i_judgeFunc, i_data, &found)) {
        found = (base_process_class*)fpcLyIt_AllJudge(i_judgeFunc, i_data);
    }
    const unsigned long long ticks = timed ? dNativeLogic::hotClock() - start : 0;
    if (timed) {
        dNativeLogic::sections.ticks[dNativeLogic::g_tickDraws][dNativeLogic::secProcSearch] += ticks;
        dNativeLogic::sections.calls[dNativeLogic::g_tickDraws][dNativeLogic::secProcSearch]++;
    }
    dNativeLogic::countProcessJudge((void*)i_judgeFunc, __builtin_return_address(0), census.nodesVisited - nodesBefore,
                                    ticks);
    return found;
#else
    return (base_process_class*)fpcLyIt_AllJudge(i_judgeFunc, i_data);
#endif
}

#if defined(DUSK_TARGET_3DS)
// Native New 3DS (logic.txt namesearch): the processes fpcLyIt_AllJudge visits,
// in its order, with their names, which are set at their birth and never
// change. Made again when a process or a layer has come or gone. Zora's Domain
// walked 224 processes 67 times a tick (2.1 ms) for bombs and arrows that were
// not there.
namespace {
enum { kListed = 512, kNameBits = 1024 };  // the most processes ever logged: 347
base_process_class* l_listed[kListed];
s16 l_listedName[kListed];
u32 l_nameListed[kNameBits / 32];  // one bit for every name in the list
unsigned l_listedNum;
u64 l_listedRevision = ~u64(0);

inline u32& nameWord(s16 i_name) {
    return l_nameListed[unsigned(i_name) % kNameBits / 32];
}

inline u32 nameBit(s16 i_name) {
    return 1u << (unsigned(i_name) % 32);
}

void* listProcess(void* i_proc, void*) {
    if (l_listedNum < kListed) {
        const s16 name = ((base_process_class*)i_proc)->name;
        l_listed[l_listedNum] = (base_process_class*)i_proc;
        l_listedName[l_listedNum] = name;
        nameWord(name) |= nameBit(name);
    }
    l_listedNum++;
    return NULL;
}

// Whether the list holds every process.
bool listProcesses() {
    const u64 revision = fpcLy_SearchRevision();
    if (l_listedRevision != revision) {
        l_listedRevision = revision;
        l_listedNum = 0;
        std::memset(l_nameListed, 0, sizeof(l_nameListed));
        fpcLyIt_AllJudge(listProcess, NULL);
        dNativeLogic::census.namedLists++;
    }
    return l_listedNum <= kListed;
}

base_process_class* searchListed(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data, const s16* i_names, int i_nameNum) {
    bool listed = false;
    for (int n = 0; n < i_nameNum; n++) {
        listed = listed || (nameWord(i_names[n]) & nameBit(i_names[n])) != 0;
    }
    for (unsigned i = 0; listed && i < l_listedNum; i++) {
        for (int n = 0; n < i_nameNum; n++) {
            if (l_listedName[i] == i_names[n]) {
                if (void* found = i_judgeFunc(l_listed[i], i_data)) {
                    return (base_process_class*)found;
                }
                break;
            }
        }
    }
    return NULL;
}

#if defined(DUSK_GAME_DIAGNOSTICS)
// Verify: the walk meets the listed processes, in their order, and no other.
void* compareListed(void* i_proc, void* i_at) {
    unsigned& at = *(unsigned*)i_at;
    if (at < kListed && (at >= l_listedNum || l_listed[at] != i_proc ||
                         l_listedName[at] != ((base_process_class*)i_proc)->name)) {
        dNativeLogic::census.namedMismatches++;
    }
    at++;
    return NULL;
}
#endif
}  // namespace

// fpcLyIt_AllJudge over the list above: the same processes in the same order,
// one loop beside the judge instead of six calls a process.
static bool fpcEx_searchAllListed(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data, base_process_class** o_found) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (dNativeLogic::config().nameSearch != dNativeLogic::On) {
        return false;
    }
#endif
    if (!listProcesses()) {
        return false;
    }
    void* found = NULL;
    unsigned i = 0;
    while (i < l_listedNum && found == NULL) {
        found = i_judgeFunc(l_listed[i++], i_data);
    }
    dNativeLogic::census.nodesVisited += i;
    *o_found = (base_process_class*)found;
    return true;
}

base_process_class* fpcEx_SearchNamed(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data, const s16* i_names,
                                      int i_nameNum) {
    dNativeLogic::census.searchNamed++;
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A play build has no switch: there the list always answers.
    const unsigned mode = dNativeLogic::config().nameSearch;
    if (mode == dNativeLogic::Verify) {
        unsigned at = 0;
        listProcesses();
        fpcLyIt_AllJudge(compareListed, &at);
        dNativeLogic::census.namedChecks++;
        dNativeLogic::census.namedMismatches += at != l_listedNum;
    }
    if (mode != dNativeLogic::On) {
        return fpcEx_Search(i_judgeFunc, i_data);
    }
#endif
    const bool timed = dNativeLogic::g_timing;
    const unsigned long long start = timed ? dNativeLogic::hotClock() : 0;
    if (!listProcesses()) {
        return fpcEx_Search(i_judgeFunc, i_data);
    }
    base_process_class* found = searchListed(i_judgeFunc, i_data, i_names, i_nameNum);
    if (timed) {
        dNativeLogic::sections.ticks[dNativeLogic::g_tickDraws][dNativeLogic::secProcSearch] +=
            dNativeLogic::hotClock() - start;
        dNativeLogic::sections.calls[dNativeLogic::g_tickDraws][dNativeLogic::secProcSearch]++;
    }
    return found;
}
#endif

base_process_class* fpcEx_SearchByID(fpc_ProcID i_id) {
    if (!(i_id == fpcM_UNK_PROCESS_ID_e || i_id == fpcM_ERROR_PROCESS_ID_e)) {
#if defined(DUSK_TARGET_3DS)
        dNativeLogic::Census& census = dNativeLogic::census;
        census.searchById++;
        const unsigned mode = dNativeLogic::config().procIndex;
        base_process_class* found;
        if (mode != dNativeLogic::Off && fpcIdIdx_Find(i_id, &found)) {
            census.searchByIdIndexed++;
            if (mode == dNativeLogic::Verify) {
                // The original walk, kept as the answer.
                base_process_class* walked =
                    (base_process_class*)fpcLyIt_AllJudge(fpcSch_JudgeByID, &i_id);
                census.verifyChecks++;
                if (walked != found) {
                    if (census.verifyMismatches++ < 8) {
                        OSReport("Native logic procindex mismatch: id=%u table=%p walk=%p\n", i_id,
                                 (void*)found, (void*)walked);
                    }
                    found = walked;
                }
            }
            if (found == NULL) {
                census.searchByIdMissing++;
            }
            return found;
        }
        return (base_process_class*)fpcLyIt_AllJudge(fpcSch_JudgeByID, &i_id);
#else
        return fpcEx_Search(fpcSch_JudgeByID, &i_id);
#endif
    }
    return NULL;
}

BOOL fpcEx_IsExist(fpc_ProcID i_id) {
    if (fpcEx_SearchByID(i_id) != NULL) {
        return TRUE;
    } else {
        return FALSE;
    }
}

int fpcEx_Execute(base_process_class* i_proc) {
    if (i_proc->state.init_state != 2 || fpcPause_IsEnable(i_proc, 1) == TRUE)
        return 0;

#if defined(DUSK_TARGET_3DS)
    dusk::native::GxProcessProfileScope processProfile(0, i_proc->profname);
    // The process whose execute runs: the joint calcs inside are charged to
    // it (census), and logic.txt jointmask keys its slots by its profile.
    void* const outerProcess = dNativeLogic::g_execProcess;
    dNativeLogic::g_execProcess = i_proc;
    const int ret = dNativeLogic::g_timing ? dNativeLogic::timedExecute(i_proc) : fpcBs_Execute(i_proc);
    dNativeLogic::g_execProcess = outerProcess;
    return ret;
#else
    return fpcBs_Execute(i_proc);
#endif
}

int fpcEx_ToLineQ(base_process_class* i_proc) {
    base_process_class* process = &i_proc->layer_tag.layer->process_node->base;

    if (i_proc->layer_tag.layer->layer_id == fpcLy_ROOT_e || cTg_IsUse(&process->line_tag_.base) == TRUE) {
        int var_r28 = i_proc->priority.current_info.list_id;
        if (fpcLnTg_ToQueue(&i_proc->line_tag_, var_r28) == 0) {
            fpcLyTg_QueueTo(&i_proc->layer_tag);
            return 0;
        }

#if DEBUG
        if (g_fpcDbSv_service[1] != NULL) {
            g_fpcDbSv_service[1](i_proc);
        }
#endif

        i_proc->state.init_state = 2;
        if (fpcBs_Is_JustOfType(g_fpcNd_type, i_proc->subtype)) {
            fpcLyIt_OnlyHere(&((process_node_class*)i_proc)->layer, (fpcLyIt_OnlyHereFunc)fpcEx_ToLineQ, i_proc);
        }

        return 1;
    }

    return 0;
}

int fpcEx_ExecuteQTo(base_process_class* i_proc) {
    if (fpcLyTg_QueueTo(&i_proc->layer_tag) == 1) {
        i_proc->state.init_state = 3;
        return 1;
    }
    
    return 0;
}

int fpcEx_ToExecuteQ(base_process_class* i_proc) {
    process_priority_class* priority = &i_proc->priority;
    if (fpcLyTg_ToQueue(&i_proc->layer_tag, priority->current_info.layer_id, priority->current_info.list_id, priority->current_info.list_priority) == 1) {
        fpcEx_ToLineQ(i_proc);
        return 1;
    }
    
    return 0;
}

void fpcEx_Handler(fpcLnIt_QueueFunc i_queueFunc) {
    fpcLnIt_Queue(i_queueFunc);
}

#if defined(DUSK_TARGET_3DS)
// The lines of the next process that this loop, fpcMtd_Execute and fopAc_Execute
// read, asked for while the process before it runs. Two hundred actors stand
// each in another place of the memory, and every line of them is a miss: 1.6 ms
// a tick in the field on the Old 3DS. No line is written, and a process that is
// no actor (a scene, the camera) only has fewer of them; a preload never faults.
// The node is the first member of the process' own line tag.
static inline void prefetchProcess(const node_class* i_node) {
    const uintptr_t tagAt = (uintptr_t)&((base_process_class*)0x1000)->line_tag_ - 0x1000;
    const fopAc_ac_c* const next = (const fopAc_ac_c*)((const char*)i_node - tagAt);
    __builtin_prefetch(&next->state);
    __builtin_prefetch(&next->methods);
    __builtin_prefetch(&next->sub_method);
    __builtin_prefetch(&next->eventInfo);
    __builtin_prefetch(&next->actor_status);
    __builtin_prefetch(&next->old.pos.y);
    __builtin_prefetch(&next->current.pos.z);
}

// fpcEx_Handler(fpcM_Execute) as one loop. The same lists in the same order,
// the next node read before a process runs and its successor after it
// (cNdIt_Method), the current layer the process' own while it runs. Nine small
// functions a process otherwise, each from another place of the 16 KB
// instruction cache: 2.7 ms a tick in Ordon on the Old 3DS.
void fpcEx_ExecuteAll() {
    if (dNativeLogic::g_timing) {
        fpcEx_Handler((fpcLnIt_QueueFunc)fpcM_Execute);
        return;
    }
    layer_class* const save_layer = fpcLy_CurrentLayer();
    void* const outerProcess = dNativeLogic::g_execProcess;
    node_list_class* list = g_fpcLn_Queue.mpLists;
    for (int i = g_fpcLn_Queue.mNumLists; i > 0; i--, list++) {
        if (list->mSize <= 0) {
            continue;
        }
        node_class* node = list->mpHead;
        node_class* next = NODE_GET_NEXT(node);
        while (node) {
            base_process_class* const proc = (base_process_class*)((create_tag_class*)node)->mpTagData;
            if (proc->state.init_state == 2 && (proc->pause_flag & 1) == 0) {
                fpcLy_SetCurrentLayer(proc->layer_tag.layer);
                dusk::native::GxProcessProfileScope processProfile(0, proc->profname);
                dNativeLogic::g_execProcess = proc;
                process_method_func method = proc->methods->execute_method;
                if (method == (process_method_func)fpcLf_Execute) {
                    method = ((leafdraw_class*)proc)->leaf_methods->base.execute_method;
                }
                if (method != NULL) {
                    if (next != NULL) {
                        prefetchProcess(next);
                    }
                    method(proc);
                }
            }
            node = next;
            next = NODE_GET_NEXT(next);
        }
    }
    dNativeLogic::g_execProcess = outerProcess;
    fpcLy_SetCurrentLayer(save_layer);
}
#endif
