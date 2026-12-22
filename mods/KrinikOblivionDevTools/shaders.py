"""Build a session-local DXBC ID lookup from an inspected game archive and a known report."""
import hashlib
import json
import struct
import sys
from pathlib import Path


def identifiers(archive,report):
    data=archive.read_bytes()
    metadata=json.loads(report.read_bytes())
    if hashlib.sha256(data).hexdigest()!=metadata['archive']:
        raise ValueError('archive and report do not match')
    result={}
    for row in metadata['shaders']:
        i=row['offset']
        if data[i:i+4]!=b'DXBC':
            raise ValueError('missing DXBC container')
        size=struct.unpack_from('<I',data,i+24)[0]
        if hashlib.sha256(data[i:i+size]).hexdigest()!=row['sha256']:
            raise ValueError('incorrect shader offset or length')
        key=data[i+4:i+20].hex()
        if key in result:
            raise ValueError('ambiguous shader identifier')
        result[key]=row['entry']+'#'+str(row['index'])
    return result


if __name__=='__main__':
    ids=identifiers(Path(sys.argv[1]),Path(sys.argv[2]))
    Path(sys.argv[3]).write_text(json.dumps(ids,indent=2),encoding='utf8')
    print(len(ids),'shaders indexed')
