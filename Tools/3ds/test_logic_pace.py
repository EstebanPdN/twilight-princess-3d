#!/usr/bin/env python3
"""Host test of logic and presentation pace (tick-pace.txt and picture-rate.txt), with faults planted in
the clock that counts refreshes (I-PACE-13): the property test must find each."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'Build/3ds-host-contracts/logic-pace'
HEADER = ROOT / 'Source/platforms/3ds/runtime/logic_pace.hpp'
FAULTS = {
    'the refresh of the last paint': ('return left>0?now+unsigned(left):now;', 'return now+left-interval;'),
    'the refresh that shows now': ('return left>0?now+unsigned(left):now;', 'return now;'),
    'a refresh too soon': ('paintedAt+interval-count', 'paintedAt+interval-1-count'),
    'a refresh too late': ('paintedAt+interval-count', 'paintedAt+interval+1-count'),
    'late pictures forgiven': ('return left>0?now+unsigned(left):now;', 'return now+left;'),
    'always two refreshes': ('paintedAt+interval-count', 'paintedAt+2-count'),
    'the count does not wrap': ('std::int64_t(std::bit_cast<std::int32_t>(count-std::uint32_t(now)))', 'std::int64_t(count)-std::int64_t(std::uint32_t(now))'),
    'a paint where there was none': ('if(!painted)return now;', ''),
    'one clock goes on in the other': ('if(frequency!=perSecond)reset();', ''),
    'the tick keeps its length': ('frequency=perSecond;period=length;', 'frequency=perSecond;if(!period)period=length;'),
    'starts anew at every picture': ('if(frequency!=perSecond)reset();', 'reset();'),
}


def planted(entry):
    n, (name, (old, new)) = entry
    text = HEADER.read_text()
    if text.count(old) != 1:
        raise SystemExit(f'planted fault "{name}": its text is there {text.count(old)} times')
    folder = BUILD / f'fault-{n}'
    folder.mkdir(exist_ok=True)
    (folder / 'logic_pace.hpp').write_text(text.replace(old, new))
    subprocess.run(['clang++', '-std=c++20', '-O1', f'-DLOGIC_PACE="{folder / "logic_pace.hpp"}"',
                    str(ROOT / 'Source/platforms/3ds/tests/logic_pace_property_test.cpp'), '-o', str(folder / 'test')],
                   cwd=ROOT, check=True)
    if not subprocess.run([str(folder / 'test'), '20'], capture_output=True, timeout=60).returncode:
        raise SystemExit(f'planted fault "{name}" not found')


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    exe = BUILD / 'logic-pace-test'
    subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-Wall', '-Werror',
                    str(ROOT / 'Source/platforms/3ds/tests/logic_pace_test.cpp'), '-o', str(exe)],
                   cwd=ROOT, check=True)
    result = subprocess.run([str(exe)], cwd=ROOT, check=True, capture_output=True, text=True)
    # Property tests: random sequences from fixed seeds (docs/INVARIANTS.md I-PACE-*).
    prop = BUILD / 'logic-pace-property-test'
    subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-Wall', '-Werror',
                    str(ROOT / 'Source/platforms/3ds/tests/logic_pace_property_test.cpp'), '-o', str(prop)],
                   cwd=ROOT, check=True)
    properties = subprocess.run([str(prop), '200'], cwd=ROOT, check=True, capture_output=True, text=True)
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(planted, enumerate(FAULTS.items())))
    print(json.dumps({'status': 'pass', 'origin': 'host synthetic',
                      'output': result.stdout.strip().splitlines() + properties.stdout.strip().splitlines()
                      + [f'{len(FAULTS)} planted faults found']},
                     indent=2))


if __name__ == '__main__':
    main()
