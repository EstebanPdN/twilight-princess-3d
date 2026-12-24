"""Group already converted DuskLight model files for smaller FAT directories.

Use a fresh private output. Never modify the source or replace an existing
index. Copy other native resources once. The index is the last file published.
"""
from pathlib import Path
import argparse
import re
import shutil
import struct
import zlib

LIMIT=32<<20
MAX_COUNT=4096


def bank(path):
    if not re.fullmatch('[a-f0-9]{64}[.]dna',path.name) or not 128<=path.stat().st_size<=16<<20:
        raise ValueError(f'invalid model file {path.name}')
    key=bytes.fromhex(path.stem)
    data=path.read_bytes()
    if (data[:8]!=b'DUSKNA01' or struct.unpack_from('<II',data,8)!=(1,len(data))
            or data[24:56]!=key or zlib.crc32(memoryview(data)[128:],zlib.crc32(data[:124]))!=
            struct.unpack_from('<I',data,124)[0]):
        raise ValueError(f'model header or checksum mismatch {path.name}')
    return key,data


def pack(source,dest):
    source=source.resolve(strict=True)
    dest=dest.resolve()
    if source==dest or source in dest.parents or dest in source.parents:
        raise ValueError('keep original and packed data separate')
    files=sorted(source.iterdir())
    if any(f.is_symlink() or not f.is_file() for f in files):raise ValueError('expected flat native data')
    models=[p for p in files if p.suffix.lower()=='.dna' and not p.name.startswith('._')]
    if not 1<=len(models)<=MAX_COUNT:raise ValueError('unexpected bank count')
    dest.mkdir(exist_ok=True)
    if any(dest.iterdir()):raise ValueError('output is not empty')
    for p in files:
        if p.suffix.lower()=='.dna' or p.name.startswith('.'):continue
        if re.fullmatch(r'models[.](dnx|[0-9]{3})',p.name,re.I):raise ValueError('mixed source layouts')
        with p.open('rb') as src,(dest/p.name).open('xb') as dst:shutil.copyfileobj(src,dst,1<<20)
    part,offset,total=-1,0,0
    table=bytearray()
    stream=None
    try:
        for p in models:
            key,data=bank(p)
            if stream is None or offset+len(data)>LIMIT:
                if stream:stream.close()
                part+=1
                if part>=128:raise ValueError('too many model chunks')
                offset=0
                stream=(dest/f'models.{part:03}').open('xb')
            table.extend(struct.pack('<32sII',key,part*LIMIT+offset,len(data)))
            stream.write(data)
            offset+=len(data);total+=len(data)
    finally:
        if stream:stream.close()
    # Verify published bytes against the original model before exposing the index.
    for p,(key,start,size) in zip(models,struct.iter_unpack('<32sII',table),strict=True):
        with (dest/f'models.{start//LIMIT:03}').open('rb') as stream:
            stream.seek(start%LIMIT)
            if p.stem!=key.hex() or stream.read(size)!=p.read_bytes():raise ValueError('readback failed')
    with (dest/'models.dnx').open('xb') as out:
        out.write(struct.pack('<8sII',b'DUSKMR01',len(models),zlib.crc32(table)))
        out.write(table)
    return len(models),part+1,total


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path)
    parser.add_argument('dest',type=Path)
    n,parts,size=pack(**vars(parser.parse_args()))
    print(f'{n} models in {parts} files, {size} bytes verified')
