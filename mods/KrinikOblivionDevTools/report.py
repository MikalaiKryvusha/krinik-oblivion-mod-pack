"""Resolve submitted work from KrinikOblivionDevTools .kdt recordings."""
from collections import Counter,defaultdict
import csv
import json
import struct
from devtools import ROW,KINDS,parse,require


def pipelines(rows,initial):
    states={}
    ambiguous=set()
    for i,(_,kind,obj,a,b,c,d,e,f) in enumerate(ROW.iter_unpack(rows)):
        if i>=initial and kind in (32,34) and obj in states:
            ambiguous.add(obj)
        if kind==32:
            states[obj]=dict(colors=a,depth=b,write=c,test=d,format=e,stencil=f)
        elif kind==33:
            stage={1:'vs',2:'ps',6:'cs'}.get(a)
            require(stage and obj in states,'shader without pipeline')
            states[obj][stage]=struct.pack('<QQ',b,c).hex()
        elif kind==34:
            states[obj]=dict(unknown=a)
    for obj in ambiguous:
        states[obj]=dict(unknown='reused')
    return states


def submitted(blob,names=None):
    """Keep actual submissions separate from attempted recording. No cross-queue GPU timing claim."""
    names=names or {}
    h,defs,events=parse(blob)
    states=pipelines(defs,h[5])
    heaps={}
    ranges=defaultdict(dict)
    for _,kind,obj,a,b,c,d,e,f in ROW.iter_unpack(defs):
        if kind==35 and d:
            heaps[b]=(a,c*d,d)
        if kind==36 and b<2 and d:
            ranges[obj][a,b,c,f]=(d,e)
    views={}
    def bindings(signature,tables,compute):
        desc={}
        for (slot,kind,first,visibility),(amount,offset) in ranges.get(signature,{}).items():
            if slot not in tables or (compute and visibility!=0):
                continue
            handle=tables[slot]
            for base,(cpu,extent,step) in heaps.items():
                if not base<=handle<base+extent:
                    continue
                for n in range(min(32,amount)):
                    delta=handle-base+(offset+n)*step
                    if delta<extent and cpu+delta in views:
                        desc[('u' if kind else 't')+str(first+n)]=views[cpu+delta]
                break
        return desc
    lists={}
    counts=Counter()
    output=[]
    owners={}
    batches={}
    gaps=Counter()
    for i,row in enumerate(ROW.iter_unpack(events)):
        _,kind,obj,a,b,c,d,e,f=row
        counts[KINDS[kind]]+=1
        if kind==18:
            views[a]=b
        elif kind==1:
            lists[obj]=[a,False,[]]
        elif kind==3:
            require(c and b<c and d,'invalid submission')
            require(owners.setdefault(obj,d)==d,'concurrent queue submitters')
            if obj in batches:
                require((b,c)==batches[obj],'interleaved or broken submission')
            elif b:
                require(gaps[obj]==0 and not any(r['queue']==obj for r in output),
                        'missing start of submission')
            if b+1<c:
                batches[obj]=(b+1,c)
            else:
                batches.pop(obj,None)
            if a not in lists or not lists[a][1]:
                counts['partial_lists']+=1
                gaps[obj]+=1
                continue
            pso,_,commands=lists[a]
            ib=stencil=rt=dsv=colors=0
            targets={}
            roots={True:0,False:0}
            tables={True:{},False:{}}
            for event in commands:
                _,op,_,x,y,z,t,u,v=event
                if op==4:
                    pso=x
                elif op==5:
                    ib=x
                elif op==10:
                    colors,rt,dsv=x,y,z
                    targets={}
                elif op==22:
                    targets['depth' if x==8 else 'rt'+str(x)]=y
                elif op in (19,20):
                    compute=op==19
                    if roots[compute]!=x:
                        tables[compute].clear()
                    roots[compute]=x
                elif op in (16,21):
                    tables[op==16][x]=y
                elif op==11:
                    stencil=x
                elif op in (6,7,8,9,12,13,17):
                    state=states.get(pso,{})
                    compute=op==8 or (op==9 and 'cs' in state)
                    shader=state.get('cs' if compute else 'ps','')
                    label=names.get(shader,'') if op in (6,7,8,9) else ''
                    resources={}
                    if op in (6,7,8,9) and (label or not names):
                        resources=bindings(roots[compute],tables[compute],compute)
                    if op in (6,7,8,9):
                        counts['submitted']+=1
                        require(state.get('unknown')!='reused','pipeline address reused inside capture')
                        if not state or 'unknown' in state:
                            counts['unresolved']+=1
                    output.append(dict(queue=obj,submit=i,slot=b,gaps=gaps[obj],command_list=a,kind=KINDS[op],
                        pso=pso,vs=state.get('vs',''),shader=shader,
                        label=label,resources=json.dumps(resources) if resources else '',
                        targets=json.dumps(targets) if targets and not compute and op in (6,7,9) else '',
                        rt=rt,dsv=dsv,colors=colors,depth_write=state.get('write',''),
                        depth_test=state.get('test',''),stencil=stencil,ib=ib,
                        x=x,y=y,z=z,t=t,u=u,v=v))
        elif obj in lists:
            if kind==2:
                lists[obj][1]=True
            elif not lists[obj][1]:
                lists[obj][2].append(row)
    require(counts['submitted']>0,'no fully submitted work. Increase capture interval')
    return output,dict(pid=h[2],session=h[15],events=h[6],definitions=h[9],view_misses=h[14],counts=dict(counts),
        matches=dict(Counter(r['label'] for r in output if r['label'])))


def analyze_file(record,shaders,draws):
    names=json.loads(shaders.read_bytes()) if shaders else {}
    output,summary=submitted(record.read_bytes(),names)
    if draws:
        with draws.open('x',encoding='utf8',newline='') as out:
            writer=csv.DictWriter(out,fieldnames=list(output[0]))
            writer.writeheader()
            writer.writerows(output)
    print(json.dumps(summary,indent=2))
