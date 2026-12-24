#!/usr/bin/env python3
"""Check the derived indirect-water recipes against the verified room models."""
import argparse
from hashlib import sha256
from pathlib import Path
from j3d_native_geometry import sections
from list_stage_spawns import read_fst, rarc_files, yaz0
import native_indirect
from native_water import ROOMS, motion_code, recipes, scene_copy_image


def models(disc, files, archive):
    pos, size = files[archive]
    disc.seek(pos)
    return dict(rarc_files(yaz0(disc.read(size))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path, required=True)
    args = parser.parse_args()
    with args.iso.open('rb') as disc:
        files = read_fst(disc)
        rooms = {**{'D_MN09B/' + k: v for k, v in models(disc, files, '/res/Stage/D_MN09B/R00_00.arc').items()},
                 **{'F_SP103/' + k: v for k, v in models(disc, files, '/res/Stage/F_SP103/R00_00.arc').items()}}
        # The verified materials define the two templates.
        for name, material, templates in (('D_MN09B/model1.bmd', 0, native_indirect.SCREEN_TEMPLATES),
                                          ('F_SP103/model1.bmd', 0, native_indirect.SCREEN_TEMPLATES),
                                          ('D_MN09B/model.bmd', 20, native_indirect.SHINE_TEMPLATES),
                                          ('F_SP103/model.bmd', 27, native_indirect.SHINE_TEMPLATES)):
            data = rooms[name]
            assert sha256(data).hexdigest() in ROOMS
            assert native_indirect.template_signature(sections(data)['MAT3'], material) in templates, name
            # Derivation repeats the hand-verified recipe of each room model.
            derived = native_indirect._derive('test-' + name, data)
            assert derived and derived[0] == ROOMS[sha256(data).hexdigest()][:1] + derived[0][1:], (name, derived)
            assert derived[0] == ROOMS[sha256(data).hexdigest()], (name, derived)
        assert [motion_code(rooms['F_SP103/model.bmd'], s) for s in recipes(rooms['F_SP103/model.bmd'])] == [2, 3]
        assert scene_copy_image(rooms['D_MN09B/model1.bmd']) == 0
        # Derived models: a shine at width 256 turning by 32766 (code 7), a
        # shine at width 128 (code 1) and a screen copy (code 4).
        lake = models(disc, files, '/res/Stage/D_MN01/R00_00.arc')['model.bmd']
        assert 7 in [motion_code(lake, s) for s in recipes(lake)]
        assert scene_copy_image(lake) is None
        screen = models(disc, files, '/res/Object/@bg0019.arc')['model0_1.bmd']
        assert [motion_code(screen, s) for s in recipes(screen)] == [4]
        assert scene_copy_image(screen) is not None
        # Scene-read variants: the Ordon spring (IA4 128x128 warp at scale 7,
        # alpha x4, fog) and F_SP117 room 1 (red swaps). Neither may sample
        # fbtex_dummy pixels.
        from native_water import screen_equation, warp_scale
        from j3d_material_source import materials
        for archive, scale, equation in (('/res/Stage/F_SP104/R01_00.arc', 7, ('color', 'alpha', 2)),
                                         ('/res/Stage/F_SP117/R01_00.arc', 8, ('red', 'red', 0))):
            water = models(disc, files, archive)['model1.bmd']
            specs = recipes(water)
            assert [motion_code(water, s) for s in specs] == [4], archive
            assert scene_copy_image(water) == 0 and [warp_scale(water, s) for s in specs] == [scale], archive
            source = next(m for m in materials(water) if m['source_material'] == 0)
            assert source['motion_code'] == 4 and bool(source.get('warp_scale7')) == (scale == 7), archive
            assert screen_equation(source) == equation, (archive, screen_equation(source))
        # The fountain of the City in the Sky: its shine has the number of
        # F_SP103's crest and still needs its red halved.
        from j3d_native_geometry import convert
        fountain = models(disc, files, '/res/Stage/D_MN07/R00_00.arc')['model.bmd']
        assert [(s[0], motion_code(fountain, s)) for s in recipes(fountain)] == [(28, 7)]
        document, _, manifest = convert(fountain)
        reds, = [{v['color'][0] for v in m['vertices']} for m, b in zip(document['meshes'], manifest['meshes'], strict=True) if b['source_shape'] == 29]
        assert reds == {0, 128}, reds
        sp121 = models(disc, files, '/res/Stage/F_SP121/R00_00.arc')['model.bmd']
        assert 1 in [motion_code(sp121, s) for s in recipes(sp121)]
        # A warp read from a CMPR image keeps the dropped-warp fallback.
        sp128 = models(disc, files, '/res/Stage/F_SP128/R00_00.arc')['model.bmd']
        assert 30 not in [s[0] for s in recipes(sp128)]
    print('PASS derived indirect water: templates, verified room recipes, codes 1/4/7, scene-read variants, CMPR fallback')


if __name__ == '__main__':
    main()
