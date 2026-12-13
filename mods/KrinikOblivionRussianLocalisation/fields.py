"""Convert reviewed TES4 string fields to MagicLoader keys without changing script offsets."""
import hashlib
import re
import struct
import zlib
from collections import Counter


def localise(plugin, data, rows, script_transform=None):
    pending = dict(rows)
    translated = {}

    def key_for(address, raw, prefix, length=None):
        row = pending.pop(address)
        if raw.decode("cp1252") != row["en"] or not row["ru"].strip():
            raise ValueError(f"{plugin} needs review at {address}")
        head = "LOC_" + prefix + "_KR"
        digest = hashlib.sha256((plugin + "/" + address).encode()).hexdigest().upper()
        name = head + digest[:(length - len(head) if length else 18)]
        if name in translated or (length and len(name) != length):
            raise ValueError(address)
        translated[name] = row["ru"]
        return name.encode("ascii")

    def rewrite(tag, fid, body):
        fields, pos, seen = [], 0, Counter()
        while pos < len(body):
            kind, n = struct.unpack_from("<4sH", body, pos)
            if kind == b"XXXX" and n == 4:
                n = struct.unpack_from("<I", body, pos + 6)[0]
                pos += 10
                kind = body[pos:pos + 4]
            if pos + 6 + n > len(body):
                raise ValueError((plugin, fid, pos))
            value = body[pos+6:pos+6+n]
            pos += 6 + n
            addr = f"{fid:06X}_{tag.decode()}_{kind.decode()}_{seen[kind]}"
            seen[kind] += 1
            if addr in pending:
                prefix = {b"FULL": "FN", b"CNAM": "LE", b"NAM1": "RT", b"DESC": "BK"}[kind]
                value = key_for(addr, value.rstrip(b"\0"), prefix) + b"\0"
            if kind == b"SCTX":
                # Both the source and its matching compiled message operand keep their original length.
                messages = re.findall(rb'(?mi)^\s*message(?:box)?\s+"([^"]+)"', value)
                for j, text in enumerate(m for m in messages if not m.startswith(b"LOC_")):
                    address = addr + "_" + str(j)
                    if address not in pending:
                        continue
                    key = key_for(address, text, "SC", len(text))
                    idx = next(i for i in reversed(range(len(fields))) if fields[i][0] == b"SCDA")
                    code = fields[idx][1]
                    operand = struct.pack("<H", len(text)) + text
                    if code.count(operand) != 1 or value.count(text) != 1:
                        raise ValueError(address)
                    fields[idx] = (b"SCDA", code.replace(operand, operand[:2] + key))
                    value = value.replace(text, key)
            fields.append((kind, value))
        if script_transform and tag == b"SCPT":
            fields = script_transform(fields)
        def encode(t, value):
            if len(value) > 65535:
                return struct.pack("<4sHI4sH", b"XXXX", 4, len(value), t, 0) + value
            return struct.pack("<4sH", t, len(value)) + value
        return b"".join(encode(t, value) for t, value in fields)

    targets = {int(key[:6], 16) for key in pending}
    def block(start, end):
        out = bytearray()
        pos = start
        while pos < end:
            tag, n, flags, form, stamp = struct.unpack_from("<4sIIII", data, pos)
            stop = pos + n + (0 if tag == b"GRUP" else 20)
            if not pos + 20 <= stop <= end:
                raise ValueError((plugin, pos))
            if tag == b"GRUP":
                nested = block(pos+20, stop)
                out += struct.pack("<4sI", tag, len(nested)+20) + data[pos+8:pos+20] + nested
            elif form & 0xFFFFFF in targets or (script_transform and tag == b"SCPT"):
                body = data[pos+20:stop]
                if flags & 0x40000:
                    body = zlib.decompress(body[4:])
                patched = rewrite(tag, form & 0xFFFFFF, body)
                if body == patched:
                    out += data[pos:stop]
                else:
                    if flags & 0x40000:
                        patched = struct.pack("<I", len(patched)) + zlib.compress(patched)
                    out += struct.pack("<4sIIII", tag, len(patched), flags, form, stamp) + patched
            else:
                out += data[pos:stop]
            pos = stop
        return out

    result = block(0, len(data))
    if pending or len(translated) != len(rows):
        raise ValueError(f"Unmatched fields in {plugin}: {list(pending)[:3]}")
    return bytes(result), translated


def localise_messages(plugin, data, messages):
    """Translate all arguments of literal Message/MessageBox calls, including short buttons.
    Only the pinned single-block travel scripts use this format. Validate source and
    operands in lockstep and adjust byte counts, never instruction counts or prices.
    """
    seen = set()
    translated = {}
    pattern = re.compile(rb'(?mi)^[ \t]*message(?:box)?[ \t]+("[^\r\n]+")')
    literal = re.compile(rb'"([^"]+)"')

    def replace(src):
        en = src.decode("cp1252")
        if en not in messages or not messages[en].strip():
            raise ValueError(f"{plugin}: menu string needs review: {en}")
        seen.add(en)
        key = "LOC_SC_KR" + hashlib.sha256((plugin+"/"+en).encode()).hexdigest()[:18].upper()
        translated[key] = messages[en]
        return key.encode("ascii")

    def rewrite(rows):
        values = dict(rows)
        source = values.get(b"SCTX", b"")
        calls = pattern.findall(source)
        if not calls:
            return rows
        code, hdr = values[b"SCDA"], values[b"SCHR"]
        start = 8 + struct.unpack_from("<H",code,6)[0]
        if (code[4:6] != b"\x10\x00" or code[-4:] != b"\x11\0\0\0" or
                struct.unpack_from("<I",code,10)[0] != len(code)-start or
                struct.unpack_from("<I",hdr,8)[0] != len(code)):
            raise ValueError("Unexpected script layout")
        def two(n):
            return struct.pack("<H",n)
        def four(n):
            return struct.pack("<I",n)
        pos, count, block = start, 0, bytearray()
        while pos < len(code):
            op, size = struct.unpack_from("<HH",code,pos)
            if op == 0x1c:  # reference prefix, second word carries a variable index
                block += code[pos:pos+4]
                pos += 4
                continue
            body = code[pos+4:pos+4+size]
            pos += 4 + size
            if len(body) != size or op == 0x10:
                raise ValueError("Unexpected command boundary")
            if op in (0x1000,0x1059):
                args = literal.findall(calls[count])
                count += 1
                cursor, item = 0, bytearray()
                for j, text in enumerate(args):
                    if j == 1:
                        if body[cursor:cursor+4] != two(0)+two(len(args)-1):
                            raise ValueError("Unexpected menu size")
                        item += body[cursor:cursor+4]
                        cursor += 4
                    expected = two(1)+two(len(text))+text
                    if not body.startswith(expected,cursor):
                        raise ValueError(f"Script source and operand differ in {plugin}")
                    cursor += len(expected)
                    key = replace(text)
                    item += two(1)+two(len(key))+key
                if any(body[cursor:]):
                    raise ValueError("Unexpected menu arguments")
                body = item + body[cursor:]
            block += two(op)+two(len(body))+body
        if count != len(calls):
            raise ValueError("Missing compiled messages")
        new = code[:10]+four(len(block))+code[14:start]+block
        def call(m):
            return literal.sub(lambda x: b'"'+replace(x[1])+b'"', m[0])
        patch = {b"SCDA":new, b"SCHR":hdr[:8]+four(len(new))+hdr[12:], b"SCTX":pattern.sub(call,source)}
        return [(tag,patch.get(tag,value)) for tag,value in rows]

    # Reuse the regular record writer and its handling of compressed records and groups.
    result, _ = localise(plugin, data, {}, script_transform=rewrite)
    if seen != set(messages) or len(translated) != len(messages):
        raise ValueError(f"{plugin}: obsolete or colliding translation")
    return result, translated
