#!/usr/bin/env python3
"""Verify the native per-vertex indirect warp of 3D models against the GX
build's vertex route (tests/native_warp_test.cpp): warpCoordinate equals
gx::evaluateVertexIndirect bit for bit on random images, matrices and
vertices, and warp::hardwareMatrix equals the J3D register round trip; and
warp_run::draw, which does a whole draw at once, stays within a 256th and a
half of a texel of it. Host ASan/UBSan run, an ARM compile of the same test
with -Werror, and faults planted in warp_run.hpp, each of which must be found.

usage: test_native_warp.py --output DIR [--no-faults]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
RUN = 'native/warp_run.hpp'
# What each fault breaks, the text of warp_run.hpp and what takes its place.
FAULTS = {
    'half a texel': ('*float(size)*256.f-128.f+magic', '*float(size)*256.f+magic'),
    'half a texel, posed': ('*inverse+(magic-128.f));\n        const auto t', '*inverse+magic);\n        const auto t'),
    'bias': ('bias+=part[c]*128.f', 'bias+=part[c]*120.f'),
    'sixteenths': ('?17.f/65536:', '?16.f/65536:'),
    'I4 nibble': ('t[at>>1]>>((~at&1u)*4)&15u', 't[at>>1]>>((at&1u)*4)&15u'),
    'I4 row': ('return (y&~7u)*pitch+(y&7)*8;', 'return (y&~7u)*pitch+(y&7)*4;'),
    'I8 column': ('return x+(x&~7u)*3;', 'return x+(x&~7u)*2;'),
    'IA4 lanes': ('return b>>4|(b&15u)<<16;', 'return (b&15u)|b>>4<<16;'),
    'IA8 row': ('return (y&~3u)*pitch*2+(y&3)*8;', 'return (y&~3u)*pitch*2+(y&3)*4;'),
    'columns past the edge': ('plan.pitch=(width+across-1)&~(across-1);', 'plan.pitch=width&~(across-1);'),
    'weights along': ('top=(t0<<8)+(t1-t0)*fx', 'top=(t0<<8)+(t1-t0)*fy'),
    'weights down': ('(top<<8)+(low-top)*fy', '(top<<8)+(low-top)*fx'),
    'next row repeats': ('y1=(y0+1)&maskT;\n        const std::uint32_t c0', 'y1=y0;\n        const std::uint32_t c0'),
    'mirror': ('p=std::min(p,(2*size-1)*256-p);', 'p=std::min(p,2*size*256-p);'),
    'mirror period': ('p&=size*512-1;', 'p&=size*256-1;'),
    'clamp': ('std::clamp(p,0,std::max((size-1)*256-1,0))', 'std::clamp(p,0,size*256-1)'),
    'range': ('return !(bad&0xff800000u);', 'return !(bad&0xfe000000u);'),
    'range, posed': ('bad|=(s^magicBits)|(t^magicBits)|', 'bad|='),
    'behind the projection': ('((sign|(sign+0x00800000u))&0x80000000u)', '0u'),
    'scroll': ('return wrap&&!(std::abs(x)<2.f)&&std::isfinite(x)?std::fmod(x,2.f):x;', 'return wrap?std::fmod(x,1.5f):x;'),
    'channels of zeros': ('if(info.zeroUV&&source)return {none,0};', ''),
    'packed vertices': ('const unsigned stride=unsigned((info.zeroUV?zero_uv::stride:sizeof(Vertex))/sizeof(float));',
                        'const unsigned stride=unsigned(sizeof(Vertex)/sizeof(float));'),
    'palette': ('+(c==3?own[3]:0.f))*k', ')*k'),
    'one matrix only': ('rigid=info.rigidFirst&&palette.count==1;', 'rigid=info.rigidFirst||palette.count>1;'),
    'read without weights': ('if(!(lod<=0?whole.magFilter:whole.minFilter&1))return false;', ''),
    'between two levels': ('if(between&&lod>float(level))return false;', ''),
    'sides of no power of two': ('if((image.wrapS&&!std::has_single_bit(width))||(image.wrapT&&!std::has_single_bit(height)))return false;', ''),
    'second piece': ('from.first+std::size_t(done)*from.step', 'from.first'),
    'offset alone': ('if(base)for(unsigned c=0;c<3;++c)plan.base[r][c]=base->rows[r][c];',
                     'if(base)for(unsigned c=0;c<3;++c)plan.base[r][c]=base->rows[r][c];else plan.base[r][r]=1;'),
}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--no-faults', action='store_true')
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    native = ROOT/'Source/platforms/3ds'
    aurora = ROOT/'Source/extern/aurora'
    devkitpro = Path(os.environ.get('DEVKITPRO') or
                     next((p for p in (Path.home()/'devkitpro', Path('/opt/devkitpro')) if p.is_dir()), '/opt/devkitpro'))
    test = native/'tests/native_warp_test.cpp'
    inputs = [test, native/'native/contracts.hpp', native/'native/vertex_warp.hpp', native/RUN, native/'native/zero_uv.hpp',
              native/'runtime/gx_indirect.hpp', Path(__file__).resolve()]
    hashes = {str(p.relative_to(ROOT)): sha(p) for p in inputs}
    common = ['-std=c++20', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-I'+str(aurora/'include'),
              '-Wall', '-Wextra', '-Werror', '-Wno-switch']
    arm = [str(devkitpro/'devkitARM/bin/arm-none-eabi-g++'), *common, '-O2', '-march=armv6k', '-mtune=mpcore',
           '-mfloat-abi=hard', '-mfpu=vfp', '-mtp=soft', '-D__3DS__', '-fno-short-enums']
    steps = [
        ('host', ['clang++', *common, '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                  '-fno-sanitize-recover=all', str(test), '-o', str(out/'native_warp_test')]),
        ('run', [str(out/'native_warp_test')]),
        ('arm', [*arm, '-c', str(test), '-o', str(out/'native_warp_test-arm.o')]),
    ]
    for name, command in steps:
        result = subprocess.run(command, text=True, capture_output=True)
        (out/f'{name}.log').write_text(result.stdout+result.stderr)
        if result.returncode:
            raise SystemExit(f'{name} failed ({result.returncode}):\n{result.stdout}{result.stderr}')
        if result.stdout:
            print(result.stdout, end='')

    text = (native/RUN).read_text()

    def planted(fault):
        name, (old, new) = fault
        if text.count(old) != 1:
            return f'{name}: its text is there {text.count(old)} times'
        # The same tree by links, with this one header changed.
        tree = out/'faults'/name.replace(' ', '-').replace(',', '')
        shutil.rmtree(tree, ignore_errors=True)
        for folder in ('native', 'runtime', 'tests'):
            (tree/folder).mkdir(parents=True)
            for p in (native/folder).iterdir():
                if p.is_file() and p.suffix in ('.hpp', '.cpp', '.h', '.inc'):
                    (tree/folder/p.name).symlink_to(p)
        (tree/RUN).unlink()
        (tree/RUN).write_text(text.replace(old, new))
        built = subprocess.run(['clang++', *common, '-Wno-unused', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                                str(tree/'tests/native_warp_test.cpp'), '-o', str(tree/'test')], text=True, capture_output=True)
        if built.returncode:
            return f'{name}: does not compile\n{built.stderr[-2000:]}'
        found = subprocess.run([str(tree/'test')], text=True, capture_output=True)
        if not found.returncode:
            return f'{name}: not found'
        shutil.rmtree(tree)
        return None

    if not args.no_faults:
        with ThreadPoolExecutor(4) as pool:
            missed = [m for m in pool.map(planted, FAULTS.items()) if m]
        if missed:
            raise SystemExit('Planted faults:\n'+'\n'.join(missed))
        print(f'PASS planted faults: all {len(FAULTS)} of warp_run.hpp found')
    changed = [p for p in inputs if sha(p) != hashes[str(p.relative_to(ROOT))]]
    if changed:
        raise SystemExit('Inputs changed during the run: '+', '.join(map(str, changed)))
    print('PASS native warp: host equality and ARM compile')


if __name__ == '__main__':
    main()
