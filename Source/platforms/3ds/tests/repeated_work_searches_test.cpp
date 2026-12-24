// The search of every process for actors of a few names (fpcM_SearchNamed, f_pc_executor.cpp): the
// game's own layers, queues and walk compiled for this computer, with processes and layers that come,
// move and go between the searches. The search by the kept list must judge the same named processes in
// the same order, stop at the same one and give the same answer as the walk of every process.
#include "repeated_work.hpp"
#include <memory>
#include "f_pc/f_pc_layer.h"
#include "f_pc/f_pc_layer_iter.h"
#include "f_pc/f_pc_layer_tag.h"
#include "d/d_native_logic.h"

base_process_class::~base_process_class() {}
namespace dNativeLogic {
Census census;
SectionTimes sections;
bool g_timing, g_tickDraws;
Config l_config;
const Config& config() { return l_config; }
unsigned long long hotClock() { return 0; }
}  // namespace dNativeLogic
static unsigned walks;
base_process_class* fpcEx_Search(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data) {
    walks++;
    return (base_process_class*)fpcLyIt_AllJudge(i_judgeFunc, i_data);
}
#define DUSK_GAME_DIAGNOSTICS 1
#include "cut_search.inc"

namespace {
struct Process : base_process_class {
    unsigned value;
};
struct Layer {
    layer_class layer;
    node_list_class lists[4];
};
// What a judge does with the processes of its names: takes the first with an odd value, or keeps the
// first ten, or the last one.
struct Search {
    std::vector<s16> names;
    unsigned kind;
    std::vector<void*> judged, kept;
    unsigned others;
    static void* judge(void* i_proc, void* i_data) {
        auto& search = *static_cast<Search*>(i_data);
        auto* process = static_cast<Process*>(static_cast<base_process_class*>(i_proc));
        if (std::find(search.names.begin(), search.names.end(), process->name) == search.names.end()) {
            search.others++;
            return NULL;
        }
        search.judged.push_back(process);
        if (search.kind == 0) return process->value % 2 ? process : NULL;
        if (search.kind == 2) search.kept.clear();
        if (search.kept.size() < 10) search.kept.push_back(process);
        return NULL;
    }
};
// 5 and 1029, -1 and 1023 share a bit of the list's names; 5 and 37 a place in a word.
const s16 kNames[] = {5, 37, 1029, -1, 1023, 6, 200, 201, 202, 789};

struct {
    unsigned long long searches, found, empty, full, judged, left;
} totals;
Layer root;  // the first layer stays, as in the game

struct World {
    Random r;
    unsigned long long seed;
    std::vector<std::unique_ptr<Layer>> layers;
    std::vector<std::unique_ptr<Process>> processes;
    unsigned names = 1 + r.below(ARRAY_SIZEU(kNames));  // the names in this world; the others are searched for in vain

    explicit World(unsigned long long s) : r(s), seed(s) {}
    ~World() {
        for (auto& p : processes) fpcLyTg_QueueTo(&p->layer_tag);
        for (auto& l : layers) fpcLy_Delete(&l->layer);
    }
    layer_class* anyLayer() {
        const unsigned at = r.below(unsigned(layers.size()) + 1);
        return at == 0 ? &root.layer : &layers[at - 1]->layer;
    }
    void birth() {
        auto p = std::make_unique<Process>();
        p->name = kNames[r.below(names)];
        p->value = unsigned(r.next());
        fpcLyTg_Init(&p->layer_tag, anyLayer()->layer_id, p.get());
        const bool placed = r.below(2);
        expect(fpcLyTg_ToQueue(&p->layer_tag, placed ? p->layer_tag.layer->layer_id : fpcLy_NONE_e, u16(r.below(4)), placed ? u16(r.below(3)) : 0xFFFF) == 1,
               "a process not queued", seed);
        processes.push_back(std::move(p));
    }
    void change() {
        const unsigned what = r.below(12);
        if (what < 5) {
            birth();
        } else if (what < 9 && !processes.empty()) {
            const unsigned at = r.below(unsigned(processes.size()));
            expect(fpcLyTg_QueueTo(&processes[at]->layer_tag) == 1, "a process that does not leave its layer", seed);
            std::swap(processes[at], processes.back());
            processes.pop_back();  // its memory is given back: the list must not reach it
        } else if (what == 9 && !processes.empty()) {
            fpcLyTg_Move(&processes[r.below(unsigned(processes.size()))]->layer_tag, anyLayer()->layer_id, u16(r.below(4)), u16(r.below(3)));
        } else if (what == 10 && layers.size() < 5) {
            layers.push_back(std::make_unique<Layer>());
            fpcLy_Create(&layers.back()->layer, NULL, layers.back()->lists, 4);
        } else if (what == 11 && !layers.empty()) {
            const unsigned at = r.below(unsigned(layers.size()));
            for (const auto& list : layers[at]->lists) {
                if (list.mSize != 0) return;
            }
            expect(fpcLy_Delete(&layers[at]->layer) == 1, "an empty layer not deleted", seed);
            std::swap(layers[at], layers.back());
            layers.pop_back();
        }
    }
    void search() {
        Search walk{};
        walk.kind = r.below(3);
        for (unsigned n = 1 + r.below(4); n != 0; n--) walk.names.push_back(kNames[r.below(ARRAY_SIZEU(kNames))]);
        Search list = walk;
        void* const expected = fpcLyIt_AllJudge(Search::judge, &walk);
        const unsigned before = walks;
        void* const answer = fpcEx_SearchNamed(Search::judge, &list, list.names.data(), int(list.names.size()));
        expect(answer == expected, "the answer", seed, processes.size());
        expect(list.judged == walk.judged, "the processes judged", seed, list.judged.size(), walk.judged.size());
        expect(list.kept == walk.kept, "the processes kept", seed, list.kept.size(), walk.kept.size());
        const bool walked = walks != before;
        expect(walked == (dNativeLogic::l_config.nameSearch != dNativeLogic::On || processes.size() > 512), "who answered", seed, processes.size());
        expect(walked || list.others == 0, "a process of another name judged", seed, list.others);
        totals.searches++;
        totals.found += answer != NULL;
        totals.empty += walk.judged.empty();
        totals.full += walked && dNativeLogic::l_config.nameSearch == dNativeLogic::On;
        totals.judged += list.judged.size();
        totals.left += walk.others - list.others;
    }
    void run() {
        dNativeLogic::l_config.nameSearch = seed % 8 ? dNativeLogic::On : seed % 16 ? dNativeLogic::Verify : dNativeLogic::Off;
        // One world in ten passes the 512 processes the list holds, and comes back.
        const unsigned count = r.below(10) ? r.below(260) : 505 + r.below(10);
        while (processes.size() < count) birth();
        for (unsigned step = 0; step < 300; step++) {
            for (unsigned n = r.below(3) ? 0 : r.below(12); n != 0; n--) change();
            search();
        }
    }
};
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    fpcLy_Create(&root.layer, NULL, root.lists, 4);
    for (unsigned seed = 1; seed <= runs && failures < 10; seed++) World(seed).run();
    const auto& census = dNativeLogic::census;
    expect(totals.found && totals.empty && totals.full && census.namedChecks, "a case of the rule never happened", 0, totals.full);
    expect(census.namedMismatches == 0, "the walk and the list in verify mode", 0, census.namedMismatches);
    std::printf("searches: %llu by name, %llu of them met nothing, %llu found one, %llu walked with too many processes; lists made %u; %llu processes "
                "judged, %llu of other names left out; %u lists compared in verify mode\n", totals.searches, totals.empty, totals.found, totals.full,
                census.namedLists, totals.judged, totals.left, census.namedChecks);
    return finish();
}
