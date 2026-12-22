"""Verify Rumare linkage across complete same-queue spans of an inspected SM6 capture."""
from pathlib import Path
import argparse
import json
from devtools import require
from report import submitted
from correlate import slice_of


def check(rows,slices):
    def tagged(i,name):
        return rows[i]['label']==name
    def shader(i):
        return rows[i]['label'].split('#')[0]
    def texture(i,reg):
        usage=json.loads(rows[i]['resources'] or '{}')
        require(usage.get(reg),f'unknown binding {reg} at row {i}')
        return usage[reg]
    def target(i,name):
        values=json.loads(rows[i]['targets'] or '{}')
        require(values.get(name),f'unknown target {name} at row {i}')
        return values[name]
    starts=[i for i,r in enumerate(rows) if r['kind']=='indexed' and r['colors']==1
            and r['depth_test'] and r['depth_write'] and slice_of(r) in slices]
    require(len({rows[i]['queue'] for i in starts})==1,'no unambiguous depth queue')
    # Combine multiple sections of a single mesh. Bracket each cycle by its first HZB.
    frames=[]
    current=None
    for start in starts:
        if current is None or any(shader(i)=='HZBBuildCS' for i in range(current,start)):
            frames.append(start)
            current=start
    require(len(frames)>=2,'need two depth draws separated by an HZB pass')
    result=[]
    for begin,end in zip(frames,frames[1:]):
        queue=rows[begin]['queue']
        require(rows[end]['queue']==queue and rows[begin]['gaps']==rows[end]['gaps'],
                'incomplete queue span')
        span=[i for i in range(begin,end) if rows[i]['queue']==queue]
        def one(keys,label):
            require(len(keys)==1,f'expected one {label} at {begin}, got {len(keys)}')
            return keys[0]
        color=one([i for i in span if rows[i]['kind']=='indexed' and rows[i]['colors']==5
                   and rows[i]['depth_test'] and not rows[i]['depth_write']
                   and slice_of(rows[i])==slice_of(rows[begin])],'mesh color')
        hzb=one([i for i in span if tagged(i,'HZBBuildCS#5330')],'closest HZB')
        mark=one([i for i in span if tagged(i,'WaterTileCatergorisationMarkCS#1789')],'water tile mark')
        trace=[i for i in span if tagged(i,'ReflectionTraceScreenTexturesCS#743')]
        require(len(trace)==2,'unexpected reflection permutation or count')
        first,second=trace
        refract=one([i for i in span if tagged(i,'WaterRefractionCopyPS#1798')],'refraction copy')
        water=one([i for i in span if tagged(i,'SingleLayerWaterCompositePS#1799')],'water composite')
        require(begin<hzb<color<mark<first<refract<second<water,'unexpected order')
        depth=target(begin,'depth')
        scene=target(color,'rt0')
        history=texture(first,'t11')
        require(depth==target(color,'depth')==texture(hzb,'t0')==texture(first,'t1')==texture(refract,'t1'),
                'opaque depth chain mismatch')
        require(texture(hzb,'u4')==texture(first,'t8')==texture(second,'t8'),'closest HZB chain mismatch')
        require(target(begin,'rt0')==texture(first,'t3')==texture(second,'t3'),'velocity mismatch')
        require(texture(mark,'t0')==texture(second,'t1')==texture(water,'t1')!=depth,'water depth mismatch')
        require(texture(second,'t11')==history and history!=scene,'history mismatch')
        require(texture(refract,'t0')==scene==target(water,'rt0'),'scene color mismatch')
        require(target(refract,'rt0')==texture(water,'t7'),'depth without water mismatch')
        copy=one([i for i in span if i>water and rows[i]['kind']=='copy' and
                  rows[i]['x']==history and rows[i]['y']==scene],'scene-to-history copy')
        result.append(dict(mesh_depth=begin,closest_hzb=hzb,mesh_color=color,water_tiles=mark,
                           trace=first,refraction=refract,water_trace=second,composite=water,
                           copy_to_history=copy,history=history,depth=depth))
    for prior,now in zip(result,result[1:]):
        require(prior['history']==now['history'],'history resource changed between spans')
    return result


def verify(reference,records,names,tag):
    marked,base=submitted(reference.read_bytes(),names)
    slices={slice_of(r) for r in marked if r['kind']=='indexed' and r['stencil']==tag and
            r['ib'] and r['colors']==0 and r['depth_test'] and r['depth_write']}
    require(slices,'no matching marker')
    for path in records:
        rows,stats=submitted(path.read_bytes(),names)
        require((stats['pid'],stats['session'])==(base['pid'],base['session']) and
                not stats['view_misses'] and not base['view_misses'],'wrong session or view overflow')
        frames=check(rows,slices)
        print(path.name,len(frames),'complete spans',frames[0])


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('shaders',type=Path)
    parser.add_argument('reference',type=Path)
    parser.add_argument('tag',type=int)
    parser.add_argument('records',nargs='+',type=Path)
    args=parser.parse_args()
    verify(args.reference,args.records,json.loads(args.shaders.read_bytes()),args.tag)
