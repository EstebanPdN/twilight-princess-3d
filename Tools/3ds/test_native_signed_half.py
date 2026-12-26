#!/usr/bin/env python3
"""Signed TEV registers under the GX 1/2 scale (Alink.arc ef_shippu.bmd):
the native lowering (j3d_native_materials.signed_half) against a GX stage
model with signed 11-bit registers, low-byte A/B/C reads and the 1/2 scale.
Every channel must be within half a byte (the PICA half is 128/255).
Check the TEV alpha before the native alpha window and its gated output
separately. Registers stay inside -255..255, where the positive part is
an exact byte."""
import argparse
import copy
import random
from pathlib import Path

from j3d_material_source import materials
from j3d_native_materials import compile_material
from list_stage_spawns import read_fst, rarc_files, yaz0
from test_native_tev_lowering import native_eval, wire

HALF_BYTE = 1/510 + 1e-9


def gx_eval(material, samples, primary):
    """GX TEV with integer-valued registers kept signed between stages."""
    rgb = [None] + [[v/255 for v in r[:3]] for r in material['registers'][:3]]
    alpha = [None] + [r[3]/255 for r in material['registers'][:3]]
    def low(x):  # A/B/C read the low byte of an out-of-range (signed) register
        return x if 0 <= x <= 1 else (round(x*255) & 255)/255
    def k(sel, scalar):
        if sel < 8:
            value = [255,223,191,159,128,96,64,32][sel]/255  # GX KCSEL bytes
            return value if scalar else [value]*3
        if sel < 16:
            return [x/255 for x in material['konst'][sel-12][:3]]
        value = material['konst'][(sel-16) % 4][(sel-16)//4]/255
        return value if scalar else [value]*3
    for stage in material['stages']:
        slot = stage['texture_slot']; image = material['textures'][slot] if slot < 8 else None
        tex = samples.get((image, stage['coordinate']), (0,0,0,0))
        t = [tex[i] for i in stage['texture_swap']]; ras = [primary[i] for i in stage['raster_swap']]
        def color(arg, d_slot):
            if arg < 8:
                v = [alpha[arg//2]]*3 if arg % 2 else rgb[arg//2]
                return v if d_slot else [low(x) for x in v]
            return {8: t[:3], 9: [t[3]]*3, 10: ras[:3], 11: [ras[3]]*3, 12: [1]*3,
                    13: [128/255]*3}.get(arg, k(stage['konst_color_selector'], False) if arg == 14 else [0]*3)
        def av(arg, d_slot):
            if arg < 4:
                return alpha[arg] if d_slot else low(alpha[arg])
            return t[3] if arg == 4 else ras[3] if arg == 5 else k(stage['konst_alpha_selector'], True) if arg == 6 else 0
        def apply(op, a, b, c, d):
            sign, bias, scale, clamp = 1 if op[0] == 0 else -1, [0, .5, -.5][op[1]], [1, 2, 4, .5][op[2]], op[3]
            v = (d + sign*(a*(1-c) + b*c) + bias)*scale
            return min(1, max(0, v)) if clamp else v
        a, b, c, d = [color(x, i == 3) for i, x in enumerate(stage['rgb'])]
        new = [apply(stage['rgb_op'], *z) for z in zip(a, b, c, d)]
        a, b, c, d = [av(x, i == 3) for i, x in enumerate(stage['alpha'])]
        anew = apply(stage['alpha_op'], a, b, c, d)
        rgb[stage['rgb_op'][4]], alpha[stage['alpha_op'][4]] = new, anew
    return [min(1, max(0, x)) for x in rgb[0] + [alpha[0]]]


def vectors(source):
    """The live parameter vectors 0-16 (native_color_parameter_mapping)."""
    regs = [tuple(r) for r in source['registers'][:3]]; konst = [tuple(x) for x in source['konst'][:4]]
    out = regs + konst + [(0,0,0,0)]
    out += [tuple(v & 255 for v in r) for r in regs]
    out += [tuple(min(255, max(0, v)) for v in r) for r in regs]
    out += [tuple(min(255, max(0, -v)) for v in r) for r in regs]
    return out


def check_alpha_band(source, record, bindings):
    """Sweep the full product range, including the three dimmer edge bytes."""
    assert tuple(source['states']['alpha'][:5]) == (4, 50, 0, 1, 200)  # 50 < A < 200
    assert (record['alpha'], record['alpha_reference']) == ('greaterEqual', 51)
    assert record.get('buffer_alpha_mask') == 1 << 2
    full = copy.deepcopy(source)
    full['registers'][1] = (*full['registers'][1][:3], 255)
    program = wire(record, full)
    samples = {(b['image'], b['coordinate']): [1]*4 for b in bindings}
    for a in range(256):
        primary = [1, 1, 1, a/255]
        assert round(gx_eval(full, samples, primary)[3]*255) == a
        out = native_eval(program, bindings, samples, primary, quantize=True)[3]*255
        # The six-stage program has only 64x gain at the upper edge.
        expected = a if a <= 196 else {197: 148, 198: 99, 199: 50}.get(a, 0)
        assert out == expected and (out >= 51) == (51 <= a <= 198), (a, out, expected)


def check(iso):
    rng = random.Random(1812)
    with iso.open('rb') as stream:
        files = read_fst(stream)
        offset, size = files['/res/Object/Alink.arc']; stream.seek(offset)
        data = dict(rarc_files(yaz0(stream.read(size))))['ef_shippu.bmd']
    sources = [(str(n), s) for n, s in enumerate(materials(data))]
    # The subtract form (d - value)/2 is not on the disc: material 0 with its
    # halving stage turned into a subtraction exercises that branch.
    subtract = copy.deepcopy(sources[0][1]); stage = subtract['stages'][2]
    assert stage['rgb_op'][2] == 3; stage['rgb_op'] = (1,) + tuple(stage['rgb_op'][1:])
    sources.append(('0-subtract', subtract))
    for index, source in sources:
        record, info = compile_material(source, allow_normalized_arithmetic=True, preserve_color_parameters=True,
                                        allow_native_temporaries=True, allow_multipass=True)
        if index == '3':
            check_alpha_band(source, record, info['bindings'])
            before_band = dict(record, stages=record['stages'][:3])
        worst = 0.0
        for case in range(4096):
            source['registers'][:3] = [tuple(rng.randrange(-255, 256) for _ in range(3)) + (rng.randrange(256),)
                                       for _ in range(3)]
            source['konst'][:4] = [tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            params = vectors(source)
            for stage in record['stages']:
                for ch, binding in enumerate(stage.get('constant_bindings', [])):
                    if binding:
                        slot, channel = divmod(binding-1, 4)
                        stage['constant'] &= ~(255 << (8*ch))
                        stage['constant'] |= params[slot][channel] << (8*ch)
            samples = {(b['image'], b['coordinate']): [rng.randrange(256)/255 for _ in range(4)] for b in info['bindings']}
            primary = [rng.randrange(256)/255 for _ in range(4)]
            expected = gx_eval(source, samples, primary)
            actual = native_eval(record, info['bindings'], samples, primary, quantize=False)
            if index == '3':
                # GX tests alpha after TEV. PICA saves that alpha then folds
                # the upper cutoff into the last three stages (4 x 8 x 2).
                raw = native_eval(before_band, info['bindings'], samples, primary, quantize=False)[3]
                a = expected[3]
                gate = min(1, max(0, (200/255 - a)*64))
                expected = [*expected, a*gate]
                actual = [*actual[:3], raw, actual[3]]
            assert len(expected) == len(actual)
            error = max(abs(x-y) for x, y in zip(expected, actual))
            worst = max(worst, error)
            assert error <= HALF_BYTE, (index, case, expected, actual)
        print(f'ef_shippu material {index}: PASS 4096 cases, worst {worst*255:.3f} byte, stages {len(record["stages"])}, '
              f'approximations {info.get("approximations", [])}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', required=True, type=Path)
    check(parser.parse_args().iso)
