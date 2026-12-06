#!/usr/bin/env python3
"""Runs the language-neutral fixtures (../tests/fixtures) plus a few extra checks."""
import io
import json
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ljon  # noqa: E402

FIXTURES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "fixtures")


def same(a, b):
    """Equality by value and kind (bool / int / float / str / None), dict key order included."""
    if isinstance(a, bool) or isinstance(b, bool):
        return isinstance(a, bool) and isinstance(b, bool) and a == b
    if isinstance(a, dict):
        return (isinstance(b, dict) and list(a) == list(b)
                and all(same(a[k], b[k]) for k in a))
    if isinstance(a, list):
        return isinstance(b, list) and len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    return type(a) is type(b) and a == b


def load_cases(name):
    with open(os.path.join(FIXTURES, name), encoding="utf-8") as f:
        return json.load(f)["tests"]


failures = []
total = 0


def check(label, ok, detail=""):
    global total
    total += 1
    if not ok:
        failures.append("%s: %s" % (label, detail))


def decode_fixtures():
    for i, c in enumerate(load_cases("decode.json")):
        label = "decode[%d] %s" % (i, c["name"])
        try:
            got = ljon.loads(c["input"])
        except ljon.LjonError as e:
            if not c.get("error"):
                check(label, False, "unexpected error: %s" % e)
            elif "line" in c:
                check(label, e.line == c["line"], "line %r, expected %r (%s)" % (e.line, c["line"], e))
            else:
                check(label, True)
            continue
        except Exception as e:  # any other exception is a bug
            check(label, False, "crashed: %r" % e)
            continue
        if c.get("error"):
            check(label, False, "accepted, got %r" % (got,))
        else:
            check(label, same(got, c["expected"]), "got %r, expected %r" % (got, c["expected"]))


def encode_fixtures():
    for i, c in enumerate(load_cases("encode.json")):
        label = "encode[%d] %s" % (i, c["name"])
        opts = c.get("options", {})
        try:
            got = ljon.dumps(c["input"], typed=not opts.get("untyped", False),
                             counts=bool(opts.get("counts", False)))
        except Exception as e:
            check(label, False, "crashed: %r" % e)
            continue
        check(label, got == c["expected"], "got %r, expected %r" % (got, c["expected"]))
        if not c.get("lossy"):
            try:
                back = ljon.loads(c["expected"])
            except ljon.LjonError as e:
                check(label + " (read back)", False, str(e))
                continue
            check(label + " (read back)", same(back, c["input"]), "got %r" % (back,))


def raises(exc, fn, *args, **kw):
    try:
        fn(*args, **kw)
    except exc:
        return True
    except Exception:
        return False
    return False


def extra_checks():
    check("loads(bytes) is a TypeError", raises(TypeError, ljon.loads, b"a:1\n"))
    check("loads(None) is a TypeError", raises(TypeError, ljon.loads, None))
    check("dumps(set) is a TypeError", raises(TypeError, ljon.dumps, {"a": {1}}))
    check("dumps(non-str key) is a TypeError", raises(TypeError, ljon.dumps, {1: 2}))
    check("dumps(tuple root) is an array", ljon.dumps((1, 2)) == "<int>:[\n  1\n  2\n]\n")
    for name, bad in (("NaN", math.nan), ("inf", math.inf), ("-inf", -math.inf)):
        check("%s rejected (entry)" % name, raises(ljon.LjonError, ljon.dumps, {"a": bad}))
        check("%s rejected (float array)" % name, raises(ljon.LjonError, ljon.dumps, [1.5, bad]))
        check("%s rejected (root)" % name, raises(ljon.LjonError, ljon.dumps, bad))
    check("int above 64 bits rejected", raises(ljon.LjonError, ljon.dumps, {"a": 1 << 63}))
    check("int below 64 bits rejected", raises(ljon.LjonError, ljon.dumps, [-(1 << 63) - 1]))
    check("64-bit bounds written", ljon.dumps([1 << 62, -(1 << 63)]).count("\n") == 4)
    check("lone surrogate rejected (dumps)", raises(ljon.LjonError, ljon.dumps, {"a": "\ud800"}))
    check("lone surrogate rejected (loads)", raises(ljon.LjonError, ljon.loads, "a:\ud800\n"))
    check("negative zero is zero", ljon.dumps({"a": -0.0}) == "a:0.0\n" and ljon.dumps([-0.0, 1.5]) == "<float>:[\n  0\n  1.5\n]\n")
    check("integer-valued float keeps .0 in an entry", ljon.dumps({"a": 3.0}) == "a:3.0\n")
    check("1e21 float", ljon.dumps(1e21) == "1e+21\n" and ljon.dumps(1e20) == "100000000000000000000.0\n")
    check("0.000001 / 1e-7", ljon.dumps([0.000001, 1e-7]) == "<float>:[\n  0.000001\n  1e-7\n]\n")
    check("load(text fp)", ljon.load(io.StringIO("a:1\n")) == {"a": 1})
    check("load(binary fp)", ljon.load(io.BytesIO("a:caf\u00e9\n".encode("utf-8"))) == {"a": "caf\u00e9"})
    check("load(binary fp, bad UTF-8)", raises(ljon.LjonError, ljon.load, io.BytesIO(b"a:\xff\n")))
    check("load(binary fp, BOM)", raises(ljon.LjonError, ljon.load, io.BytesIO(b"\xef\xbb\xbfa:1\n")))
    out = io.StringIO()
    ljon.dump({"a": [1, 2]}, out, counts=True, indent=4)
    check("dump(fp, counts, indent)", out.getvalue() == "a<int>:[\n    1\n    2\n]2\n")
    depth_ok = "".join("a:\n" for _ in range(128)) + ";\n" * 128
    check("128 nested blocks accepted", raises(Exception, ljon.loads, depth_ok) is False)
    depth_bad = "".join("a:\n" for _ in range(129)) + ";\n" * 129
    check("129 nested blocks rejected", raises(ljon.LjonError, ljon.loads, depth_bad))
    check("unclosed block reports its opening line", _line_of("a:\n x:1\n") == 1)
    check("error carries its line", _line_of("a:1\nb:2 \n") == 2)


def _line_of(text):
    try:
        ljon.loads(text)
    except ljon.LjonError as e:
        return e.line
    return "accepted"


# ---- randomised round trip --------------------------------------------------

STRINGS = ["", " ", "x", "hello world", "a,b", "#c", "]", "]5", "[", "~", ":", "<b>", "<", ";", "true", "false",
           "1", "-0", "01", "1.5", "1e5", " pad", "pad ", '"q"', 'a"b', "back\\slash", "l1\nl2", "tab\tx",
           "\x00", "\x7f", "\u00e9", "\u4e16\u754c", "\U0001F600", "a:b", "x=y", "42abc", "-", ".5", "+5",
           "\r", "12345678901234567890", "9223372036854775808", "\u2028"]
# fixed kind per key, so a column never mixes ints and floats
KEYS = {"id": "int", "n": "int", "x": "float", "y": "float", "s": "str", "b": "bool", "m": "mixed",
        "": "str", "a b": "int", "\u00e9": "float", "1st": "str", "q\"q": "mixed", "o": "obj", "l": "list"}
FLOATS = [0.0, 1.5, -2.5, 3.0, 1e21, 1e20, 1e-6, 1e-7, 5e-324, 1.7976931348623157e308, 123456789.125,
          0.1, 1 / 3, 2.0 ** 53, -1e-10, 100.0]


def rnd_string(r):
    if r.random() < 0.7:
        return r.choice(STRINGS)
    return "".join(chr(r.choice([r.randint(0, 0x7f), r.randint(0xa0, 0x2fff), r.randint(0x10000, 0x10ffff)]))
                   for _ in range(r.randint(0, 6)))


def rnd_int(r):
    return r.choice([0, 1, -1, 42, 2 ** 31, 2 ** 53 + 1, (1 << 63) - 1, -(1 << 63), r.randint(-1000, 1000)])


def rnd_float(r):
    return r.choice(FLOATS) if r.random() < 0.6 else r.uniform(-1e6, 1e6) * 10 ** r.randint(-12, 12)


def rnd_scalar(r, kind):
    if kind == "int":
        return rnd_int(r)
    if kind == "float":
        return rnd_float(r)
    if kind == "str":
        return rnd_string(r)
    if kind == "bool":
        return r.random() < 0.5
    return r.choice([rnd_string(r), r.random() < 0.5, rnd_int(r)])        # mixed: never a float


def rnd_dict(r, depth, keys=None):
    keys = keys if keys is not None else r.sample(list(KEYS), r.randint(0, 5))
    d = {}
    for k in keys:
        kind = KEYS[k]
        if kind == "obj":
            d[k] = rnd_dict(r, depth - 1) if depth > 0 else None
        elif kind == "list":
            d[k] = rnd_list(r, depth - 1) if depth > 0 else []
        else:
            d[k] = None if r.random() < 0.15 else rnd_scalar(r, kind)
    return d


def rnd_list(r, depth):
    mode = r.choice(["int", "float", "str", "bool", "mixed", "null", "rows", "rows", "dicts", "lists", "any"])
    n = r.randint(0, 5)
    nullable = lambda v: None if r.random() < 0.2 else v  # noqa: E731
    if mode in ("int", "float", "str", "bool", "mixed"):
        return [nullable(rnd_scalar(r, mode)) for _ in range(n)]
    if mode == "null":
        return [None] * n
    if mode == "rows":       # same keys, same order, fixed kinds: a compound array
        keys = r.sample(list(KEYS), r.randint(1, 5))
        return [rnd_dict(r, depth - 1, keys) for _ in range(max(n, 1))]
    if mode == "dicts":
        return [rnd_dict(r, depth - 1) for _ in range(n)]
    if mode == "lists":
        return [rnd_list(r, depth - 1) if depth > 0 else [] for _ in range(n)]
    out = []                 # anything, but scalars stay float-free: ints and floats must not share an array
    for _ in range(n):
        c = r.random()
        if c < 0.5 or depth <= 0:
            out.append(nullable(rnd_scalar(r, r.choice(["int", "str", "bool", "mixed"]))))
        elif c < 0.75:
            out.append(rnd_dict(r, depth - 1))
        else:
            out.append(rnd_list(r, depth - 1))
    return out


def rnd_root(r):
    c = r.random()
    if c < 0.15:
        return rnd_scalar(r, r.choice(["int", "float", "str", "bool"])) if r.random() < 0.9 else None
    if c < 0.45:
        return rnd_list(r, 3)
    return rnd_dict(r, 3)


def roundtrip():
    r = random.Random(20240607)
    for i in range(3000):
        v = rnd_root(r)
        for typed in (True, False):
            for counts in (False, True):
                label = "roundtrip[%d] typed=%s counts=%s" % (i, typed, counts)
                try:
                    text = ljon.dumps(v, typed=typed, counts=counts, indent=r.choice([0, 1, 2, 4]))
                    back = ljon.loads(text)
                except Exception as e:
                    check(label, False, "%r for %r" % (e, v))
                    continue
                check(label, same(back, v), "value %r -> %r -> %r" % (v, text, back))


def main():
    decode_fixtures()
    n_decode = total
    encode_fixtures()
    extra_checks()
    roundtrip()
    for f in failures[:40]:
        print("FAIL", f)
    if len(failures) > 40:
        print("... and %d more" % (len(failures) - 40))
    print("%d fixture cases (%d decode checks), %d total checks, %d failed"
          % (len(load_cases("decode.json")) + len(load_cases("encode.json")), n_decode,
             total, len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
