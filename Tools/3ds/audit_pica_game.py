#!/usr/bin/env python3
"""Reject a full game ELF that still links the GameCube graphics translation layer."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

# libctru uses GX_* for native GSP transfers. Never treat those as Dolphin calls.
API = re.compile(r'^(?:__wrap_|__real_)?(?:__)?(?:GX|GD|GF)[A-Z][A-Za-z0-9_]*(?:$|\()')
LEGACY = (
    ('command processor', 'dusk::native::gx::CommandProcessor::'),
    ('command stream', 'dusk::native::gx::CommandStream::'),
    ('GX state', 'dusk::native::gx::'),
    ('GX worker', 'dusk::native::gxworker::'),
    ('GX front end', 'dusk::native::front::'),
    ('packet replay', 'dusk::native::tape::'),
    ('GX submit', 'dusk::native::drawGxCommand('),
    ('GX initialization', 'dusk::native::initializeGxPica('),
    ('GX planner', 'planPicaMaterial('),
    ('GX geometry', 'submitGxGeometry('),
    ('J3D command generation', 'J3DGDSet'),
)


def group(name):
    if API.match(name):
        return 'Dolphin API'
    # Prefer the enclosing function to the namespaces of argument types.
    hits = [(name.index(prefix), i, category) for i, (category, prefix) in enumerate(LEGACY)
            if prefix in name]
    if hits:
        return min(hits)[2]
    return None


def inspect(elf, tools):
    with elf.open('rb') as stream:
        header = stream.read(20)
        if header[:6] != b'\x7fELF\x01\x01' or header[16:20] != b'\x02\x00\x28\x00':
            raise ValueError('Expected an ARM32 little-endian executable')
        stream.seek(0)
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    nm = subprocess.check_output([tools/'arm-none-eabi-nm', '-C', '-n', elf], text=True)
    groups = defaultdict(list)
    targets = {}
    native = model = game = False
    for row in nm.splitlines():
        match = re.match(r'^([0-9a-f]+)\s+([TtWw])\s+(.+)$', row)
        if not match:
            continue
        address, _, name = match.groups()
        native |= name.startswith('dusk::pica::Renderer::emit(')
        model |= name.startswith('J3DModel::drawNativeShape(')
        game |= name == 'main'
        category = group(name)
        if category:
            groups[category].append(name)
            targets[int(address, 16)] = name
    if not (native and model and game):
        raise ValueError('Missing game, model dispatch or PICA symbols. Use an unstripped full native game ELF.')
    # Count direct branch sites separately from symbol presence. Indirect calls
    # and inlining are not visible here. Site counts are not execution counts.
    edges = Counter()
    label = re.compile(r'^[0-9a-f]+ <(.*)>:$')
    branch = re.compile(r'^\s*[0-9a-f]+:\s+b(?:l|lx)?(?:eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)?\s+([0-9a-f]+)\s+<')
    with subprocess.Popen([tools/'arm-none-eabi-objdump', '-d', '-C', '--no-show-raw-insn', elf],
                          stdout=subprocess.PIPE, text=True, errors='replace') as proc:
        caller = ''
        for row in proc.stdout:
            if '<' not in row:
                continue
            fn = label.match(row)
            if fn:
                caller = fn[1]
                origin = group(caller)
                continue
            hit = branch.match(row)
            if hit and caller and not origin:
                target = targets.get(int(hit[1], 16))
                if target:
                    edges[caller, target] += 1
        if proc.wait():
            raise ValueError('Incomplete disassembly')
    return dict(status='blocked' if groups else 'no_known_symbols', sha256=digest,
                scope='Static linked code only. Indirect calls, inlined code, runtime use and timing are not measured.',
                counts={k:len(v) for k,v in groups.items()}, symbols=dict(groups),
                direct_sites=sum(edges.values()),
                callers=[dict(caller=a, target=b, sites=n) for (a,b), n in edges.most_common()])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--elf', type=Path, required=True)
    ap.add_argument('--output', type=Path, required=True)
    args = ap.parse_args()
    sdk = Path(os.environ.get('DEVKITARM', Path.home()/'devkitpro/devkitARM'))
    report = inspect(args.elf, sdk/'bin')
    with args.output.open('x') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')
    print(report['status'], report['counts'], 'direct sites', report['direct_sites'])
    return int(bool(report['counts']))


if __name__ == '__main__':
    raise SystemExit(main())
