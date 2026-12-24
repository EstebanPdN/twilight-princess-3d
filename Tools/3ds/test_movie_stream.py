#!/usr/bin/env python3
"""Check movie input bounds, GX colour, stereo queue and optional local-disc parity."""
import argparse, hashlib, os, subprocess, tempfile
from pathlib import Path
from list_stage_spawns import read_fst

ROOT=Path(__file__).resolve().parents[2]
# SHA-256 of each frame's native I8 planes followed by the decoded int16 PCM
# in Dolphin order. Generated independently with the earlier codecs.
DIGEST='ecc043889775a9c2bbe1092f263c58635ee46a0a55153fa9e639cd4a13ef64f0'

def run():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--disc',type=Path)
    ap.add_argument('--full',action='store_true')
    ap.add_argument('--bundle',type=Path,help='Optional local data.twilight for the player lifecycle')
    args=ap.parse_args()
    disc=args.disc or next((p for p in (ROOT/'twilight.iso',ROOT.parents[1]/'twilight.iso') if p.is_file()),None)
    cfg=[]
    if disc:
        with disc.open('rb') as stream:
            offset,size=read_fst(stream)['/Movie/demo_movie98_00.thp']
        cfg=[str(disc),str(offset),str(size)]
    elif args.full:ap.error('--full requires a local disc')
    native=ROOT/'Source/platforms/3ds'
    aurora=ROOT/'Source/extern/aurora'
    with tempfile.TemporaryDirectory(prefix='dusk-movie-') as scratch:
        exe=Path(scratch)/'movie'
        sources=[native/'tests/movie_stream_test.cpp',aurora/'lib/dolphin/thp/THPDec.cpp',aurora/'lib/dolphin/thp/THPAudio.cpp']
        common=['clang++','-std=c++20','-ffp-contract=off','-pthread','-DTARGET_PC=1','-DDUSK_TARGET_3DS=1',
                '-I'+str(aurora/'include'),'-Wall','-Wextra','-Werror','-fno-omit-frame-pointer',*map(str,sources),'-o',str(exe)]
        for flags in [['-O1','-g','-fsanitize=address,undefined'],['-O1','-g','-fsanitize=thread']]:
            subprocess.run(common+['-DDUSK_GAME_DIAGNOSTICS=1']+flags,check=True,timeout=180)
            command=[str(exe)]
            if cfg and 'thread' not in flags[-1]:command+=cfg+['0']
            subprocess.run(command,check=True,timeout=180,env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1','TSAN_OPTIONS':'halt_on_error=1'})
        if args.bundle:
            # Each host run receives a private, empty SD directory. The
            # lifecycle harness links the local source there read-only.
            player=Path(scratch)/'movie-player'
            source=ROOT/'Source'
            test=[*common[:common.index(str(sources[0]))],'-DDUSK_GAME_EXTERN=extern',
                  '-I'+str(source/'include'),'-I'+str(source/'libs/JSystem/include'),
                  '-I'+str(aurora/'include/dolphin'),str(native/'tests/movie_lifecycle_test.cpp'),
                  str(native/'tests/host_thread_backend.cpp'),str(native/'runtime/movie.cpp'),
                  str(native/'runtime/disc.cpp'),str(native/'runtime/data_file.cpp'),*map(str,sources[1:]),'-o',str(player)]
            modes=[['-O1','-g','-fsanitize=address,undefined'],['-O1','-g','-fsanitize=thread']]
            if args.full:modes.append(['-O2'])
            for flags in modes:
                diagnostics=[] if flags==['-O2'] else ['-DDUSK_GAME_DIAGNOSTICS=1']
                subprocess.run(test+diagnostics+flags,check=True,timeout=180)
                subprocess.run([str(player),str(args.bundle.resolve(strict=True)),str(int(flags==['-O2']))],cwd=scratch,
                               check=True,timeout=240,env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1','TSAN_OPTIONS':'halt_on_error=1'})
        if args.full:
            subprocess.run(common+['-O2'],check=True,timeout=180)
            with subprocess.Popen([str(exe),*cfg,'1'],stdout=subprocess.PIPE) as proc:
                digest=hashlib.sha256()
                while block:=proc.stdout.read(1024*1024):digest.update(block)
                if proc.wait(timeout=180):raise RuntimeError('movie validation failed')
                if digest.hexdigest()!=DIGEST:raise ValueError('decoded video or PCM differs from the reference')
                print('complete local-disc comparison',digest.hexdigest())
    print('PASS 16777216 colour combinations, 96000 addresses, 2009 queued slices with independent readers',
          'and disc boundaries' if cfg else '(local disc not supplied)')
if __name__=='__main__':run()
