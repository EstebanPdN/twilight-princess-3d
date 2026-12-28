#!/usr/bin/env python3
"""Check the native draw queue's portable part (runtime/native_queue.cpp):
order, payload bytes and 8-byte alignment of every record, the game thread
taking over what the worker has not drawn, wraps, ring-full partial drains and
overlaps; draws that read the game's memory, which the game rewrites while the
queue is at work (Queue::borrowing); the short laps of a drawing side that
keeps up (Queue::place); twelve planted faults; ASan/UBSan and ThreadSanitizer
builds, plus an ARM compile. Build outputs go to a temporary folder that is
deleted afterwards."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[2]
REWROTE='reads memory the game rewrote'
MISSED='FAIL' # Whichever check meets it first.
# What is broken in native_queue.cpp, and what the test says of it.
FAULTS=(('no record borrows','loans_[loanCount_++]=loan;return;','return;',REWROTE),
        ('the first loan of a place stands for all','{known.end=head_;return;}','return;',MISSED),
        ('drawn while its record is still to come','return behind(consumed)<=behind(end);','return behind(consumed)<=behind(end)+48;',REWROTE),
        ('a wrapped ring read as a straight one','return behind(consumed)<=behind(end);','(void)behind;return consumed>=end;',REWROTE),
        ('only the start of the memory counts','if(first>=loan.to||','if(first>=loan.from+4||',REWROTE),
        ('memory right behind a loan counts too','if(first>=loan.to||','if(first>loan.to||','q.borrowing('),
        ('a loan without room is lost','last={std::min(last.from,loan.from),std::max(last.to,loan.to),head_};','last.end=head_;',MISSED),
        ('a lap that ends forgets a loan','if(head_==tail.load(std::memory_order_acquire)){','{',REWROTE),
        ('a drawn loan outlives its lap','loanCount_=0; // everything','// everything','q.borrowing('),
            ('a lap that starts over records still to be drawn','if(head_>=consumed&&consumed>words)','if(head_>=consumed&&consumed)','FAIL'),
            ('the game thread asks for the GPU in vain','gameWants_.store(true,std::memory_order_release);','','FAIL'),
            ('a lap without its wrap record','ring_[head_]=header(Kind::wrap,1);','','FAIL'))

def main():
    native=ROOT/'Source/platforms/3ds'
    sources=[native/'tests/native_queue_test.cpp',native/'runtime/native_queue.cpp']
    common=['-std=c++20','-Wall','-Wextra','-Werror','-fno-strict-aliasing','-DDUSK_TEST_QUEUE_DRAFT=1']
    arm=[str(Path(os.environ.get('DEVKITARM',Path.home()/'devkitpro/devkitARM'))/'bin/arm-none-eabi-g++'),*common,'-O2','-march=armv6k',
         '-mtune=mpcore','-mfloat-abi=hard','-mfpu=vfp','-mtp=soft','-fno-short-enums','-D__3DS__']
    with tempfile.TemporaryDirectory() as out:
        out=Path(out)
        commands=[['clang++',*common,'-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',*map(str,sources),'-o',str(out/'test')],
                  ['clang++',*common,'-O1','-g','-fsanitize=thread',*map(str,sources),'-o',str(out/'test-tsan')],
                  [*arm,'-c',str(native/'runtime/native_queue.cpp'),'-o',str(out/'native-queue-arm.o')],
                  ['clang++',*[x for x in common if not x.startswith('-DDUSK_TEST_QUEUE_DRAFT')],
                   '-O2',*map(str,sources),'-o',str(out/'ordinary')]]
        for command in commands:subprocess.run(command,check=True,timeout=300)
        env={**os.environ,'ASAN_OPTIONS':'halt_on_error=1:abort_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1',
             'TSAN_OPTIONS':'halt_on_error=1'}
        for run in [[str(out/'ordinary')],[str(out/'test')],[str(out/'test-tsan'),'threads']]:subprocess.run(run,check=True,timeout=600,env=env)
        # What Queue::borrowing() and the short laps rest on, broken one piece at a time.
        for n,(name,old,new,said) in enumerate(FAULTS):
            wrong=out/f'fault{n}';shutil.copytree(native/'runtime',wrong/'runtime',ignore=lambda d,names:[x for x in names if not x.startswith('native_queue')])
            (wrong/'tests').mkdir();shutil.copy(sources[0],wrong/'tests');broken=wrong/'runtime/native_queue.cpp';text=broken.read_text()
            if text.count(old)!=1:raise SystemExit(f'test_native_queue: fail (no place for the fault: {name})')
            broken.write_text(text.replace(old,new))
            subprocess.run(['clang++',*common,'-O2',str(wrong/'tests/native_queue_test.cpp'),str(wrong/'runtime/native_queue.cpp'),'-o',str(wrong/'test')],check=True,timeout=300)
            done=subprocess.run([str(wrong/'test')],timeout=600,env=env,capture_output=True,text=True)
            if not done.returncode or said not in done.stdout:raise SystemExit(f'test_native_queue: fail (fault not caught: {name})')
            print('fault caught:',name)
    print('test_native_queue: pass')

if __name__=='__main__':
    try:main()
    except subprocess.SubprocessError as error:print('test_native_queue: fail',error);sys.exit(1)
