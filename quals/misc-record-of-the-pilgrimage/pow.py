#!/usr/local/bin/python
import sys
import io
import zipfile
import pickle
import base64
import binascii
import hmac
import hashlib
import secrets
import itertools
import collections


SECRET = b"ProutProutProut"

M = 9973
MAX_B64 = 4_000_000         
MAX_LOG = 3_000_000          
MAX_ZIP_DECLARED = 8_000_000  

ALLOWED_ENTRIES = {
    "log", "json", "renpy_version", "signatures", "extra_info", "screenshot.png",
}



def derive_value(label, nonce):
    d = hashlib.sha256((label + "|" + nonce.lower()).encode()).digest()
    return int.from_bytes(d[:2], "big") % 97


def init_state(nonce):
    a = derive_value("monkey", nonce)
    b = (derive_value("k4lizen", nonce) + a) % 97
    c = (derive_value("meow", nonce) ^ b) % 97
    j = derive_value("robroblore", nonce)
    return dict(a=a, b=b, c=c, j=j, p=0, w=0, r=0, d=0, m=0, t=0)


def apply_choice(s, courage, wisdom, bond, doubt, trust):
    a, b, c, j = s["a"], s["b"], s["c"], s["j"]
    p, w, r, d, m = s["p"], s["w"], s["r"], s["d"], s["m"]
    n = {}
    n["a"] = (a * 7 + b * 3 + c * 5 + j + courage * 17 + wisdom * 11 + trust) % M
    n["b"] = (b * 5 + c * 7 + j * 3 + a + bond * 19 + doubt * 13 + trust) % M
    n["c"] = (c * 11 + a * 2 + b * 13 + j + courage * 7 + doubt * 23) % M
    n["j"] = (j * 17 + a * 3 + b * 5 + c * 7 + wisdom * 29 + bond * 31) % M
    n["p"] = (p * 3 + w + r * 2 + d + courage * 37 + a) % M
    n["w"] = (w * 5 + d * 3 + m + wisdom * 41 + b) % M
    n["r"] = (r * 7 + p * 2 + m * 3 + bond * 43 + c) % M
    n["d"] = (d * 11 + w * 2 + p + doubt * 47 + j) % M
    n["m"] = (m * 13 + a + b * 2 + c * 3 + trust * 53) % M
    noise = (a + b + c) % 3  # old a, b, c, exactly like the game
    delta = 4 * (trust + 3 + noise + 2 * (j % 5) - 3 * (p % 7) + 4 * (w % 11)
                 - 5 * (r % 13) + (d % 17) - 11 * (m % 19))
    n["t"] = s["t"] + delta
    return n



MENUS = [
    [(4, -2, 1, 3, 0), (-1, 5, 2, -3, 1), (2, 1, -2, 5, -1)],
    [(-2, 5, 2, -1, 1), (5, -2, 1, 3, -1), (1, 3, 5, 2, 2), (0, 5, -1, 4, 0)],
    [(-1, 3, 4, -3, 3), (3, 1, -3, 5, -2), (1, 5, 1, 4, 0), (5, -2, -4, 3, -3)],
    [(5, -1, 2, 1, 1), (-1, 5, 2, -2, 2), (1, 2, 5, 1, 3), (2, 4, -1, 3, 0)],
    [(-1, 5, 1, 2, 1), (5, -1, 4, -2, 2), (2, 1, -3, 5, -2), (0, 4, 2, 3, 3)],
]

STATE_KEYS = ["a", "b", "c", "j", "p", "w", "r", "d", "m"]


def replay(nonce, path):
    s = init_state(nonce)
    for choice in path:
        s = apply_choice(s, *choice)
    return s


def reachable_states(nonce):
    out = set()
    for path in itertools.product(*MENUS):
        s = replay(nonce, path)
        out.add(tuple(s[k] for k in STATE_KEYS))
    return out




HEX = set("0123456789abcdef")


def _tag(rand_part):
    return hmac.new(SECRET, b"nonce|" + rand_part.encode(),
                    hashlib.sha256).hexdigest()[:32]


def issue_nonce():
    r = secrets.token_hex(16)
    return r + _tag(r)


def nonce_ok(n):
    if not isinstance(n, str) or len(n) != 64 or not set(n) <= HEX:
        return False
    return hmac.compare_digest(_tag(n[:32]), n[32:])




SAFE_BUILTINS = {
    "set", "frozenset", "list", "dict", "tuple", "int", "float", "str",
    "bytes", "bool", "complex", "slice", "range",
}


class Stub:
    """Inert stand-in for any renpy.* / store.* class. Runs no real code."""

    def __init__(self, *a, **k):
        pass

    def __setstate__(self, state):
        pass

    def append(self, x):
        pass

    def extend(self, x):
        pass

    def add(self, x):
        pass

    def update(self, *a, **k):  
        pass

    def __setitem__(self, k, v):
        pass


class SafeUnpickler(pickle.Unpickler):
    def find_class(self, module, name):
        if module == "builtins" and name in SAFE_BUILTINS:
            return super().find_class(module, name)
        if module == "collections" and name == "OrderedDict":
            return collections.OrderedDict
        if module.split(".")[0] in ("renpy", "store", "_renpy"):
            return type(name, (Stub,), {})
        raise pickle.UnpicklingError("blocked %s.%s" % (module, name))


def load_roots(save_bytes):
    with zipfile.ZipFile(io.BytesIO(save_bytes)) as z:
        infos = z.infolist()
        names = {i.filename for i in infos}
        if "log" not in names or not names <= ALLOWED_ENTRIES:
            raise ValueError("unexpected zip entries")
        if len(infos) != len(names):
            raise ValueError("duplicate zip entries")
        if sum(i.file_size for i in infos) > MAX_ZIP_DECLARED:
            raise ValueError("declared size too large")
        
        with z.open("log") as f:
            raw = f.read(MAX_LOG + 1)
    if len(raw) > MAX_LOG:
        raise ValueError("log too large")
    obj = SafeUnpickler(io.BytesIO(raw)).load()
    if not (isinstance(obj, tuple) and len(obj) == 2):
        raise ValueError("unexpected log layout")
    roots = obj[0] 
    if not isinstance(roots, dict):
        raise ValueError("unexpected roots")
    return roots


def store_get(roots, name):
    return roots.get("store." + name)


VAR_NAMES = [
    "record_a", "record_b", "record_c", "jade_token",
    "pilgrimage_courage", "pilgrimage_wisdom", "pilgrimage_bond",
    "pilgrimage_doubt", "pilgrimage_memory",
]


def check(nonce, save_bytes):
    nonce = nonce.strip().lower()
    if not nonce_ok(nonce):
        return False
    roots = load_roots(save_bytes)
    if store_get(roots, "challenge_nonce") != nonce:
        return False
    vals = [store_get(roots, k) for k in VAR_NAMES]
    trust = store_get(roots, "trust_level")
    if any(type(v) is not int for v in vals + [trust]):
        return False
    if trust != 6:
        return False
    return tuple(vals) in reachable_states(nonce)





def say(msg):
    print(msg, flush=True)


def read_line(limit):
    """Read one line of at most `limit` bytes; None if it is longer."""
    line = sys.stdin.buffer.readline(limit + 2)
    if len(line) > limit + 1:
        return None
    return line.strip()


def main():
    say("1) get nonce")
    say("2) submit save")
    choice = read_line(16)

    if choice == b"1":
        say(issue_nonce())
        return

    if choice == b"2":
        say("Nonce:")
        nonce_raw = read_line(200)
        if nonce_raw is None:
            say("Wrong!")
            return
        say("Save (base64, one line):")
        b64 = read_line(MAX_B64)
        if b64 is None:
            say("Too large.")
            return
        try:
            save_bytes = base64.b64decode(b64, validate=True)
            ok = check(nonce_raw.decode("ascii"), save_bytes)
        except (binascii.Error, UnicodeDecodeError):
            ok = False
        except Exception:
            ok = False
        if ok:
            with open("flag.txt") as f:
                say(f.read().strip())
        else:
            say("Wrong!")
            sys.exit(1)
        return

    say("Wrong!")


if __name__ == "__main__":
    main()

