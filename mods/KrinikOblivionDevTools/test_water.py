"""Negative evidence checks on one marked, multi-cycle recording."""
import json
from pathlib import Path
import struct
import sys
from devtools import ROW,parse
from report import submitted,pipelines
from water import check
from correlate import slice_of
from test import refuses


def run(path,names,tag):
    raw=path.read_bytes()
    h,defs,events=parse(raw)
    rows,report=submitted(raw,names)
    slices={slice_of(r) for r in rows if r['kind']=='indexed' and r['stencil']==tag and r['colors']==0}
    original=check(rows,slices)
    interval=original[0]
    first=rows[interval['mesh_depth']]
    last=rows[interval['copy_to_history']]
    mutations=[]
    for i,row in enumerate(ROW.iter_unpack(events)):
        if first['submit']<i<last['submit'] and row[1]==3 and row[2]==first['queue']:
            mutations.append(i)
            break
    assert mutations
    i=mutations[0]
    def change(offset,value):
        altered=bytearray(raw)
        struct.pack_into('<Q',altered,64*(1+h[9]+i)+offset,value)
        return submitted(altered,names)[0]
    refuses(lambda:check(change(16,1),slices),'incomplete queue span')
    refuses(lambda:change(40,1),'queue submitters')
    refuses(lambda:change(32,0),'invalid submission')
    for row in rows:
        if row['kind']=='indexed' and slice_of(row) in slices:
            row['depth_test']=0
    refuses(lambda:check(rows,slices),'depth queue')
    # Reuse a state address after the capture begins. A reassigned state must not relabel earlier draws.
    x=ROW.pack(1,32,123,1,0,0,0,0,0)
    y=ROW.pack(1,32,123,5,0,0,0,0,0)
    assert pipelines(x+y,1)[123]['unknown']=='reused'
    assert pipelines(x+y,2)[123]['colors']==5
    print('PASS',len(original),'spans. Interior gap, second submitter, invalid batch, disabled depth and PSO reuse rejected.')


if __name__=='__main__':
    run(Path(sys.argv[1]),json.loads(Path(sys.argv[2]).read_bytes()),int(sys.argv[3]))
