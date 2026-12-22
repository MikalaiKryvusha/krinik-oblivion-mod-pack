"""KrinikOblivionDevTools local controller. Windows capture, portable offline analysis."""
from collections import Counter,defaultdict
from contextlib import contextmanager
from pathlib import Path
import argparse
import ctypes as C
import json
import mmap
import os
import secrets
import struct
import sys
import time

HEADER=struct.Struct('<16I')
ROW=struct.Struct('<II7Q')
MAGIC=0x3154444b
CAPACITY=1<<20
DEFS=1<<17
OFFSET=HEADER.size+DEFS*ROW.size
SIZE=OFFSET+CAPACITY*ROW.size
NAME='KrinikOblivionDevTools'
MARKER=b'KOMP_CAPTURE_V1'
KINDS={1:'reset',2:'close',3:'submit',4:'pipeline',5:'index',6:'draw',7:'indexed',
       8:'dispatch',9:'indirect',10:'targets',11:'stencil',12:'transition',13:'copy',
       14:'rtv',15:'dsv',16:'compute_table',17:'texture_copy',18:'view',19:'compute_root',
       20:'graphics_root',21:'graphics_table',22:'target_resource',32:'state',33:'shader',
       34:'unknown_stream',35:'heap',36:'range'}


def require(condition,message):
    if not condition:
        raise ValueError(message)


def header(blob):
    require(len(blob)>=64,'truncated header')
    h=HEADER.unpack_from(blob)
    require(h[:2]==(MAGIC,2) and h[3]==SIZE and h[12:14]==(CAPACITY,DEFS),'unsupported recording')
    return h


def marker(game,enable):
    win=game/'OblivionRemastered/Binaries/Win64'
    plugin=win/'OBSE/Plugins'/f'{NAME}.dll'
    require(plugin.is_file() and (win/'OblivionRemastered-Win64-Shipping.exe').is_file(),'missing plugin or game')
    target=plugin.with_suffix('.once')
    if target.exists():
        require(target.read_bytes()==MARKER,'unknown marker, leaving intact')
        if enable:
            target.touch()
        else:
            target.unlink()
    elif enable:
        with target.open('xb') as file:
            file.write(MARKER)
    print('armed for next launch (5 min)' if enable else 'next launch disabled')


@contextmanager
def session(pid):
    require(0<pid<2**32,'invalid PID')
    api=C.WinDLL('kernel32',use_last_error=True)
    api.OpenFileMappingW.argtypes=[C.c_uint32,C.c_int,C.c_wchar_p]
    api.OpenFileMappingW.restype=C.c_void_p
    api.CreateMutexW.argtypes=[C.c_void_p,C.c_int,C.c_wchar_p]
    api.CreateMutexW.restype=C.c_void_p
    api.WaitForSingleObject.argtypes=[C.c_void_p,C.c_uint32]
    api.CloseHandle.argtypes=[C.c_void_p]
    api.ReleaseMutex.argtypes=[C.c_void_p]
    name=f'Local\\{NAME}.{pid}'
    handle=api.OpenFileMappingW(6,False,name)
    if not handle:
        raise ValueError(f'no active DevTools mapping for PID {pid}')
    try:
        mutex=api.CreateMutexW(None,False,name+'.controller')
        require(mutex,'cannot acquire controller')
        try:
            require(api.WaitForSingleObject(mutex,0) in (0,128),'another controller owns the recording')
            try:
                with mmap.mmap(-1,SIZE,tagname=name) as mem:
                    require(header(mem)[2]==pid,'wrong session')
                    yield mem
            finally:
                api.ReleaseMutex(mutex)
        finally:
            api.CloseHandle(mutex)
    finally:
        api.CloseHandle(handle)


def stop(mem):
    struct.pack_into('<I',mem,16,0)
    deadline=time.monotonic()+2
    while header(mem)[5]:
        require(time.monotonic()<deadline,'active writers did not finish')
        time.sleep(.001)


def capture(mem,limit,action):
    require(0<limit<=CAPACITY,'invalid row limit')
    require(header(mem)[11]==2,'Direct3D 12 recorder is not ready')
    stop(mem)  # Also drains abandoned requests from a terminated controller.
    epoch=secrets.randbelow(0x7ffffffe)+1
    struct.pack_into('<III',mem,24,0,limit,0)
    initial=header(mem)[9]
    struct.pack_into('<I',mem,16,epoch)
    try:
        action()
    finally:
        stop(mem)
    h=list(header(mem))
    require(not h[8] and h[6]<=limit,'event buffer full, retry with fewer milliseconds')
    require(not h[10] and h[9]<=DEFS,'definition table full, restart before retry')
    require(h[6]>0,'no graphics events in interval')
    h[4]=epoch
    h[5]=initial  # Frozen file only. The live field counts outstanding writers.
    blob=HEADER.pack(*h)+mem[64:64+64*h[9]]+mem[OFFSET:OFFSET+64*h[6]]
    parse(blob)
    return blob


def parse(blob):
    h=header(blob)
    epoch,initial,count,limit,overflow,defs,lost,status=h[4:12]
    require(epoch and initial<=defs and not overflow and not lost and status==2 and h[15],'incomplete capture')
    require(0<count<=limit<=CAPACITY and defs<=DEFS,'invalid event counts')
    require(len(blob)==64*(1+count+defs),'record length mismatch')
    rows=memoryview(blob)[64:]
    for i,(stamp,kind,*_) in enumerate(ROW.iter_unpack(rows)):
        require(kind in KINDS and (kind>=32)==(i<defs),'invalid event class')
        require(stamp==(1 if i<defs else epoch),'partial record')
    return h,rows[:defs*64],rows[defs*64:]


def describe(mem):
    h=header(mem)
    print(json.dumps(dict(pid=h[2],status=h[11],active=bool(h[4]),rows=h[6],
                          overflow=h[8],definitions=h[9],lost=h[10],view_misses=h[14],bytes=h[3])))


def save(filename,blob):
    filename.parent.mkdir(parents=True,exist_ok=True)
    with filename.open('xb') as out:
        out.write(blob)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    commands=parser.add_subparsers(dest='command',required=True)
    for name in ['arm','disarm']:
        commands.add_parser(name).add_argument('game',type=Path)
    for name in ['status','capture','cancel']:
        cmd=commands.add_parser(name)
        cmd.add_argument('pid',type=int)
        if name=='capture':
            cmd.add_argument('output',type=Path)
            cmd.add_argument('--ms',type=int,default=150,choices=None)
            cmd.add_argument('--limit',type=int,default=CAPACITY)
    analyze=commands.add_parser('analyze')
    analyze.add_argument('record',type=Path)
    analyze.add_argument('--shaders',type=Path)
    analyze.add_argument('--draws',type=Path)
    args=parser.parse_args()
    if args.command in ('arm','disarm'):
        marker(args.game,args.command=='arm')
    elif args.command=='analyze':
        from report import analyze_file
        analyze_file(args.record,args.shaders,args.draws)
    else:
        with session(args.pid) as mem:
            if args.command=='capture':
                require(1<=args.ms<=2000 and not args.output.exists(),'choose 1..2000 ms and an unused output')
                save(args.output,capture(mem,args.limit,lambda:time.sleep(args.ms/1000)))
            if args.command=='cancel':
                stop(mem)
            describe(mem)


if __name__=='__main__':
    try:
        main()
    except (OSError,ValueError) as exc:
        sys.exit(str(exc))
