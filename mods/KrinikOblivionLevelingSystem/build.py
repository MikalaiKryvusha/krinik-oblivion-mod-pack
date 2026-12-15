"""Generate immutable roll outcomes for the private Full trial, without polling actors."""
import re
import struct
from functools import lru_cache

NAME = "KrinikOblivionLevelingSystem.esp"
LIMIT = 100
ROLES = re.compile(rb"Bandit(Melee|Missile|Wizard)(Male|Female)[234][AB]?\0")
LINKS = {b"SNAM",b"PKID",b"SPLO",b"SCRI",b"CNAM",b"RNAM",b"HNAM",b"ENAM",b"INAM",
         b"ZNAM",b"CNTO",b"LVLO",b"DOFT",b"CSDI",b"CSCR"}


EXTRA = re.compile(rb"(Dremora[0-6][A-Za-z]+(Mage|Melee|Missile)[123]?(NOSUMMON)?|Creature(Wolf(Timber)?|BearBlack|BearBrown|Ogre|MountainLion|Deer(Doe|Buck)|Boar|Atronach(Flame|Storm|Frost)|Scamp(Stunted)?|Clannfear(Runt)?|Daedroth|SpiderDaedra|Xivilai(Weapon)?|Goblin1(Archer)?|Rat|Imp))\0")
LISTS = re.compile(rb"(LL1Bandit(Camp(Magic|Melee|Missile)|(Wizard|Melee|Missile)(100|75|50|25))|LL0Dremora[0-6][a-zA-Z]+100(NOSUMMON)?|LL0Xivilai100|LL1Daedra(Lvl)?(25|50|75|100)|KrinikNPC(wolves|deer|boars|bears|strong|daedra)_[0-9A-F]+|LL0GoblinWild|LL1ImpWild|LL1RatWild)\0")


def level(hero, face):
    if hero < 1 or not 0 <= face <= 99:
        raise ValueError((hero,face))
    return max(1,(hero*face+79)//80)


def actor_level(kind, name, acbs, lvl):
    """Keep automatic CREA stats independent of the hero by locking both bounds."""
    if len(acbs) != 16 or lvl < 1:
        raise ValueError((name, lvl))
    # PC-offset creatures already supply coefficients. The ordinary L1 wolf
    # also reproduced its native HP and fatigue at the anchor in the game.
    # Fixed high-level species need conversion at their own anchor first.
    if kind == b"CREA" and (acbs[0] & 128 or name == "CreatureWolf"):
        return bytes([acbs[0] | 128]) + acbs[1:10] + struct.pack("<hHH", 0, lvl, lvl)
    return bytes([acbs[0] & 127]) + acbs[1:10] + struct.pack("<hHH", lvl, 0, 0)


def skill_carry(data, lvl):
    """Remastered stores the automatic skill of each creature group as a byte."""
    if len(data) != 20 or lvl < 1:
        raise ValueError((len(data), lvl))
    return tuple((base + 2 * lvl) // 256 * 256 for base in data[1:4])


def fixed_growth(anchor, lvl, data, acbs):
    """Normalize native growth at the species' original level. Round only once."""
    if min(anchor,lvl) < 1 or len(data)!=20 or len(acbs)!=16:
        raise ValueError((anchor,lvl))
    hp = int.from_bytes(data[6:8],"little")
    mp, fatigue = struct.unpack_from("<HH", acbs, 4)
    attack = int.from_bytes(data[10:12],"little")
    delta = lvl - anchor
    return (hp * (2*lvl+3) // (2*anchor+3), mp * lvl // anchor,
            fatigue * (3*lvl+17) // (3*anchor+17), max(1,attack+delta) if attack else 0,
            *(max(0,base+2*delta) for base in data[1:4]))


def fixed_fields(anchor, lvl, data, acbs):
    hp,mp,ft,attack,*skills = fixed_growth(anchor,lvl,data,acbs)
    low = bytes(x % 256 for x in skills)
    data = (data[:1]+low+data[4:6]+struct.pack("<H",hp)+data[8:10]+
            struct.pack("<H",attack)+data[12:])
    acbs = acbs[:4]+struct.pack("<HH",mp,ft)+acbs[8:]
    return data,acbs,tuple(x - byte for x,byte in zip(skills,low,strict=True))


def skill_ability(carry):
    # One Fortify Skill per shared value. Repeating it for each visible skill
    # stacks eight times for combat (including Marksman), seven for magic, six for stealth.
    key = "_".join(map(str, carry))
    rows = [(b"EDID", f"KOLSSkills{key}\0".encode()), (b"SPIT", struct.pack("<4I",4,0,0,0))]
    for av, amount in zip((14,22,31), carry, strict=True):
        if amount:
            rows.extend([(b"EFID",b"FOSK"), (b"EFIT",struct.pack("<4s5I",b"FOSK",amount,0,0,0,av))])
    return rows


def build(W, game, order, read):
    """Read winning records first. Isolate inventory lists so hero growth cannot reroll equipment."""
    data=game/"OblivionRemastered/Content/Dev/ObvData/Data"
    num,u32,check=W["number"],W["u32"],W["require"]
    kinds={b"NPC_",b"CREA",b"LVLC",b"LVLI"}
    slots={n.lower():i for i,n in enumerate(order)}
    source={}
    anchors={}
    def collect(tag,i,rows):
        edid=dict(rows).get(b"EDID",b"")
        if tag in (b"NPC_",b"CREA") and not (ROLES.fullmatch(edid) or EXTRA.fullmatch(edid)):
            return
        if tag==b"LVLC" and not LISTS.fullmatch(edid):
            return
        if i>>24<len(names):
            # Some unleveled overrides replace the original level with 0 or -1.
            # Keep their winning stats but use the base game's species level.
            if tag==b"CREA" and plugin=="Oblivion.esm":
                anchors[resolve(i)]=struct.unpack_from("<h",dict(rows)[b"ACBS"],10)[0]
            source[(tag,resolve(i))]=(rows,names)
    def resolve(i):
        return (slots[names[i>>24].lower()]<<24)|(i&0xffffff)
    for plugin in order:
        if plugin=="Oblivion.esm":
            names=[plugin]
            with (data/plugin).open("rb") as f:
                f.seek(20+u32(f.read(20),4))
                while h:=f.read(20):
                    size=u32(h,4)-20
                    check(h[:4]==b"GRUP" and size>=0,"ESM group")
                    if h[8:12] in kinds:
                        W["rewrite"](h+f.read(size),collect,kinds)
                    else:
                        f.seek(size,1)
        else:
            body=read(plugin)
            if body is None:
                body=(data/plugin).read_bytes()
            names=[v[:-1].decode() for k,v in W["fields"](body[20:20+u32(body,4)]) if k==b"MAST"]+[plugin]
            W["rewrite"](body,collect,kinds)
    # First represent references by the actual load order. Collapse to required masters at the end.
    def normalized(tag,i):
        nonlocal names
        rows,names=source[tag,i]
        for k,v in rows:
            if k in LINKS and len(v)>=4:
                pos=4 if k==b"LVLO" else 0
                x=u32(v,pos)
                if x:
                    v=v[:pos]+num(resolve(x))+v[pos+4:]
            yield k,v
    source_rows={k:list(normalized(*k)) for k in source}
    generated={t:{} for t in (b"NPC_",b"CREA",b"LVLC",b"LVLI")}
    npcs,beasts,creatures,items=generated.values()
    counter=0x800
    def allocate():
        nonlocal counter
        counter+=1
        return len(order)<<24|counter
    def entry(threshold,ref):
        return b'LVLO',struct.pack('<H2xIH2x',threshold,ref,1)
    def picker(entries):
        i=allocate()
        creatures[i]=[(b'EDID',f'KOLSList{i&0xffffff:X}\0'.encode()),(b'LVLD',b'\0'),(b'LVLF',b'\0'),*entries]
        return i

    # Resolve each tier against the MOB, including nested equipment lists. Preserve the
    # source probability of no item, counts and duplicate weights within the chosen tier.
    intern={}
    @lru_cache(None)
    def outfit(i,lvl):
        rows=source_rows.get((b'LVLI',i))
        if not rows:
            return i
        choices=[v for t,v in rows if t==b'LVLO' and int.from_bytes(v[:2],'little')<=lvl]
        if not choices:
            return 0
        tier=max(int.from_bytes(v[:2],'little') for v in choices)
        parts=[]
        for tag,v in rows:
            if tag==b'EDID':continue
            if tag==b'LVLO':
                if int.from_bytes(v[:2],'little')!=tier:continue
                target=outfit(u32(v,4),lvl)
                if not target:continue
                v=b'\1\0\0\0'+num(target)+v[8:]
            parts.append((tag,v))
        if not any(t==b'LVLO' for t,v in parts):
            return 0
        key=tuple(parts)
        if key not in intern:
            ident=allocate()
            intern[key]=ident
            items[ident]=[(b'EDID',f'KOLSGear{ident&0xffffff:X}\0'.encode()),*parts]
        return intern[key]

    mappings=['[Meshes]']
    fixed_carries={}
    @lru_cache(None)
    def role(base):
        kind=b'NPC_' if (b'NPC_',base) in source_rows else b'CREA'
        original=source_rows[kind,base]
        fields=dict(original)
        name=fields[b'EDID'][:-1].decode()
        levels={}
        for lvl in range(1,level(LIMIT,99)+1):
            ident=allocate()
            rows=[]
            acbs=actor_level(kind,name,fields[b'ACBS'],lvl)
            data_field=fields[b'DATA']
            if kind==b'CREA' and not acbs[0]&128:
                data_field,acbs,carry=fixed_fields(anchors[base],lvl,data_field,acbs)
                if any(carry):
                    fixed_carries[ident]=carry
            for tag,v in original:
                if tag==b'EDID':
                    v=f'KOLS{name}L{lvl}\0'.encode()
                if tag==b'ACBS':
                    v=acbs
                if tag==b'DATA':
                    v=data_field
                if tag in (b'CNTO',b'INAM'):
                    obj=u32(v)
                    eq=source_rows.get((b'LVLI',obj))
                    if eq:
                        locked=outfit(obj,lvl)
                        if not locked:continue
                        v=num(locked)+v[4:]
                rows.append((tag,v))
            levels[lvl]=ident
            generated[kind][ident]=rows
            asset="npc" if kind==b"NPC_" else "creature"
            mappings.append(f'{ident&0xffffff:06X}=/Game/Forms/actors/{asset}/{name}.{name}')
        return picker(entry(h,picker(entry(1,levels[level(h,d)]) for d in range(100))) for h in range(1,LIMIT+1))

    for (tag,i),rows in source_rows.items():
        if tag!=b'LVLC':continue
        output=[]
        for k,v in rows:
            if k==b'LVLO':
                old=u32(v,4)
                if (b'NPC_',old) in source_rows or (b'CREA',old) in source_rows:
                    v=v[:4]+num(role(old))+v[8:]
            output.append((k,v))
        if output!=rows:
            creatures[i]=output
    check(role.cache_info().currsize>=70 and beasts,"incomplete spawn set")
    # Append only after allocating every legacy ID. Existing saves reference
    # actor, list and inventory forms by these numbers.
    abilities = {}
    by_carry = {}
    def attach(rows,carry):
        if carry not in by_carry:
            ident = allocate()
            by_carry[carry] = ident
            abilities[ident] = skill_ability(carry)
        pos = next(i for i,(tag,_) in enumerate(rows) if tag in (b"SPLO",b"NIFZ",b"ACBS"))
        rows.insert(pos,(b"SPLO",num(by_carry[carry])))

    for rows in beasts.values():
        fields = dict(rows)
        acbs = fields[b"ACBS"]
        if not acbs[0] & 128:
            continue
        lvl = struct.unpack_from("<H", acbs, 12)[0]
        carry = skill_carry(fields[b"DATA"], lvl)
        if not any(carry):
            continue
        attach(rows,carry)
    for ident,carry in fixed_carries.items():
        attach(beasts[ident],carry)
    if abilities:
        generated[b"SPEL"] = abilities
    deps={0}
    for group in generated.values():
        for i,rows in group.items():
            deps.add(i>>24)
            for k,v in rows:
                if k in LINKS and len(v)>=4:deps.add(u32(v,4 if k==b"LVLO" else 0)>>24)
    deps=sorted(deps)
    check(deps[-1]==len(order),"invalid master")
    index={v:i for i,v in enumerate(deps)}
    def remap(i):return index[i>>24]<<24|(i&0xffffff)
    for t,group in generated.items():
        out={}
        for i,rows in group.items():
            new=[]
            for k,v in rows:
                if k in LINKS and len(v)>=4:
                    pos=4 if k==b"LVLO" else 0
                    v=v[:pos]+num(remap(u32(v,pos)))+v[pos+4:]
                new.append((k,v))
            out[remap(i)]=new
        generated[t]=out
    masters=[order[i] for i in deps[:-1]]
    print(NAME,"masters",masters,"actors",len(npcs),"beasts",len(beasts),"selectors",len(creatures),"gear",len(items))
    return W["plugin"](masters,generated,counter+1),('\r\n'.join(mappings)+'\r\n').encode()
