"""Join a marked mesh slice to submitted draws from the same process. No actor guesses."""
from collections import Counter
import argparse
import json
from pathlib import Path
from devtools import require
from report import submitted


def slice_of(row):
    return row['ib'],row['x'],row['z'],row['t']


def correlate(reference,sample,tag,names):
    marked,base=submitted(reference,names)
    rows,summary=submitted(sample,names)
    require((base['pid'],base['session'])==(summary['pid'],summary['session']),'different sessions')
    slices={slice_of(r) for r in marked if r['kind']=='indexed' and r['stencil']==tag
            and r['ib'] and r['depth_test']==1 and r['depth_write']==1 and r['colors']==0}
    require(slices,'no marked geometry')
    points=[]
    for i,r in enumerate(rows):
        if r['kind']=='indexed' and slice_of(r) in slices:
            name='mesh:stencil' if r['stencil']==tag else 'mesh:depth' if r['depth_test'] and r['depth_write'] else 'mesh:color'
        elif r['label']:
            name=r['label']
        else:
            continue
        points.append(dict(index=i,queue=r['queue'],submission=r['submit'],name=name,
                           indices=r['x'] if r['kind']=='indexed' else None,
                           textures=json.loads(r['resources'] or '{}'),targets=json.loads(r['targets'] or '{}')))
    return dict(reference_tag=tag,geometry=sorted(slices),summary=summary,points=points)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference',type=Path)
    parser.add_argument('sample',type=Path)
    parser.add_argument('shaders',type=Path)
    parser.add_argument('tag',type=int)
    parser.add_argument('output',type=Path)
    args=parser.parse_args()
    require(1<=args.tag<=255,'invalid stencil value')
    result=correlate(args.reference.read_bytes(),args.sample.read_bytes(),args.tag,json.loads(args.shaders.read_bytes()))
    with args.output.open('x',encoding='utf8') as file:
        json.dump(result,file,indent=2)
    print('index slices:',len(result['geometry']))
    print('events:',dict(Counter(p['name'] for p in result['points'])))
