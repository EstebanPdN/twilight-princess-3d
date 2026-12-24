#!/usr/bin/env python3
"""Two source-state lowerings checked on the disc models that need them:
- Demo30_02.arc demo30_hibi_cut00_gp_1.bmd material 1 has no alpha-compare
  index (0xffff). The game's BMD flags build J3DPEBlockFull and
  J3DAlphaComp::load, built with AVOID_UB in the 3DS tree, sends
  ALWAYS/0/OR/ALWAYS/0: the native program must pass every alpha value.
- H_Suisho.arc h_suisho01.bmd reads the material alpha (parameter vector 7)
  without any PRIMARY read: the plan must declare the lighting input that
  supplies vector 7 (model_plan.cpp rejects the slot otherwise)."""
import argparse
from pathlib import Path

from j3d_material_source import materials, DEFAULT_ALPHA_COMPARE
from j3d_native_materials import compile_material, alpha_test
from j3d_native_model import assemble
from list_stage_spawns import read_fst, rarc_files, yaz0


def load(iso, archive, model):
    with iso.open('rb') as stream:
        files = read_fst(stream); offset, size = files[archive]; stream.seek(offset)
        return dict(rarc_files(yaz0(stream.read(size))))[model]


def check(iso):
    # AVOID_UB branch: every alpha value passes, exactly one PICA comparison.
    assert alpha_test(DEFAULT_ALPHA_COMPARE) == ('always', 0)
    hibi = load(iso, '/res/Object/Demo30_02.arc', 'demo30_hibi_cut00_gp_1.bmd')
    sources = list(materials(hibi))
    assert all('error' not in s for s in sources), [s.get('error') for s in sources]
    assert sources[1]['states']['alpha'] == DEFAULT_ALPHA_COMPARE
    record, info = compile_material(sources[1], allow_normalized_arithmetic=True, preserve_color_parameters=True,
                                    allow_native_temporaries=True, allow_multipass=True)
    assert record['alpha'] == 'always' and not info.get('approximations'), (record.get('alpha'), info)
    plan, _, _ = assemble(hibi, None, allow_normalized_arithmetic=True, allow_sdk_sampler_model=True)
    print('hibi material 1: default alpha compare -> always; plan', len(plan['parts']), 'parts')

    suisho = load(iso, '/res/Object/H_Suisho.arc', 'h_suisho01.bmd')
    plan, _, _ = assemble(suisho, None, allow_normalized_arithmetic=True, allow_sdk_sampler_model=True)
    live = [u for u in plan['uniforms'] if u['color_mask'] & 128]
    assert live and all(u['scene_inputs'] & 4 and not u['vertex_color'] for u in live), live
    assert 'lighting' in plan['requirements']
    print('h_suisho01: material alpha slots', len(live), 'declare the lighting input; PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', required=True, type=Path)
    check(parser.parse_args().iso)
