"""What every file of the entries of one label holds: its hash, its hash with the home folder and the
keys taken out, and for archives the same for each member, and of the member's code and data alone.
Usage: digest.py <folder of one label> <out.json>"""
import hashlib
import json
import pathlib
import re
import struct
import sys

label = pathlib.Path(sys.argv[1])
home = json.loads((label / "facts.json").read_text())["home"]
spellings = {home, home.replace("\\", "/"), home.replace("\\", "\\\\"), "/private" + home}
paths = re.compile(b"|".join(re.escape(s.encode()) for s in sorted(spellings, key=len, reverse=True)), re.I)
keys = re.compile(rb"([a-z0-9_-]+-)[0-9a-f]{16}(?![0-9a-f])")


def sha(data):
    return hashlib.sha256(data).hexdigest()[:20]


def normal(data):
    return keys.sub(rb"\1KEY", paths.sub(b"HOME", data))


def sections(data):
    """name -> bytes of what is loaded of an object file, or None for one of an unknown kind."""
    found = {}
    if data[:4] == b"\x7fELF" and data[4] == 2:
        at, = struct.unpack_from("<Q", data, 40)
        size, count, names = struct.unpack_from("<HHH", data, 58)
        heads = [struct.unpack_from("<IIQQQQIIQQ", data, at + i * size) for i in range(count)]
        table = heads[names]
        for i, h in enumerate(heads):
            name = data[table[4] + h[0]:data.index(b"\0", table[4] + h[0])].decode()
            if h[2] & 2 and h[1] != 8 and name not in (".note.gnu.property",):
                found[f"{i} {name}"] = data[h[4]:h[4] + h[5]]
        return found
    if data[:4] == b"\xcf\xfa\xed\xfe":
        at = 32
        for _ in range(struct.unpack_from("<I", data, 16)[0]):
            kind, size = struct.unpack_from("<II", data, at)
            if kind == 0x19:
                for i in range(struct.unpack_from("<I", data, at + 64)[0]):
                    s = at + 72 + 80 * i
                    length, offset = struct.unpack_from("<QI", data, s + 40)
                    name = data[s:s + 32].replace(b"\0", b"").decode()
                    if not name.endswith("__DWARF") and offset:
                        found[f"{i} {name}"] = data[offset:offset + length]
            at += size
        return found
    big = data[:4] == b"\0\0\xff\xff" and len(data) > 56
    if big or data[:2] == b"\x64\x86":
        count = struct.unpack_from("<I", data, 44)[0] if big else struct.unpack_from("<H", data, 2)[0]
        first = 56 if big else 20
        for i in range(count):
            h = struct.unpack_from("<8sIIIIIIHHI", data, first + 40 * i)
            name = h[0].rstrip(b"\0").decode(errors="replace")
            if h[4] and not name.startswith((".debug", ".drectve", ".chks64", ".llvm")):
                found[f"{i} {name}"] = data[h[4]:h[4] + h[3]]
        return found
    return None


def stamped(data):
    """The object without the time MSVC writes into its header."""
    if data[:4] == b"\0\0\xff\xff" and len(data) > 56:
        return data[:8] + b"\0" * 4 + data[12:]
    if data[:2] == b"\x64\x86":
        return data[:4] + b"\0" * 4 + data[8:]
    return data


def members(data):
    at, long_names, out = 8, b"", []
    while at + 60 <= len(data):
        head = data[at:at + 60]
        name, time, size = head[:16].rstrip().decode(errors="replace"), head[16:28].strip().decode(), int(head[48:58])
        body = data[at + 60:at + 60 + size]
        at += 60 + size + (size & 1)
        if name.startswith("#1/"):
            length = int(name[3:])
            name, body = body[:length].rstrip(b"\0").decode(errors="replace"), body[length:]
        elif name == "//":
            long_names = body
            continue
        elif re.fullmatch(r"/\d+", name):
            start = int(name[1:])
            name = re.split(rb"[\0\n]", long_names[start:])[0].decode(errors="replace")
        if name in ("/", "/SYM64/", "/<ECSYMBOLS>/") or name.startswith("__.SYMDEF"):
            continue
        loaded = sections(body)
        out.append({"name": normal(name.encode()).decode().replace("\\", "/"), "time": time, "raw": sha(body), "stamp": sha(stamped(body)),
                    "normal": sha(normal(stamped(body))), "path": paths.search(body) is not None,
                    "code": sha(b"".join(k.encode() + b"\0" + normal(v) for k, v in loaded.items())) if loaded is not None else "",
                    "differs": {k: sha(normal(v)) for k, v in (loaded or {}).items()} if len(loaded or {}) < 40 else {}})
    return out


result = {}
for entry in sorted((label / "store").iterdir()):
    meta = entry / ".mud-meta.json"
    if not meta.is_file():
        continue
    about = json.loads(meta.read_text())
    files = {}
    for file in sorted(entry.rglob("*")):
        if not file.is_file() or file.name in (".mud-meta.json", ".mud-files"):
            continue
        data = file.read_bytes()
        files[file.relative_to(entry).as_posix()] = one = {
            "size": len(data), "raw": sha(data), "normal": sha(normal(data)), "path": paths.search(data) is not None}
        if data[:8] == b"!<arch>\n":
            one["members"] = members(data)
    result[about["name"]] = {"key": about["key"], "files": files, "meta": about}
pathlib.Path(sys.argv[2]).write_text(json.dumps(result))
print(label.name, len(result), "entries")
