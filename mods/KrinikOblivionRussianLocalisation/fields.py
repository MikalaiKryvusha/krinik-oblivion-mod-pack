"""Convert reviewed TES4 string fields to MagicLoader keys without changing script offsets."""
import hashlib
import re
import struct
import zlib
from collections import Counter


def localise(plugin, data, rows):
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
            elif form & 0xFFFFFF in targets:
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
