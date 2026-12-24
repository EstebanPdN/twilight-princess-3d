"""Exercise private model bytes and small synthetic corruption controls."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib
from model_ranges import pack

NATIVE=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'


def test(real=None,packed=None):
    names=re.findall(r'"([0-9a-f]{64})"',(NATIVE/'warm_banks.hpp').read_text())
    assert len(names)==len(set(names))==5
    with tempfile.TemporaryDirectory(prefix='dusk-warm-') as tmp:
        root=Path(tmp)
        binary=root/'unit'
        subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-O1','-fsanitize=address,undefined',
                        '-I',NATIVE,'-I',NATIVE.parent/'tests/native_engine_stubs','-I',NATIVE.parent,
                        '-I',Path(os.environ.get('DEVKITPRO',Path.home()/'devkitpro'))/'libctru/include',
                        NATIVE.parent/'tests/warm_banks_test.cpp',
                        *(NATIVE/(x+'.cpp') for x in ['pack','texture_pack','material_pack','contracts','model_plan','asset_pack']),
                        '-o',binary],check=True)
        def check(count):
            subprocess.run([binary,root,str(count),'synthetic'],check=True)
        check(0)
        def write(i,size,identity=None,damage=False):
            b=bytearray(size)
            if size>=128:
                b[:8]=b'DUSKNA01'
                b[24:56]=bytes.fromhex(names[i if identity is None else identity])
                struct.pack_into('<I',b,124,zlib.crc32(b[:124]+b[128:]))
                if damage:b[-1]^=1
            (root/(names[i]+'.dna')).write_bytes(b)
        write(0,129)
        write(1,512,damage=True)
        write(2,512,0)
        write(3,127)
        write(4,327681)
        check(1)
        write(1,327680-144)
        write(2,128)
        check(2)
        for i,n in enumerate([61760,62416,113968,57968,29280]):write(i,n)
        check(5)
        # Build a valid envelope for grouping. The warm test uses deliberately
        # minimal model payloads and only verifies the identity and checksum.
        source=root/'models'
        source.mkdir()
        target=root/'groups'
        for file in root.glob('*.dna'):
            payload=bytearray(file.read_bytes())
            struct.pack_into('<II',payload,8,1,len(payload))
            struct.pack_into('<I',payload,124,zlib.crc32(payload[:124]+payload[128:]))
            (source/file.name).write_bytes(payload)
        (source/'._extra.dna').write_bytes(b'AppleDouble')
        assert pack(source,target)==(5,1,325392)
        for a,b in ((source,target),(source,source),(source,source/'inside')):
            try:pack(a,b)
            except ValueError:pass
            else:raise AssertionError('packed data must not overwrite the source or prior output')
        subprocess.run([binary,target,source,'packed'],check=True)
        subprocess.run([binary,target,'5','synthetic'],check=True)
        index=target/'models.dnx'
        valid=index.read_bytes()
        def corrupt(offset,value):
            b=bytearray(valid)
            struct.pack_into('<I',b,offset,value)
            struct.pack_into('<I',b,12,zlib.crc32(b[16:]))
            return b
        for bad in (b'',valid[:-1],valid+b'x',b'X'+valid[1:],valid[:-1]+b'X',corrupt(8,4097),
                    corrupt(48,1),corrupt(52,127),corrupt(88,0),corrupt(92,1<<25)):
            index.write_bytes(bad)
            subprocess.run([binary,target,'0','invalid'],check=True)
        index.write_bytes(valid)
        chunk=target/'models.000'
        payload=chunk.read_bytes()
        for damaged in (b'',payload[:-1],payload+b'x'):
            chunk.write_bytes(damaged)
            subprocess.run([binary,target,'0','invalid'],check=True)
        chunk.unlink()
        subprocess.run([binary,target,'0','invalid'],check=True)
        for name in names:
            (target/(name+'.dna')).write_bytes((source/(name+'.dna')).read_bytes())
        subprocess.run([binary,target,'5','invalid'],check=True)
        chunk.write_bytes(payload)
        index.write_bytes(valid[:-1])
        subprocess.run([binary,target,'5','invalid'],check=True)
        index.write_bytes(valid)
        subprocess.run([binary,target,'0','retry'],check=True)
        if real:
            subprocess.run([binary,real,'5','real'],check=True)
            if packed:
                subprocess.run([binary,packed,real,'packed'],check=True)
                subprocess.run([binary,packed,'5','real'],check=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--real',type=Path)
    parser.add_argument('--packed',type=Path)
    args=parser.parse_args()
    test(args.real,args.packed)
