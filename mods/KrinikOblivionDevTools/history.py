"""List every recorded command that can change one resource between two reads of the water trace."""
from pathlib import Path
import argparse
import json
from report import submitted
from correlate import slice_of
from devtools import require
from water import check

WRITABLE={0x4:'render target',0x8:'unordered access',0x10:'depth write',0x400:'copy destination'}


def writers(rows,resource,start,stop):
    """Bindings alone are not evidence. Heap slots past the declared inputs keep stale resources.
    A write needs a writable state, so follow the transitions and keep commands inside those windows."""
    state=None
    found=[]
    windows=[]
    for i in range(start,stop):
        r=rows[i]
        if r['kind']=='transition' and r['x']==resource:
            require(state is None or r['y']==state,f'unobserved transition before row {i}')
            state=r['z']
            if state in WRITABLE:
                windows.append((i,WRITABLE[state]))
        elif r['kind'] in ('copy','texture_copy') and r['x']==resource:
            found.append((i,'copy',r['y']))
        elif r['kind'] in ('draw','indexed','indirect') and state==0x4:
            if resource in json.loads(r['targets'] or '{}').values():
                found.append((i,'draw',r['shader']))
        elif r['kind'] in ('dispatch','indirect') and state==0x8:
            if any(k[0]=='u' and v==resource for k,v in json.loads(r['resources'] or '{}').items()):
                found.append((i,'dispatch',r['shader']))
    return found,windows


def report(reference,records,names,tag):
    marked,_=submitted(reference.read_bytes(),names)
    slices={slice_of(r) for r in marked if r['kind']=='indexed' and r['stencil']==tag and
            r['ib'] and r['colors']==0 and r['depth_test'] and r['depth_write']}
    total=0
    for path in records:
        raw=path.read_bytes()
        frames=check(submitted(raw,names)[0],slices)
        rows,_=submitted(raw)   # No label filter. Every binding is resolved.
        for now,later in zip(frames,frames[1:]):
            found,windows=writers(rows,now['history'],now['mesh_depth'],later['mesh_depth'])
            total+=1
            require(found==[(now['copy_to_history'],'copy',rows[now['copy_to_history']]['y'])],
                    f'extra history writers in {path.name}: {found}')
            print(path.name,'copy',now['copy_to_history'],'only writer. Writable windows',windows)
    print('PASS',total,'complete frame intervals')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('shaders',type=Path)
    parser.add_argument('reference',type=Path)
    parser.add_argument('tag',type=int)
    parser.add_argument('records',nargs='+',type=Path)
    args=parser.parse_args()
    report(args.reference,args.records,json.loads(args.shaders.read_bytes()),args.tag)
