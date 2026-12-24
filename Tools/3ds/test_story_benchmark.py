#!/usr/bin/env python3
"""Host regression tests for the production story route rules and receipt evaluator."""
import csv
import re
from pathlib import Path
import subprocess
import tempfile
import unittest

from analyze_story import evaluate, evaluate_step

ROOT = Path(__file__).resolve().parents[2]
RUNTIME = ROOT / 'Source/platforms/3ds/runtime'

ROUTES = r'''
#include "story_benchmark.hpp"
#include "story_portal.hpp"
#include <cassert>
#include <cstring>
#include <set>
using namespace dusk::native::story;

int main() {
    std::set<std::string_view> ids;
    auto previous = Checkpoint::none;
    unsigned transitions = 0;
    for (const auto& step : earlySteps) {
        assert(step.checkpoint >= previous && step.checkpoint != Checkpoint::none);
        previous = step.checkpoint;
    }
    for (const auto& step : steps) {
        assert(step.checkpoint != Checkpoint::none);
        assert(ids.insert(step.id).second && step.ticks > 0);
        // A spawn point of the room, or a place inside it (dStage_playerInit reads that one with point -1).
        assert(step.chapter.spot ? step.start.point == -1 : step.start.point >= 0);
        // The save's 0x80, the dungeon's 0x40, the room's 0x20 and 0x10 (dSv_info_c::onSwitch); no range from one into another.
        for (const auto& starter : step.chapter.starters) {
            assert(starter.table < 32 && starter.number >= 0 && starter.count >= 1 && starter.number + starter.count <= 0xF0);
            assert(starter.number / 0x80 == (starter.number + starter.count - 1) / 0x80);
        }
        if (!step.destination.stage) continue;
        ++transitions;
        Change change{};
        std::strcpy(change.fromStage, step.start.stage);
        std::strcpy(change.toStage, step.destination.stage);
        change.fromRoom = step.start.room;
        change.toRoom = step.destination.room;
        change.point = step.destination.point;
        change.layer = step.destination.layer;
        change.exit = step.exit;
        change.warpPortal = step.warpPortal;
        change.warpSpawn = step.warpSpawn;
        assert(matchesExit(step, change));
        auto fall = change;
        std::strcpy(fall.toStage, fall.fromStage);
        fall.toRoom = fall.fromRoom;
        fall.point = -1;
        assert(!matchesExit(step, fall));
        auto wrongExit = change;
        ++wrongExit.exit;
        assert(!matchesExit(step, wrongExit));
        auto wrongPoint = change;
        ++wrongPoint.point;
        assert(!matchesExit(step, wrongPoint));
        if (step.script == Script::warp) {
            auto checkpointLoad = change;
            checkpointLoad.point = step.warpSpawn;
            assert(!matchesExit(step, checkpointLoad));
            auto wrongPortal = change;
            ++wrongPortal.warpPortal;
            assert(!matchesExit(step, wrongPortal));
            auto wrongSpawn = change;
            ++wrongSpawn.warpSpawn;
            assert(!matchesExit(step, wrongSpawn));
            assert(!matchesArrival(step, {step.destination.stage, step.destination.room, step.warpSpawn}, 5, 6));
        }
        auto unrelated = change;
        ++unrelated.fromRoom;
        assert(!matchesExit(step, unrelated));
        assert(!matchesArrival(step, step.destination, 5, 5));
        assert(!matchesArrival(step, step.destination, 0, 5));
        assert(matchesArrival(step, step.destination, 5, 6));
        assert(!matchesArrival(step, step.start, 5, 6));
        assert(endsInReset(step) == !(requirements(step) & arrived));
        assert(std::string_view(outcome(step, requirements(step) & ~arrived, 12, 0)) ==
               (endsInReset(step) ? "pass" : "outcome-missing"));
    }
    assert(transitions >= 6);

    const auto& eldin = steps[15];
    assert(std::string_view(eldin.id) == "eldin-twilight-entry");
    assert(requirements(eldin) == (origin | rendered | moved | requested | arrived));
    assert(matchesExit(eldin, Change{"F_SP121", "F_SP121", 1, 2, 10, 14, -1}));
    assert(!matchesExit(eldin, Change{"F_SP121", "F_SP121", 1, 2, 10, 0, -1}));
    assert(!matchesExit(eldin, Change{"F_SP121", "F_SP121", 1, 2, 10, 14, 0}));

    for (const auto& step : steps) {
        const auto required = requirements(step);
        if (step.chapter.goal == ChapterGoal::ability) {
            assert(!chapterCanFinishOnEvidence(step, required, 3));
            assert(!chapterCanFinishOnEvidence(step, required, step.ticks - 1));
            assert(chapterCanFinishOnEvidence(step, required, step.ticks));
            assert(!chapterCanFinishOnEvidence(step, required & ~chapterAction, step.ticks));
        }
        if (step.destination.stage || step.chapter.goal < ChapterGoal::ability)
            assert(!chapterCanFinishOnEvidence(step, required, step.ticks));
        if (!step.destination.stage && step.chapter.goal == ChapterGoal::bossIntro)
            assert(chapterCanFinishOnEvidence(step, required, 0));
        assert(std::string_view(outcome(step, required, 12, 0)) == "pass");
        assert(std::string_view(outcome(step, required, 0, 0)) == "died");
        assert(std::string_view(outcome(step, required, -1, 0)) == "player-unavailable");
        assert(std::string_view(outcome(step, required, 12, 1)) == "render-rejected");
        for (unsigned bit = 1; bit <= playerWarp; bit <<= 1)
            if (required & bit)
                assert(std::string_view(outcome(step, required & ~bit, 12, 0)) == "outcome-missing");
    }
    std::int16_t x = 0, y = 0;
    steer(0, 100, 0, 200, x, y);
    assert(x == 0 && y == 150);
    steer(0, 100, 100, 0, x, y);
    assert(x == 150 && y == 0);
    steer(100, 0, 0, -200, x, y);
    assert(x == 150 && y == 0);
    PortalWarpProof warp;
    assert(!warp.witnessed());
    for (int i = 0; i < 4; ++i) warp.record({.departing=true});
    warp.record({.confirmed=true});
    for (int i = 0; i < 2; ++i) warp.record({.departing=true});
    assert(!warp.witnessed());
    warp.record({.departing=true});
    assert(warp.witnessed());
}
'''

# A story route from the random-tour evidence. Legacy "moved" and the
# request alone are insufficient. Actual matched arrival has its own witness.
PLAN = {
    'zone': 11, 'step': 'castle-town-west-gate', 'required': 55,
    'stage': 'F_SP116', 'room': 2, 'to_stage': 'F_SP122', 'to_room': 8,
    'to_point': 1, 'to_layer': -1, 'exit': 1,
}
RECEIPT = {
    **PLAN, 'result': 'pass', 'facts': 55, 'ticks': 40, 'pictures': 25,
    'movement': 268, 'cutscene_first': 0, 'cutscene_last': 0, 'enemies': 0,
    'damage_samples': 0, 'midna_pictures': 0, 'lantern_pictures': 0, 'attack_pictures': 0,
    'portal_activated': 0, 'life': 12, 'rejected': 0, 'from_stage': 'F_SP116', 'from_room': 2,
    'final_stage': 'F_SP122', 'final_room': 8, 'final_point': 1, 'final_layer': -1,
    'origin_scene': 21, 'final_scene': 24, 'arrival_pictures': 3,
}


def write_csv(path, sample, entries):
    with path.open('w', newline='') as file:
        writer = csv.DictWriter(file, sample)
        writer.writeheader()
        writer.writerows(entries)


class StoryBenchmarkTest(unittest.TestCase):
    def test_player_warp_requires_original_selection_departure_and_arrival(self):
        required = 3 | 16 | 32 | 1024 | 8192
        plan = {**PLAN, 'step': 'midna-warp-to-castle-west', 'stage': 'F_SP121', 'room': 10,
                'to_point': -4, 'exit': -1, 'required': required, 'warp_portal': 7, 'warp_spawn': 254}
        receipt = {**RECEIPT, 'step': plan['step'], 'required': required, 'facts': required,
                   'from_stage': 'F_SP121', 'from_room': 10, 'exit': -1, 'midna_pictures': 7,
                   'to_point': -4, 'final_point': -4, 'warp_portal': 7, 'warp_spawn': 254,
                   'warp_confirmed': 1, 'warp_departure_pictures': 12}
        self.assertEqual(evaluate_step(plan, receipt), 'pass')
        for mutation in ({'to_point': 254, 'final_point': 254}, {'warp_portal': 8}, {'warp_spawn': 7},
                         {'warp_confirmed': 0}, {'warp_departure_pictures': 2}, {'arrival_pictures': 2},
                         {'final_point': 254}, {'final_scene': receipt['origin_scene']}):
            with self.subTest(mutation=mutation):
                self.assertNotEqual(evaluate_step(plan, {**receipt, **mutation}), 'pass')

    def test_midna_model_state_at_story_entry(self):
        # Exercise the real checkpoint writer. Record flags and transform
        # levels, with unrelated inventory and dungeon operations stubbed.
        header = (RUNTIME / 'story_chapter_checkpoint.hpp').read_text()
        ids = sorted(set(re.findall(r'\b(?:dItemNo_\w+|dStage_SaveTbl_\w+|SELECT_ITEM_\w+|SLOT_\d+)\b', header)))
        shims = r'''
#include <cassert>
#include <set>
using u16 = unsigned short;
using u8 = unsigned char;
struct dSv_event_flag_c { enum {
#include "d/d_save_bit_labels.inc"
}; };
static std::set<int> flags, levels;
void dComIfGs_onEventBit(int i){ flags.insert(i); }
void dComIfGs_offEventBit(int i){ flags.erase(i); }
void dComIfGs_onTransformLV(int i){ levels.insert(i); }
void dComIfGs_offTransformLV(int i){ levels.erase(i); }
struct Save {
    Save& getSavedata(){ return *this; }
    Save& getSave(int){ return *this; }
    Save& getBit(){ return *this; }
    void onStageBossEnemy(){}
} state;
Save* dComIfGs_getSaveInfo(){ return &state; }
void dComIfGs_initDan(int){}
void dComIfGs_onDarkClearLV(int){}
void dComIfGs_onSaveDunSwitch(int){}
void dComIfGs_onSaveSwitch(int,int){}
void dComIfGs_setEmptyBombBag(int,int){}
void dComIfGs_setKeyNum(int,int){}
void dComIfGs_setSelectEquipClothes(int){}
void dComIfGs_setSelectItemIndex(int,int){}
void dComIfGs_setTime(float){}
void execItemGet(int){}
'''
        body = r'''
#include "story_chapter_checkpoint.hpp"
using namespace dusk::native::story;
int main(){
    using Flag = dSv_event_flag_c;
    const auto enter=[](Checkpoint c){
        flags.clear();levels.clear();
        // Every wolf entry initially has M_067 from storyCheckpoint.
        dComIfGs_onEventBit(Flag::M_067);
        applyChapterCheckpoint(c);
    };
    enter(Checkpoint::prison);
    assert(!flags.contains(Flag::M_067));
    enter(Checkpoint::sewers);
    assert(flags.contains(Flag::M_067));
    enter(Checkpoint::zeldaReunion);
    assert(flags.contains(Flag::M_067) && levels.contains(3));
    assert(!flags.contains(Flag::F_0250));
    enter(Checkpoint::grove);
    assert(flags.contains(Flag::F_0250) && !flags.contains(Flag::M_067));
    enter(Checkpoint::desert);
    assert(flags.contains(Flag::F_0250) && flags.contains(Flag::M_067));
    // A scene's state is the one it names plus and minus its own flags, through every state before it.
    enter(Checkpoint::imprisoned);
    assert(flags.contains(Flag::M_008) && !flags.contains(Flag::F_0630) && levels.contains(0));
    enter(Checkpoint::metOrdona);
    assert(flags.contains(Flag::M_012) && flags.contains(Flag::M_016) && !flags.contains(Flag::F_0800));
    assert(!flags.contains(Flag::M_068) && !flags.contains(Flag::M_017));
    enter(Checkpoint::faronTears);
    assert(flags.contains(Flag::M_068) && flags.contains(Flag::M_017) && levels.contains(0));
    assert(chapterBase(Checkpoint::faronTears) == Checkpoint::faron);
    assert(chapterBase(Checkpoint::firstEvening) == Checkpoint::opening);
}
'''
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / 'd').mkdir()
            (work / 'd/d_com_inf_game.h').write_text(shims)
            (work / 'd/d_item.h').write_text('enum { ' + ', '.join(ids) + ' };\n')
            source, exe = work / 'checkpoint.cpp', work / 'checkpoint'
            source.write_text(body)
            subprocess.run(['clang++', '-std=c++20', '-Wall', '-Wextra', '-Werror',
                            '-I', str(work), '-I', str(RUNTIME), '-I', str(ROOT / 'Source/include'),
                            str(source), '-o', str(exe)], check=True)
            subprocess.run([exe], check=True)

    def test_cpp_outcome_and_camera_relative_controls(self):
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            source, executable = work / 'story.cpp', work / 'story'
            source.write_text(ROUTES)
            subprocess.run([
                'clang++', '-std=c++20', '-Wall', '-Wextra', '-Werror', '-pedantic',
                '-I', str(RUNTIME), str(source), '-o', str(executable),
            ], check=True)
            subprocess.run([executable], check=True)

    def test_wrong_exit_reset_control_and_arrival_are_rejected(self):
        self.assertEqual(evaluate_step(PLAN, RECEIPT), 'pass')
        for change, reason in [
            ({'to_stage': 'F_SP116', 'to_room': 2, 'to_point': -1, 'exit': -1}, 'exit-request'),
            ({'final_scene': 21}, 'arrival'),
            ({'final_point': 2}, 'arrival'),
            ({'arrival_pictures': 0}, 'arrival'),
            ({'pictures': 0}, 'rendered'),
            ({'movement': 'nan'}, 'movement'),
            ({'life': 0}, 'health'),
            ({'rejected': 1}, 'renderer'),
        ]:
            with self.subTest(change=change):
                self.assertIn(reason, evaluate_step(PLAN, RECEIPT | change))

    def test_actions_need_live_witnesses(self):
        for field, bit, name in [
            ('cutscene_last', 3, 'cutscene'), ('lantern_pictures', 6, 'lantern'),
            ('attack_pictures', 7, 'attack'), ('enemies', 8, 'multiple-enemies'),
            ('damage_samples', 9, 'enemy-damage'), ('midna_pictures', 10, 'midna'),
            ('portal_activated', 11, 'portal'),
        ]:
            with self.subTest(field=field):
                required = 3 | 1 << bit
                plan = PLAN | {'required': required}
                receipt = RECEIPT | {'required': required, 'facts': required, field: 0}
                self.assertEqual(evaluate_step(plan, receipt), f'missing {name}')
                self.assertEqual(evaluate_step(plan, receipt | {field: 10 if field == 'cutscene_last' else
                                                               2 if field == 'enemies' else 1}), 'pass')

    def test_recent_story_versions_keep_the_same_receipt_requirements(self):
        with tempfile.TemporaryDirectory() as directory:
            tour = Path(directory)
            write_csv(tour / 'story-plan.csv', PLAN, [PLAN])
            for version in (6, 7, 8, 9, 10):
                with self.subTest(version=version):
                    (tour / 'tour.txt').write_text(
                        f'mode=everything\nstory_version={version}\nfirst_step=11\nlast_step=11\n')
                    write_csv(tour / 'story.csv', RECEIPT, [RECEIPT])
                    if version == 10:
                        with self.assertRaisesRegex(ValueError, 'unsupported'):
                            evaluate(tour)
                        continue
                    self.assertEqual(evaluate(tour), [(PLAN['step'], 'pass')])
                    write_csv(tour / 'story.csv', RECEIPT, [RECEIPT | {'arrival_pictures': 0}])
                    self.assertIn('arrival', evaluate(tour)[0][1])

    def test_full_ability_sample_requires_playable_time_and_real_use(self):
        plan = {**PLAN, 'chapter_goal': 'ability', 'ticks': 180, 'point': 0,
                'layer': 0, 'form': 'human', 'required': 4099}
        receipt = {**RECEIPT, 'required': 4099, 'facts': 4099, 'origin_stage': plan['stage'],
                   'origin_room': plan['room'], 'origin_point': 0, 'origin_layer': 0,
                   'origin_form': 'human', 'ticks': 215, 'ability_ticks': 5}
        with tempfile.TemporaryDirectory() as directory:
            tour = Path(directory)
            write_csv(tour / 'story-plan.csv', plan, [plan])
            for version, played, active, expected in (
                    (8, None, 5, 'pass'), (9, None, 5, 'missing evidence field playable_ticks'),
                    (9, 179, 5, 'missing chapter-action'), (9, 180, 2, 'missing chapter-action'),
                    (9, 180, 3, 'pass'), (9, 181, 5, 'pass')):
                with self.subTest(version=version, played=played, active=active):
                    (tour / 'tour.txt').write_text(
                        f'mode=everything\nstory_version={version}\nfirst_step=11\nlast_step=11\n')
                    fields = {**receipt, 'ability_ticks': active}
                    if played is not None:
                        fields['playable_ticks'] = played
                    write_csv(tour / 'story.csv', fields, [fields])
                    self.assertEqual(evaluate(tour), [(plan['step'], expected)])

    def test_patrol_is_witnessed_by_the_console(self):
        # No chapter goal, the crossings are counted by the game.
        plan = {**PLAN, 'chapter_goal': 'legacy', 'subject': '', 'ticks': 900, 'point': 22, 'layer': 0, 'form': 'human',
                'required': 4103, 'to_stage': '', 'to_room': -1, 'to_point': -1, 'to_layer': -1, 'exit': -1}
        receipt = {**RECEIPT, 'required': 4103, 'facts': 4103, 'origin_stage': plan['stage'],
                   'origin_room': plan['room'], 'origin_point': 22, 'origin_layer': 0, 'origin_form': 'human'}
        self.assertEqual(evaluate_step(plan, receipt), 'pass')
        self.assertEqual(evaluate_step(plan, {**receipt, 'facts': 7}), 'missing chapter-action')

    def test_the_end_resets_to_the_title(self):
        # "OPENING" is replaced by the title's own place in the same tick.
        plan = {**PLAN, 'chapter_goal': 'event', 'subject': 'demo31_29', 'ticks': 2500, 'stage': 'R_SP301', 'room': 0, 'point': 100,
                'layer': 9, 'form': 'human', 'required': 4115, 'to_stage': 'OPENING', 'to_room': -1, 'to_point': 255, 'to_layer': -1, 'exit': 3}
        receipt = {**RECEIPT, 'result': 'unexpected-transition', 'required': 4115, 'facts': 4107, 'from_stage': 'R_SP301', 'from_room': 0,
                   'to_stage': 'F_SP102', 'to_room': 0, 'to_point': 100, 'to_layer': 10, 'exit': 3, 'demo_ticks': 2446, 'timeline_ticks': 2441}
        self.assertEqual(evaluate_step(plan, receipt), 'pass')
        for change in ({'to_stage': 'F_SP103'}, {'to_point': 0}, {'exit': 4}, {'demo_ticks': 2}, {'facts': 11}):
            self.assertNotEqual(evaluate_step(plan, {**receipt, **change}), 'pass', change)

    def test_missing_crashed_and_duplicate_outcomes(self):
        with tempfile.TemporaryDirectory() as directory:
            tour = Path(directory)
            (tour / 'tour.txt').write_text('mode=story\nstory_version=1\nfirst_step=11\nlast_step=11\n')
            write_csv(tour / 'story-plan.csv', PLAN, [PLAN])
            result = tour / 'story.csv'
            write_csv(result, RECEIPT, [])
            self.assertEqual(evaluate(tour), [(PLAN['step'], 'missing outcome')])
            write_csv(result, RECEIPT, [RECEIPT | {'result': 'crash-or-reset', 'facts': 0}])
            self.assertIn('crash-or-reset', evaluate(tour)[0][1])
            write_csv(result, RECEIPT, [RECEIPT, RECEIPT])
            with self.assertRaisesRegex(ValueError, 'duplicate'):
                evaluate(tour)


if __name__ == '__main__':
    unittest.main()
