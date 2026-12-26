#!/usr/bin/env python3
"""Actors are made in the order of their archives, also while ready models are on their way: the game's own
creation of processes, resource archives and archive banks, with the loader's queue behind them."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from test_disc_wait import INCLUDES, ROOT, between
from test_hud_counters import method

GAME = ('f_pc/f_pc_base', 'f_pc/f_pc_fstcreate_req', 'f_pc/f_pc_stdcreate_req', 'f_pc/f_pc_create_req', 'f_pc/f_pc_create_iter',
        'f_pc/f_pc_create_tag', 'f_pc/f_pc_method', 'f_pc/f_pc_method_tag',
        *('SSystem/SComponent/' + name for name in ('c_phase', 'c_list', 'c_list_iter', 'c_node', 'c_node_iter', 'c_tag', 'c_tag_iter')))
ARCHIVES = ('dRes_info_c::dRes_info_c() {', 'dRes_info_c::~dRes_info_c() {', 'int dRes_info_c::set(char const* i_arcName',
            'int dRes_info_c::setRes(JKRArchive* i_archive, JKRHeap* i_heap) {', 'int dRes_info_c::setRes() {',
            'dRes_control_c::~dRes_control_c() {', 'int dRes_control_c::setRes(char const* i_arcName', 'int dRes_control_c::syncRes(',
            'int dRes_control_c::deleteRes(', 'dRes_info_c* dRes_control_c::getResInfo(char const*',
            'dRes_info_c* dRes_control_c::newResInfo(', 'int dRes_control_c::syncAllRes(')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default=os.environ.get('CXX', 'clang++'))
    args = parser.parse_args()
    source = ROOT / 'Source'
    read = lambda name: (source / name).read_text()
    resource, stage, common = read('src/d/d_resorce.cpp'), read('src/d/d_stage.cpp'), read('src/d/d_com_inf_game.cpp')
    # The test's own bodies stand for these two: what they tell the loader has to be in the originals.
    assert 'holdNativeModel(this, nativeSource, fileIndex);' in method(resource, 'int dRes_info_c::loadResource() {')
    assert 'dusk::pica::models::release(this);' in method(resource, 'void dRes_info_c::deleteArchiveRes() {')
    header = read('include/d/d_resorce.h')
    cuts = {
        'loader_calls.inc': between(read('platforms/3ds/native/model_loader.cpp'), r'void enter\(const void\* archive\)', 'unsigned readSoFar()'),
        'resource_classes.inc': between(header, r'class dRes_info_c \{', 'STATIC_ASSERT(sizeof(dRes_info_c)') +
                                between(header, r'class dRes_control_c \{', '#endif'),
        'resource_methods.inc': '\n'.join(method(resource, name) for name in ARCHIVES),
        'phases.inc': 'int dComLbG_PhaseHandler(request_of_phase_process_class*, cPhs__Handler*, void*);\n' +
                      between(common, r'static int phase_1\(char\* i_arcName\)', 'static int phase_01(') +
                      method(common, 'int dComLbG_PhaseHandler(request_of_phase_process_class* i_phaseReq'),
        'banks.inc': method(stage, 'bool dStage_roomControl_c::resetArchiveBank(int i_bank) {'),
    }
    with tempfile.TemporaryDirectory(prefix='archive-order-') as tmp:
        work = Path(tmp)
        for name, text in cuts.items():
            (work / name).write_text(text)
        subprocess.run([shutil.which(args.compiler) or args.compiler, '-std=c++20', '-O1', '-g', '-w', '-ffunction-sections',
                        '-fdata-sections', '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        *['-D' + name for name in ('TARGET_PC=1', 'DUSK_TARGET_3DS=1', 'DUSK_BUILDING_GAME=1', 'VERSION=0', 'AVOID_UB=1',
                                                   'MTX_USE_PS=1', 'DUSK_PICA_GAME_DRAW=1')],
                        '-I' + str(work), *['-I' + str(source / path) for path in INCLUDES],
                        '-include', str(source / 'extern/aurora/include/dolphin/types.h'), '-include', str(source / 'include/global.h'),
                        str(source / 'platforms/3ds/tests/archive_order_test.cpp'), *[str(source / 'src' / (name + '.cpp')) for name in GAME],
                        '-o', str(work / 'archive-order')], check=True, timeout=300)
        return subprocess.run([str(work / 'archive-order')], timeout=60).returncode


if __name__ == '__main__':
    sys.exit(main())
