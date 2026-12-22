"""Build with -Fixture and pass the build directory to this script on Windows."""
import sys
import json
import subprocess
from pathlib import Path
from devtools import capture,session,header,parse,stop,save
from report import submitted

def refuses(fn,reason):
    try:
        fn()
    except ValueError as error:
        assert reason in str(error),error
    else:
        raise AssertionError(reason)

def run(folder):
    p=subprocess.Popen([folder/'fixture.exe'],cwd=folder,stdin=subprocess.PIPE,
                       stdout=subprocess.PIPE,text=True)
    def draw(size):
        p.stdin.write(str(size)+'\n')
        p.stdin.flush()
        assert p.stdout.readline().strip()=='done'
    try:
        assert p.stdout.readline().strip()=='ready'
        with session(p.pid) as mem:
            draw(3)
            assert header(mem)[6]==0
            refuses(lambda:capture(mem,1,lambda:draw(3)),'full')
            assert header(mem)[4]==0 and header(mem)[8]==1
            refuses(lambda:capture(mem,1,lambda:None),'no graphics')
            try:
                capture(mem,100,lambda:(_ for _ in ()).throw(InterruptedError()))
            except InterruptedError:
                assert not header(mem)[4]
            for size in (3,6):
                blob=capture(mem,11,lambda:draw(size))
                rows,result=submitted(blob)
                assert len(rows)==1 and result['counts']['submit']==1
                item=rows[0]
                assert item['x']==size and item['ib'] and item['kind']=='indexed'
                assert item['colors']==1 and item['vs'] and item['shader']
                assert json.loads(item['resources'])['t0'] and json.loads(item['targets'])['rt0']
                refuses(lambda:parse(blob[:-1]),'length')
                print('PASS',size,result)
    finally:
        p.communicate('q\n',timeout=10)
    assert p.returncode==0

if __name__=='__main__':
    run(Path(sys.argv[1]).resolve())
