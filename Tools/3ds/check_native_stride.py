"""Check the physical PICA fetch layout in a saved DuskLight GPU hang."""
from pathlib import Path
from gpu_hang_report import chunks,words,replay
import argparse

def fetch(regs,slot):
    fmt=regs[0x201] | (regs[0x202]&0xffff)<<32
    word=0x204+3*slot
    order=regs[word] | (regs[word+1]&0xffff)<<32
    declared=regs[word+1]>>16&255
    count=regs[word+1]>>28
    if count>12:raise ValueError('Invalid loader count')
    used=0
    for n in range(count):
        attr=order>>(4*n)&15
        if attr>=12:
            align,size=4,4*(attr-11)
        else:
            kind=fmt>>(4*attr)&15
            align=(1,1,2,4)[kind&3]
            size=align*((kind>>2)+1)
        used=(used+align-1)//align*align+size
    return declared,used

def audit(path):
    c=chunks(path.read_bytes())
    r=words(c['PREG']);table=words(c['PLST']);start=table[2]
    draws=0
    failures=[]
    def check(regs,trigger):
        nonlocal draws
        draws+=1
        for slot in range(12):
            if not regs[0x205+slot*3]>>28:continue
            declared,used=fetch(regs,slot)
            if declared!=used:failures.append((draws,regs[0x228],slot,declared,used))
    for addr,length in zip(table[2::2],table[3::2],strict=True):
        span=c['PICT'][addr-start:addr-start+length]
        if len(span)!=length:raise ValueError('Missing list data')
        replay(r,words(span),check)
    if not draws:raise ValueError('No physical draws')
    return draws,failures
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('records',nargs='+',type=Path)
    failed=False
    for path in p.parse_args().records:
        n,errors=audit(path)
        print(path.name,n,'draws,',len(errors),'invalid buffers',errors[:12])
        failed |= bool(errors)
    raise SystemExit(int(failed))
