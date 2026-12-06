"""LJON v0.3 reader and writer (tree API), standard library only.

    loads(text) / load(fp)   LJON text -> dict / list / str / int / float / bool / None
    dumps(value, ...) / dump(value, fp, ...)   canonical JSON -> LJON encoding (spec section 10)

Errors are reported as LjonError (a ValueError) with a 1-based `line` attribute,
or None when no single line is to blame (a block still open at end of input).
"""
import re
from decimal import Decimal
from typing import Any, Dict, List, Optional, Tuple

__all__ = ["loads", "load", "dumps", "dump", "LjonError"]

MAX_DEPTH = 128          # most blocks that may be open at once when reading
_INT_MIN, _INT_MAX = -(1 << 63), (1 << 63) - 1


class LjonError(ValueError):
    def __init__(self, message: str, line: Optional[int] = None):
        super().__init__("line %d: %s" % (line, message) if line else message)
        self.message = message
        self.line = line


class _Msg(Exception):
    """A problem found below line level; the reader attaches the line number."""


# ---- lexical helpers --------------------------------------------------------

_INT = r"-?(?:0|[1-9][0-9]*)"
_INT_RE = re.compile(_INT)
_FLOAT_RE = re.compile(_INT + r"(?:\.[0-9]+(?:[eE][+-]?[0-9]+)?|[eE][+-]?[0-9]+)")
_DECIMAL_RE = re.compile(_INT + r"(?:\.[0-9]+)?")
_IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
_CONTROL_RE = re.compile("[\x00-\x1f\x7f]")
_CLOSER_RE = re.compile(r"\][0-9]*")
_DATE_RE = re.compile(
    r"([0-9]{4})-([0-9]{2})-([0-9]{2})"
    r"(?:T([0-9]{2}):([0-9]{2})(?::([0-9]{2})(?:\.[0-9]+)?)?(?:Z|[+-]([0-9]{2}):([0-9]{2}))?)?")
_DAYS = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)
_SCALARS = ("any", "int", "float", "decimal", "string", "bool", "ISODATE")
_BLANK = " \t"


def _valid_isodate(s: str) -> bool:
    m = _DATE_RE.fullmatch(s)
    if not m:
        return False
    y, mo, d = int(m.group(1)), int(m.group(2)), int(m.group(3))
    if not 1 <= mo <= 12 or d < 1:
        return False
    leap = (y % 4 == 0 and y % 100 != 0) or y % 400 == 0
    if d > _DAYS[mo - 1] + (1 if mo == 2 and leap else 0):
        return False
    if m.group(4) is not None and (int(m.group(4)) > 23 or int(m.group(5)) > 59):
        return False
    if m.group(6) is not None and int(m.group(6)) > 60:
        return False
    if m.group(7) is not None and (int(m.group(7)) > 23 or int(m.group(8)) > 59):
        return False
    return True


def _quoted_end(s: str, pos: int) -> int:
    """Index just past the closing quote of the quoted value at pos, or -1."""
    i = pos + 1
    n = len(s)
    while i < n:
        if s[i] == '"':
            if i + 1 < n and s[i + 1] == '"':
                i += 2
                continue
            return i + 1
        i += 1
    return -1


_ESC = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\"}
_HEX = frozenset("0123456789abcdefABCDEF")


def _unquote(tok: str) -> str:
    """tok starts with '"' and must end with the matching closing quote."""
    out: List[str] = []
    i, n = 1, len(tok)
    while True:
        if i >= n:
            raise _Msg("unterminated quoted value")
        c = tok[i]
        if c == '"':
            if i + 1 < n and tok[i + 1] == '"':
                out.append('"')
                i += 2
                continue
            if i + 1 != n:
                raise _Msg("unexpected text after the closing quote")
            return "".join(out)
        if c == "\\":
            if i + 1 >= n:
                raise _Msg("unterminated quoted value")
            e = tok[i + 1]
            if e in _ESC:
                out.append(_ESC[e])
            elif e == "u":
                digits = tok[i + 2:i + 6]
                if len(digits) != 4 or not all(h in _HEX for h in digits):
                    raise _Msg("\\u must be followed by four hexadecimal digits")
                cp = int(digits, 16)
                if 0xD800 <= cp <= 0xDFFF:
                    raise _Msg("\\u escape names a surrogate")
                out.append(chr(cp))
                i += 4
            else:
                raise _Msg("invalid escape '\\%s' (use \\\\ for a backslash)" % e)
            i += 2
            continue
        if c < " " or c == "\x7f":
            raise _Msg("control character in quoted value (use an escape)")
        out.append(c)
        i += 1


def _parse_int64(text: str) -> int:
    if len(text) > 20:
        raise _Msg("integer '%s' does not fit in 64 bits" % text)
    v = int(text)
    if not _INT_MIN <= v <= _INT_MAX:
        raise _Msg("integer '%s' does not fit in 64 bits" % text)
    return v


def _parse_double(text: str) -> float:
    v = float(text)
    if v - v != 0:      # overflow to infinity
        raise _Msg("float '%s' is out of range" % text)
    return v


# ---- types ------------------------------------------------------------------

class _Type:
    """A scalar type (fields is None) or a compound type."""
    __slots__ = ("name", "nullable", "lo", "hi", "members", "fields", "leaves")

    def __init__(self, name: str = "any", fields: Optional[List[Tuple[str, "_Type"]]] = None):
        self.name = name
        self.nullable = False
        self.lo = self.hi = None          # parsed range bounds (int, float or Decimal)
        self.members = None               # enum members
        self.fields = fields
        self.leaves = 0 if fields is None else sum(t.leaves if t.fields is not None else 1 for _, t in fields)

    @property
    def is_any(self) -> bool:
        return self.name == "any" and self.fields is None


class _TypeParser:
    """Parses type declarations and keeps the alias registry."""

    def __init__(self) -> None:
        self.aliases: Dict[str, _Type] = {}

    def parse(self, s: str, pos: int) -> Tuple[_Type, int, bool]:
        """s[pos] is just after '<'. Parses through the closing '>'; returns (type, pos, defined_alias)."""
        t, pos, definition = self._expression(s, pos, True)
        if pos >= len(s) or s[pos] != ">":
            raise _Msg("expected '>' to close the type declaration")
        return t, pos + 1, definition

    @staticmethod
    def key(s: str, pos: int) -> Tuple[Optional[str], int]:
        """An identifier or quoted key at s[pos]; (None, pos) if there is none."""
        if pos < len(s) and s[pos] == '"':
            end = _quoted_end(s, pos)
            if end < 0:
                raise _Msg("unterminated quoted value")
            return _unquote(s[pos:end]), end
        m = _IDENT_RE.match(s, pos)
        if not m:
            return None, pos
        return m.group(), m.end()

    @staticmethod
    def _identifier(s: str, pos: int, what: str) -> Tuple[str, int]:
        m = _IDENT_RE.match(s, pos)
        if not m:
            raise _Msg("expected " + what)
        return m.group(), m.end()

    def _expression(self, s: str, pos: int, top: bool) -> Tuple[_Type, int, bool]:
        if pos < len(s) and s[pos] == "{":
            t, pos = self._compound(s, pos)
            return t, pos, False
        name, pos = self._identifier(s, pos, "a type name")
        if top and pos < len(s) and s[pos] == ":":
            pos += 1
            if name in _SCALARS:
                raise _Msg("alias name '%s' is a predefined type" % name)
            if pos < len(s) and s[pos] == "{":
                t, pos = self._compound(s, pos)
            else:
                target, pos = self._identifier(s, pos, "a type after ':' in the alias definition")
                if target not in _SCALARS:
                    raise _Msg("alias '%s' must name a predefined or compound type, not '%s'" % (name, target))
                t, pos = self._scalar(target, s, pos)
            self.aliases[name] = t
            return t, pos, True
        if name in _SCALARS:
            t, pos = self._scalar(name, s, pos)
            return t, pos, False
        if name not in self.aliases:
            raise _Msg("unknown type or undefined alias '%s'" % name)
        return self.aliases[name], pos, False

    @staticmethod
    def _bound(name: str, text: str):
        if name == "int":
            if not _INT_RE.fullmatch(text):
                raise _Msg("'%s' is not a valid int bound" % text)
            return _parse_int64(text)
        if name == "float":
            if not (_INT_RE.fullmatch(text) or _FLOAT_RE.fullmatch(text)):
                raise _Msg("'%s' is not a valid float bound" % text)
            return _parse_double(text)
        if not _DECIMAL_RE.fullmatch(text):
            raise _Msg("'%s' is not a valid decimal bound" % text)
        return Decimal(text)

    def _scalar(self, name: str, s: str, pos: int) -> Tuple[_Type, int]:
        t = _Type(name)
        if pos < len(s) and s[pos] == "(":
            close = s.find(")", pos)
            if close < 0:
                raise _Msg("expected ')' to close the constraint")
            inner = s[pos + 1:close]
            pos = close + 1
            if name == "string":
                t.members = inner.split("|")
                for m in t.members:
                    if not m:
                        raise _Msg("empty member in the list of allowed values")
                    if not re.fullmatch(r"[A-Za-z0-9_.\-]+", m):
                        raise _Msg("invalid character in allowed value '%s'" % m)
            elif name in ("int", "float", "decimal"):
                dots = inner.find("..")
                if dots < 0:
                    raise _Msg("expected a range 'min..max'")
                lo, hi = inner[:dots], inner[dots + 2:]
                if not lo and not hi:
                    raise _Msg("a range needs at least one bound")
                t.lo = self._bound(name, lo) if lo else None
                t.hi = self._bound(name, hi) if hi else None
                if lo and hi and t.lo > t.hi:
                    raise _Msg("range minimum is above its maximum")
            else:
                raise _Msg("type '%s' takes no constraint" % name)
        if pos < len(s) and s[pos] == "?":
            if name == "any":
                raise _Msg("'any' is always nullable and takes no '?'")
            t.nullable = True
            pos += 1
        return t, pos

    def _compound(self, s: str, pos: int) -> Tuple[_Type, int]:
        fields: List[Tuple[str, _Type]] = []
        pos += 1    # '{'
        while True:
            name, pos = self.key(s, pos)
            if name is None:
                raise _Msg("expected a field name in the compound type")
            if any(n == name for n, _ in fields):
                raise _Msg("duplicate field '%s' in compound type" % name)
            ftype = _Type()
            if pos < len(s) and s[pos] == "<":
                ftype, pos, _ = self._expression(s, pos + 1, False)
                if pos >= len(s) or s[pos] != ">":
                    raise _Msg("expected '>' after the field type")
                pos += 1
            fields.append((name, ftype))
            if pos < len(s) and s[pos] == ",":
                pos += 1
                continue
            if pos >= len(s) or s[pos] != "}":
                raise _Msg("expected '}' or ',' in the compound type")
            return _Type("", fields), pos + 1


def _check_constraints(t: _Type, v: Any) -> None:
    if v is None or t.is_any:
        return
    if t.members is not None:
        if v not in t.members:
            raise _Msg("'%s' is not one of the allowed values" % v)
        return
    if t.lo is None and t.hi is None:
        return
    x = Decimal(v) if t.name == "decimal" else v
    if t.lo is not None and x < t.lo:
        raise _Msg("value is below the minimum")
    if t.hi is not None and x > t.hi:
        raise _Msg("value is above the maximum")


def _check_bare(tok: str) -> None:
    if tok[0] in _BLANK or tok[-1] in _BLANK:
        raise _Msg("leading or trailing whitespace in an unquoted value (quote it to keep it)")
    if _CONTROL_RE.search(tok):
        raise _Msg("control character in an unquoted value")


def _inferred(tok: str) -> Any:
    """Typed by its text (spec 5.3)."""
    if tok[0] == '"':
        return _unquote(tok)
    _check_bare(tok)
    if tok == "~":
        return None
    if tok == "true":
        return True
    if tok == "false":
        return False
    if _INT_RE.fullmatch(tok):
        return _parse_int64(tok)
    if _FLOAT_RE.fullmatch(tok):
        return _parse_double(tok)
    return tok


def _typed(tok: str, t: _Type) -> Any:
    """Typed by the declared scalar type (spec 5.4)."""
    if t.is_any:
        return _inferred(tok)
    quoted = tok[0] == '"'
    if not quoted and tok == "~":
        if not t.nullable:
            raise _Msg("null where <%s> is expected (the type is not nullable)" % t.name)
        return None
    name = t.name
    if name in ("string", "ISODATE"):
        if quoted:
            v = _unquote(tok)
        else:
            _check_bare(tok)
            v = tok
        if name == "ISODATE" and not _valid_isodate(v):
            raise _Msg("'%s' is not a valid ISODATE" % v)
    else:
        if quoted:
            raise _Msg("quoted value where <%s> is expected" % name)
        _check_bare(tok)
        if name == "int":
            if not _INT_RE.fullmatch(tok):
                raise _Msg("'%s' is not a valid int" % tok)
            v = _parse_int64(tok)
        elif name == "float":
            if not (_INT_RE.fullmatch(tok) or _FLOAT_RE.fullmatch(tok)):
                raise _Msg("'%s' is not a valid float" % tok)
            v = _parse_double(tok)
        elif name == "decimal":
            if not _DECIMAL_RE.fullmatch(tok):
                raise _Msg("'%s' is not a valid decimal" % tok)
            v = tok
        else:
            if tok not in ("true", "false"):
                raise _Msg("'%s' is not a valid bool" % tok)
            v = tok == "true"
    _check_constraints(t, v)
    return v


# ---- reader -----------------------------------------------------------------

class _Frame:
    __slots__ = ("is_array", "container", "type", "count", "line")

    def __init__(self, is_array: bool, container: Any, type_: Optional[_Type], line: int):
        self.is_array = is_array
        self.container = container
        self.type = type_
        self.count = 0
        self.line = line


class _Reader:
    UNKNOWN, OBJECT, ARRAY, DONE = range(4)

    def __init__(self) -> None:
        self.root_value: Any = {}
        self.stack = [_Frame(False, self.root_value, None, 0)]
        self.types = _TypeParser()
        self.root = self.UNKNOWN
        self.line_no = 0

    def fail(self, msg: str) -> "None":
        raise LjonError(msg, self.line_no)

    def line(self, text: str) -> None:
        self.line_no += 1
        if self.line_no == 1 and text.startswith("﻿"):
            self.fail("a byte order mark is not allowed")
        if text.endswith("\r"):
            text = text[:-1]
        try:
            text.encode("utf-8")
        except UnicodeEncodeError:
            self.fail("invalid UTF-8")
        body = text.lstrip(_BLANK)
        if not body or body[0] == "#":
            return
        if body[-1] in _BLANK:
            self.fail("trailing whitespace")
        if self.root == self.DONE:
            self.fail("content after the end of the root value")
        try:
            if self.root == self.UNKNOWN and not self._decide_root(body):
                return
            if self.stack[-1].is_array:
                self._array_line(body)
            else:
                self._object_line(body)
        except _Msg as e:
            self.fail(str(e))

    def finish(self) -> Any:
        if len(self.stack) > 1:
            f = self.stack[-1]
            raise LjonError("unclosed %s, opened at line %d" %
                            ("array (missing ']')" if f.is_array else "object (missing ';')", f.line))
        return self.root_value

    # -- structure

    def _push(self, frame: _Frame) -> None:
        if len(self.stack) > MAX_DEPTH:
            self.fail("nesting deeper than %d levels" % MAX_DEPTH)
        self.stack.append(frame)

    def _pop(self) -> None:
        self.stack.pop()
        if len(self.stack) == 1 and self.root == self.ARRAY:
            self.root = self.DONE

    def _add(self, key: Optional[str], value: Any) -> None:
        parent = self.stack[-1].container
        if key is None:
            parent.append(value)
        else:
            parent[key] = value     # duplicate key: last value, first position

    def _decide_root(self, body: str) -> bool:
        """Decides the root form from the first content line; False when consumed here."""
        if body[0] == "<":
            if body[-1] == ">":
                return True         # a type definition; the root is still open
            self.root = self.ARRAY
            self._open_array(body, 1, None)
            return False
        try:
            key, pos = _TypeParser.key(body, 0)
        except _Msg:
            key, pos = None, 0      # not a key; reported when read as a value
        if key is not None and pos < len(body) and body[pos] in ":<":
            self.root = self.OBJECT
            return True
        if body[0] in ";]" or (body[0] != '"' and (":" in body or "<" in body)):
            self.root = self.OBJECT     # not a root scalar: reported as a malformed statement
            return True
        self.root_value = _inferred(body)
        self.root = self.DONE
        return False

    def _open_array(self, body: str, pos: int, key: Optional[str]) -> None:
        t, pos, _ = self.types.parse(body, pos)
        if body[pos:] != ":[":
            raise _Msg("expected ':[' after the type declaration" +
                       (" of '%s' (only arrays have a type declaration)" % key if key is not None else ""))
        arr: List[Any] = []
        if len(self.stack) == 1 and key is None:
            self.root_value = arr
        else:
            self._add(key, arr)
        self._push(_Frame(True, arr, t, self.line_no))

    def _object_line(self, body: str) -> None:
        if body == ";":
            if len(self.stack) == 1:
                raise _Msg("';' without an open object")
            self._pop()
            return
        if _CLOSER_RE.fullmatch(body):
            raise _Msg("']' without an open array")
        if body[0] == "<":
            if body[-1] != ">":
                raise _Msg("an array needs a key here")
            _, pos, definition = self.types.parse(body, 1)
            if pos != len(body):
                raise _Msg("unexpected text after the type definition")
            if not definition:
                raise _Msg("expected a type definition '<Alias:Type>'")
            return
        key, pos = _TypeParser.key(body, 0)
        if key is None:
            raise _Msg("expected a key")
        if pos == len(body):
            raise _Msg("expected ':' after key '%s'" % key)
        if body[pos] == ":":
            rest = body[pos + 1:]
            if not rest:
                child: Dict[str, Any] = {}
                self._add(key, child)
                self._push(_Frame(False, child, None, self.line_no))
            elif rest == "[":
                raise _Msg("array '%s' requires a type declaration, e.g. %s<any>:[" % (key, key))
            else:
                self._add(key, _inferred(rest))
        elif body[pos] == "<":
            self._open_array(body, pos + 1, key)
        else:
            raise _Msg("expected ':' after key '%s'" % key)

    def _array_line(self, body: str) -> None:
        frame = self.stack[-1]
        if _CLOSER_RE.fullmatch(body):
            if len(body) > 1:
                if body[1] == "0" and len(body) > 2:
                    raise _Msg("closer count has a leading zero")
                if body[1:] != str(frame.count):
                    raise _Msg("array has %d element(s), its closer says %s" % (frame.count, body[1:]))
            self._pop()
            return
        frame.count += 1
        t = frame.type
        if t.fields is not None:
            frame.container.append(self._row(body, t))
        elif t.is_any and body == ":":
            child: Dict[str, Any] = {}
            frame.container.append(child)
            self._push(_Frame(False, child, None, self.line_no))
        elif t.is_any and body[0] == "<":
            self._open_array(body, 1, None)
        else:
            frame.container.append(_typed(body, t))

    def _row(self, body: str, t: _Type) -> Dict[str, Any]:
        cells: List[str] = []
        pos, n = 0, len(body)
        while True:
            if pos < n and body[pos] == '"':
                end = _quoted_end(body, pos)
                if end < 0:
                    raise _Msg("unterminated quoted value")
                if end < n and body[end] != ",":
                    raise _Msg("expected ',' after the quoted value")
            else:
                end = body.find(",", pos)
                if end < 0:
                    end = n
            cells.append(body[pos:end])
            if end == n:
                break
            pos = end + 1
        if len(cells) != t.leaves:
            raise _Msg("row has %d cell(s), expected %d" % (len(cells), t.leaves))
        return self._row_object(t, cells, [0])

    def _row_object(self, t: _Type, cells: List[str], k: List[int]) -> Dict[str, Any]:
        obj: Dict[str, Any] = {}
        for name, ft in t.fields:
            if ft.fields is not None:
                obj[name] = self._row_object(ft, cells, k)
            else:
                cell = cells[k[0]]
                k[0] += 1
                if not cell:
                    raise _Msg('empty cell (write ~ for null or "" for an empty string)')
                obj[name] = _typed(cell, ft)
        return obj


def loads(text: str) -> Any:
    """Parse an LJON document into plain Python data."""
    if not isinstance(text, str):
        raise TypeError("loads() needs a str, not %s" % type(text).__name__)
    reader = _Reader()
    for ln in text.split("\n"):
        reader.line(ln)
    return reader.finish()


def load(fp) -> Any:
    """Parse an LJON document read from a file object (text, or bytes holding UTF-8)."""
    data = fp.read()
    if isinstance(data, (bytes, bytearray)):
        try:
            data = bytes(data).decode("utf-8")      # strict; a BOM stays and is rejected
        except UnicodeDecodeError as e:
            raise LjonError("invalid UTF-8: %s" % e.reason)
    return loads(data)


# ---- writer -----------------------------------------------------------------

_Fields = List[Tuple[str, Any]]     # a compound type: (name, type) pairs
_ANY = ("any", False)               # a scalar type: (name, nullable)


def _is_scalar(v: Any) -> bool:
    return v is None or isinstance(v, (bool, int, float, str))


def _kind(v: Any) -> str:
    return "bool" if isinstance(v, bool) else "int" if isinstance(v, int) else \
        "float" if isinstance(v, float) else "string"


def _checked(s: str) -> str:
    try:
        s.encode("utf-8")
    except UnicodeEncodeError:
        raise LjonError("string is not valid UTF-8 (lone surrogate)")
    return s


def _quote(s: str) -> str:
    out = ['"']
    for c in _checked(s):
        if c == '"':
            out.append('""')
        elif c == "\\":
            out.append("\\\\")
        elif c == "\n":
            out.append("\\n")
        elif c == "\r":
            out.append("\\r")
        elif c == "\t":
            out.append("\\t")
        elif c < " " or c == "\x7f":
            out.append("\\u%04x" % ord(c))
        else:
            out.append(c)
    out.append('"')
    return "".join(out)


def _key_text(key: Any) -> str:
    if not isinstance(key, str):
        raise TypeError("object keys must be str, not %s" % type(key).__name__)
    return key if _IDENT_RE.fullmatch(key) else _quote(key)


def _int_text(v: int) -> str:
    if not _INT_MIN <= v <= _INT_MAX:
        raise LjonError("integer %d does not fit in 64 bits" % v)
    return str(v)


def _format_double(d: float, keep_float: bool) -> str:
    """ECMAScript Number::toString text; keep_float adds '.0' to integer values in plain notation."""
    if d - d != 0:
        raise LjonError("LJON cannot represent a non-finite float")
    if d == 0:
        return "0.0" if keep_float else "0"
    mant, _, e = repr(abs(d)).partition("e")        # repr gives the shortest round-trip digits
    whole, _, frac = mant.partition(".")
    digits = whole + frac
    exp10 = len(whole) - 1 + int(e or 0)
    exp10 -= len(digits) - len(digits.lstrip("0"))
    digits = digits.strip("0")
    n = len(digits)
    out = "-" if d < 0 else ""
    if -6 <= exp10 <= 20:
        if exp10 < 0:
            out += "0." + "0" * (-exp10 - 1) + digits
        elif n <= exp10 + 1:
            out += digits + "0" * (exp10 + 1 - n) + (".0" if keep_float else "")
        else:
            out += digits[:exp10 + 1] + "." + digits[exp10 + 1:]
    else:
        out += digits[0] + ("." + digits[1:] if n > 1 else "")
        out += "e" + ("-" if exp10 < 0 else "+") + str(abs(exp10))
    return out


def _string_text(s: str, position: str, inferred: bool, any_array: bool) -> str:
    """position is 'entry', 'element', 'cell' or 'root'."""
    _checked(s)
    q = (not s or s[0] in _BLANK or s[-1] in _BLANK or s[0] == '"' or bool(_CONTROL_RE.search(s))
         or s == "~")
    if inferred:
        q = q or s in ("true", "false") or bool(_INT_RE.fullmatch(s) or _FLOAT_RE.fullmatch(s))
    if not q:
        if position == "entry":
            q = s == "["
        elif position == "element":
            q = s[0] in "#]" or (any_array and (s == ":" or s[0] == "<"))
        elif position == "cell":
            q = s[0] in "#]" or "," in s
        else:
            q = s[0] in "#;]\ufeff" or ":" in s or "<" in s
    return _quote(s) if q else s


def _inferred_text(v: Any, position: str, any_array: bool = False) -> str:
    if v is None:
        return "~"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return _int_text(v)
    if isinstance(v, float):
        return _format_double(v, True)
    return _string_text(v, position, True, any_array)


def _typed_text(v: Any, t: Tuple[str, bool], position: str) -> str:
    name, nullable = t
    if name == "any":
        return _inferred_text(v, position, True)
    if v is None:
        if not nullable:
            raise LjonError("null in a non-nullable <%s>" % name)    # not reachable from inference
        return "~"
    if name == "int":
        return _int_text(v)
    if name == "float":
        return _format_double(v, False) if isinstance(v, float) else _int_text(v)
    if name == "bool":
        return "true" if v else "false"
    return _string_text(v, position, False, False)


def _type_text(t: Any) -> str:
    if isinstance(t, tuple):
        return t[0] + ("?" if t[1] else "")
    return "{" + ",".join(_key_text(n) + ("" if ft == _ANY else "<" + _type_text(ft) + ">")
                          for n, ft in t) + "}"


def _scalar_type_of(values: List[Any], typed: bool) -> Tuple[str, bool]:
    """Rule 2: the scalar type of a column or array of scalars."""
    kind = ""
    has_null = mixed = False
    for v in values:
        if v is None:
            has_null = True
            continue
        k = _kind(v)
        if not kind or kind == k:
            kind = k
        elif {kind, k} == {"int", "float"}:
            kind = "float"
        else:
            mixed = True
    if not typed or mixed or not kind:
        return _ANY
    return (kind, has_null)


def _uniform_type(objects: List[dict], typed: bool) -> Optional[_Fields]:
    """Rule 3: the compound type when the objects share one uniform shape."""
    first = objects[0]
    if not first or any(len(o) != len(first) for o in objects):
        return None
    fields: _Fields = []
    for name in first:
        column = []
        for o in objects:
            if name not in o:
                return None
            column.append(o[name])
        has_obj = any(isinstance(v, dict) for v in column)
        if not has_obj:
            if not all(_is_scalar(v) for v in column):
                return None
            fields.append((name, _scalar_type_of(column, typed)))
        else:
            if not all(isinstance(v, dict) for v in column):
                return None
            sub = _uniform_type(column, typed)
            if sub is None:
                return None
            fields.append((name, sub))
    return fields


def _infer_type(arr: list, typed: bool) -> Any:
    if not arr:
        return _ANY
    if all(_is_scalar(v) for v in arr):
        return _scalar_type_of(arr, typed)
    if all(isinstance(v, dict) for v in arr):
        return _uniform_type(arr, typed) or _ANY
    return _ANY


class _Writer:
    def __init__(self, typed: bool, counts: bool, indent: int):
        self.typed, self.counts, self.indent = typed, counts, indent
        self.out: List[str] = []

    def line(self, depth: int, text: str) -> None:
        self.out.append(" " * (depth * self.indent) + text + "\n")

    def root(self, v: Any) -> None:
        if isinstance(v, dict):
            self.fields(v, 0)
        elif isinstance(v, (list, tuple)):
            self.array(None, v, 0)
        elif _is_scalar(v):
            self.line(0, _inferred_text(v, "root"))
        else:
            raise TypeError("cannot encode %s" % type(v).__name__)

    def fields(self, obj: dict, depth: int) -> None:
        for key, v in obj.items():
            if isinstance(v, dict):
                self.line(depth, _key_text(key) + ":")
                self.fields(v, depth + 1)
                self.line(depth, ";")
            elif isinstance(v, (list, tuple)):
                self.array(key, v, depth)
            elif _is_scalar(v):
                self.line(depth, _key_text(key) + ":" + _inferred_text(v, "entry"))
            else:
                raise TypeError("cannot encode %s" % type(v).__name__)

    def array(self, key: Optional[str], arr: Any, depth: int) -> None:
        arr = list(arr)
        t = _infer_type(arr, self.typed)
        decl = "<" + _type_text(t) + ">:["
        self.line(depth, (_key_text(key) if key is not None else "") + decl)
        for v in arr:
            if isinstance(t, list):
                self.line(depth + 1, ",".join(self.cells(t, v)))
            elif t == _ANY and isinstance(v, dict):
                self.line(depth + 1, ":")
                self.fields(v, depth + 2)
                self.line(depth + 1, ";")
            elif t == _ANY and isinstance(v, (list, tuple)):
                self.array(None, v, depth + 1)
            elif t == _ANY and not _is_scalar(v):
                raise TypeError("cannot encode %s" % type(v).__name__)
            else:
                self.line(depth + 1, _typed_text(v, t, "element"))
        self.line(depth, "]%d" % len(arr) if self.counts else "]")

    def cells(self, t: _Fields, obj: dict) -> List[str]:
        out: List[str] = []
        for name, ft in t:
            if isinstance(ft, list):
                out.extend(self.cells(ft, obj[name]))
            else:
                out.append(_typed_text(obj[name], ft, "cell"))
        return out


def dumps(value: Any, *, typed: bool = True, counts: bool = False, indent: int = 2) -> str:
    """Encode JSON-model data as canonical LJON (spec section 10).

    typed=False writes the untyped variant (no field types, `any` arrays);
    counts=True writes closers as `]N`.
    """
    w = _Writer(typed, counts, indent)
    try:
        w.root(value)
    except RecursionError:
        raise LjonError("nesting too deep (cyclic data?)")
    return "".join(w.out)


def dump(value: Any, fp, *, typed: bool = True, counts: bool = False, indent: int = 2) -> None:
    """Like dumps(), writing to a text file object."""
    fp.write(dumps(value, typed=typed, counts=counts, indent=indent))
