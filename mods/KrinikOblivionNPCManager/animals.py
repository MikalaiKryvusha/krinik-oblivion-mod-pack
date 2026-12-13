"""Compile the two native animal reference scripts and attach them to the winning ORWO records."""
import struct

PLUGIN = "KrinikOblivionNPCManagerAnimals.esp"
PREDATORS = {0x1E5F6, 0x1E5FA, 0x1FF21, 0x6E912, 0x97A16, 0x97A15}
PREY = {0xB7F, 0x25314, 0x97A17, 0x1E5F5}
PLAYER, DAY, HOUR = 0x14, 0x39, 0x38
AV = {"Aggression": 33, "Confidence": 34, "Health": 8}
INTERVAL_SECONDS = 5


def word(value):
    return struct.pack("<H", value)


def op(code, data=b""):
    return word(code) + word(len(data)) + data


def compile_script(predator):
    # The binary and the readable SCTX come from the same statements. The old engine
    # stores length-prefixed postfix expressions and counts instructions in IF skips.
    name = "KrinikPredatorReaction" if predator else "KrinikPreyReaction"
    variables = ["lastDay", "lastHour", "elapsed", "aggressionDelta", "confidenceDelta",
                 "wantAggression", "wantConfidence", "baseAggression", "baseConfidence", "change", "afraid"]
    tokens = {v: b"f"+word(i) for i, v in enumerate(variables, 1)}
    tokens.update({"GameDaysPassed": b"G"+word(2), "GameHour": b"G"+word(3)})
    for k, code in (("GetDistance", 0x1001), ("GetLOS", 0x101B), ("GetDetectionLevel", 0x10B4)):
        tokens[k+" Player"] = b"X"+op(code, word(1)+b"r"+word(1))
    for k, code in (("IsSneaking", 0x111E), ("IsRunning", 0x111F), ("IsInCombat", 0x1121)):
        tokens["Player."+k] = b"r"+word(1)+b"X"+op(code)
    tokens["IsInCombat"] = b"X"+op(0x1121)
    tokens["GetDead"] = b"X"+op(0x102E)
    for k, idx in AV.items():
        for verb, code in (("GetAV", 0x100E), ("GetBaseAV", 0x1115)):
            tokens[verb+" "+k] = b"X"+op(code, word(1)+word(idx))

    def expression(x):
        if isinstance(x,tuple):
            a, operator, b = x
            left, raw = expression(a)
            right, val = expression(b)
            return f"({left} {operator} {right})", raw+val+b" "+operator.encode()
        if isinstance(x,(float,int)):
            return str(x), b" "+str(x).encode()
        return x, b" "+tokens[x]

    text = ["scn "+name, ""]+["float "+v for v in variables]
    blocks = []
    code = []
    scopes = []

    def statement(line, binary):
        text.append("    "*(len(scopes)+1)+line)
        code.append(binary)

    def assign(v, value):
        desc, raw = expression(value)
        statement(f"set {v} to {desc}", op(0x15, tokens[v]+word(len(raw))+raw))

    def when(value):
        desc, raw = expression(value)
        statement("if "+desc, op(0x16, word(0)+word(len(raw))+raw))
        scopes.append(len(code)-1)

    def end():
        i=scopes.pop()
        code[i]=code[i][:4]+word(len(code)-i-1)+code[i][6:]
        statement("endif",op(0x19))

    def block(event):
        text.extend(["","begin "+event])

    def finish(event):
        if scopes:
            raise ValueError("unclosed condition")
        body = b"".join(code)+op(0x11)
        extra = word(0) if event in (8,10) else b""
        blocks.append(op(0x10, word(event)+struct.pack("<I",len(body))+extra)+body)
        text.append("end")
        code.clear()

    def apply():
        for key in ("Aggression", "Confidence"):
            old=key.lower()+"Delta"
            want="want"+key
            when((want,"!=",old))
            assign("change",(want,"-",old))
            statement("ModAV "+key+" change",op(0x1010,word(2)+word(AV[key])+tokens["change"]))
            assign(old,want)
            end()

    def restore():
        assign("wantAggression",0)
        assign("wantConfidence",0)
        apply()
        assign("afraid",0)
        assign("lastDay",0)

    def adjust(aggression, confidence):
        for v,delta in (("wantAggression",aggression),("wantConfidence",confidence)):
            if delta:
                assign(v,(v,"+" if delta>0 else "-",abs(delta)))

    for event, idx in (("OnLoad",21),("OnDeath",10),("OnHit",8)):
        block(event)
        # Clear only our outstanding changes. A real hit uses the game's own combat AI.
        restore()
        finish(idx)

    block("GameMode")
    when("GetDead")
    statement("return",op(0x1E))
    end()
    # Subtract before converting to seconds, so day 1,000 does not lose clock precision.
    assign("elapsed",((("GameDaysPassed","-","lastDay"),"*",86400),"+",
                      (("GameHour","-","lastHour"),"*",3600)))
    when((("elapsed",">=",0),"&&",("elapsed","<",INTERVAL_SECONDS)))
    statement("return",op(0x1E))
    end()
    assign("lastDay","GameDaysPassed")
    assign("lastHour","GameHour")
    assign("wantAggression",0)
    assign("wantConfidence",0)
    for key in ("Aggression","Confidence"):
        assign("base"+key,("GetAV "+key,"-",key.lower()+"Delta"))

    when(("GetDistance Player","<=",1000 if predator else 1200))
    when(("GetLOS Player","||",("GetDetectionLevel Player",">",0)))
    if predator:
        for condition, aggression, confidence in (
            ("Player.IsSneaking",-15,-10), ("Player.IsRunning",20,10),
            ("Player.IsInCombat",15,10), (("GetDistance Player","<=",300),10,10),
            (("GetAV Health","<",("GetBaseAV Health","*",0.3)),-30,-40)):
            when(condition)
            adjust(aggression,confidence)
            end()
    else:
        when(("IsInCombat","==",0))
        adjust(-25,-20)
        when(("GetAV Health","<",("GetBaseAV Health","*",0.5)))
        adjust(0,-20)
        end()
        end()
    end()
    end()

    for key in ("Aggression","Confidence"):
        base, want = "base"+key, "want"+key
        # Do not clamp an unrelated modifier when our contribution is zero.
        when(((want,">",0),"&&",((base,"+",want),">",100)))
        assign(want,(100,"-",base))
        when((want,"<",0))
        assign(want,0)
        end()
        end()
        when(((want,"<",0),"&&",((base,"+",want),"<",0)))
        assign(want,(0,"-",base))
        when((want,">",0))
        assign(want,0)
        end()
        end()
    apply()
    if not predator:
        # A healthy dog still has 60 confidence after -20. Make approach speed,
        # extreme proximity and injury independent reasons for flight.
        when((("GetDistance Player",">",1200),"||","IsInCombat"))
        assign("afraid",0)
        end()
        when((("afraid","==",0),"&&",("IsInCombat","==",0)))
        threat=(("Player.IsRunning","||","Player.IsInCombat"),"||",
                (("GetDistance Player","<=",150),"||",("GetAV Confidence","<",25)))
        injured=("GetAV Health","<",("GetBaseAV Health","*",0.5))
        when((("GetDistance Player","<=",400),"&&",(threat,"||",injured)))
        when(("GetLOS Player","||",("GetDetectionLevel Player",">",0)))
        statement("ForceFlee",op(0x10F5,word(0)))
        assign("afraid",1)
        end()
        end()
        end()
    finish(0)
    body=op(0x1D)+b"".join(blocks)
    result=[(b"EDID",name.encode()+b"\0"),
            (b"SCHR",struct.pack("<5I",0,3,len(body),len(variables),0)),
            (b"SCDA",body),(b"SCTX",("\r\n".join(text)+"\r\n").encode())]
    for i,v in enumerate(variables,1):
        result.extend([(b"SLSD",struct.pack("<I20x",i)),(b"SCVR",v.encode()+b"\0")])
    result.extend((b"SCRO",struct.pack("<I",v)) for v in (PLAYER,DAY,HOUR))
    return result


def build(world, wild):
    animals=world["index"](wild,b"CREA")
    masters=[v for k,v in world["index"](wild,b"TES4")[0] if k==b"MAST"]
    if masters!=[b"Oblivion.esm\0",b"Knights.esp\0"]:
        raise ValueError("Unexpected ORWO master slots")
    scripts={0x03000800:compile_script(False),0x03000801:compile_script(True)}
    overrides={}
    for fid in sorted(PREY|PREDATORS):
        rows=animals[fid]
        if any(k==b"SCRI" for k,v in rows) or sum(k==b"AIDT" for k,v in rows)!=1:
            raise ValueError(f"Existing behaviour or missing AI data: {fid:08X}")
        i=next(i for i,(tag,v) in enumerate(rows) if tag==b"AIDT")
        script=0x03000801 if fid in PREDATORS else 0x03000800
        overrides[fid]=rows[:i]+[(b"SCRI",world["number"](script))]+rows[i:]
    return world["plugin"](["Oblivion.esm","Knights.esp",world["WILD"]],
                           {b"SCPT":scripts,b"CREA":overrides},0x802)
