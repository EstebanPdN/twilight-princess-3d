#!/usr/bin/env python3
"""The lights of grass and flowers: the game's two functions against GX's sums and the native contracts, and with planted faults."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_repeated_work import SOURCE, function, read

NATIVE = SOURCE / 'platforms/3ds'
FAULTS = {
    'a light held off keeps its place': ('cut_lights.inc', 'if (k1 <= 1048576.0f && k2 <= 1048576.0f) {', 'if (true) {'),
    'every steep light left out': ('cut_lights.inc', 'if (k1 <= 1048576.0f && k2 <= 1048576.0f) {', 'if (k1 <= 1048576.0f && k2 <= 0.0f) {'),
    'the cone forgotten': ('cut_plants.inc', 'point.angle={l.angle[0],l.angle[1],l.angle[2]};', ''),
    'the way a cone points forgotten': ('cut_plants.inc', 'point.direction={l.direction[0],l.direction[1],l.direction[2]};', ''),
    'the falloff forgotten': ('cut_plants.inc', 'point.falloff={l.distance[0],l.distance[1],l.distance[2]};', ''),
    'a cone taken once for eight plants': ('cut_plants.inc', 'while(cones&&u.pointCount<3)', 'while(false)'),
}


def main():
    compiler = os.environ.get('CXX', 'clang++')
    cuts = {'cut_lights.inc': function(read('src/d/d_kankyo.cpp'), 'int dKy_nativeGlobalLights('),
            'cut_plants.inc': function(read('src/d/actor/d_grass.inc'), 'void plantLights(')}

    def run(folder, texts):
        folder.mkdir()
        for name, text in texts.items():
            (folder / name).write_text(text)
        built = subprocess.run([compiler, '-std=c++20', '-O1', '-ffp-contract=off', '-fsanitize=address,undefined', '-Wall', '-Wextra', '-I', str(folder),
                                '-I', str(NATIVE / 'native'), str(NATIVE / 'tests/plant_lights_test.cpp'), str(NATIVE / 'native/contracts.cpp'),
                                '-o', str(folder / 'test')], capture_output=True, text=True)
        if built.returncode:
            raise SystemExit(built.stderr[-3000:])
        return subprocess.run([str(folder / 'test')], capture_output=True, text=True, timeout=120)

    with tempfile.TemporaryDirectory(prefix='plant-lights-') as temp:
        temp = Path(temp)
        result = run(temp / 'real', cuts)
        print(result.stdout, end='')
        if result.returncode:
            raise SystemExit(result.stderr or 1)
        for n, (name, (file, old, new)) in enumerate(FAULTS.items()):
            if cuts[file].count(old) != 1:
                raise SystemExit(f'planted fault "{name}": its text is there {cuts[file].count(old)} times')
            if not run(temp / str(n), {**cuts, file: cuts[file].replace(old, new)}).returncode:
                raise SystemExit(f'planted fault "{name}" not found')
    print(f'PASS {len(FAULTS)} planted faults found')


if __name__ == '__main__':
    main()
