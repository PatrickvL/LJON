// LJON v0.3 reader and canonical writer (tree API).
// Spec: ../ljon_v0.3_specification.md. Reference: ../ljon_parser.h.
// Erasable TypeScript only (runs under Node type stripping), no dependencies.

export type LjonValue = null | boolean | number | bigint | string | LjonValue[] | { [key: string]: LjonValue };

export interface StringifyOptions {
  /** false: the untyped canonical variant (fewest characters). Default true. */
  typed?: boolean;
  /** Write closers as `]N`. Default false. */
  counts?: boolean;
  /** Spaces per open block. Default 2. */
  indent?: number;
}

/** Thrown for malformed LJON (with the 1-based `line`) and for data that cannot be encoded. */
export class LjonError extends Error {
  line: number | undefined;
  constructor(message: string, line?: number) {
    super(line === undefined ? message : `line ${line}: ${message}`);
    this.name = 'LjonError';
    this.line = line;
  }
}

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

const MAX_DEPTH = 128; // open objects/arrays below the root
const MAX_SAFE = BigInt(Number.MAX_SAFE_INTEGER);
const INT64_MIN = -(2n ** 63n);
const INT64_MAX = 2n ** 63n - 1n;

const INT = /^-?(0|[1-9][0-9]*)$/;
const DECIMAL = /^-?(0|[1-9][0-9]*)(\.[0-9]+)?$/;
const FLOAT = /^-?(0|[1-9][0-9]*)(\.[0-9]+([eE][+-]?[0-9]+)?|[eE][+-]?[0-9]+)$/;
const IDENTIFIER = /^[A-Za-z_][A-Za-z0-9_]*$/;
const CONTROL = /[\x00-\x1f\x7f]/;
const CLOSER = /^\][0-9]*$/;
const DATE = /^([0-9]{4})-([0-9]{2})-([0-9]{2})(?:T([0-9]{2}):([0-9]{2})(?::([0-9]{2})(?:\.[0-9]+)?)?(?:Z|[+-]([0-9]{2}):([0-9]{2}))?)?$/;

const SCALAR_NAMES = new Set(['any', 'int', 'float', 'decimal', 'string', 'bool', 'ISODATE']);

const isBlank = (c: string | undefined) => c === ' ' || c === '\t';

function quote(s: string): string {
  let out = '"';
  for (const c of s) {
    if (c === '"') out += '""';
    else if (c === '\\') out += '\\\\';
    else if (c === '\n') out += '\\n';
    else if (c === '\r') out += '\\r';
    else if (c === '\t') out += '\\t';
    else if (CONTROL.test(c)) out += '\\u00' + c.charCodeAt(0).toString(16).padStart(2, '0');
    else out += c;
  }
  return out + '"';
}

function keyText(key: string): string {
  return IDENTIFIER.test(key) ? key : quote(key);
}

function validDate(s: string): boolean {
  const m = DATE.exec(s);
  if (!m) return false;
  const y = +m[1], mo = +m[2], d = +m[3];
  if (mo < 1 || mo > 12 || d < 1) return false;
  const leap = (y % 4 === 0 && y % 100 !== 0) || y % 400 === 0;
  if (d > [31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][mo - 1]) return false;
  if (m[4] !== undefined && (+m[4] > 23 || +m[5] > 59)) return false;
  if (m[6] !== undefined && +m[6] > 60) return false;
  if (m[7] !== undefined && (+m[7] > 23 || +m[8] > 59)) return false;
  return true;
}

/** Exact comparison of two texts matching the decimal grammar: -1, 0 or 1. */
function compareDecimal(a: string, b: string): number {
  const split = (s: string): [boolean, string, string] => {
    let neg = s[0] === '-';
    if (neg) s = s.slice(1);
    const dot = s.indexOf('.');
    const whole = dot < 0 ? s : s.slice(0, dot);
    const frac = dot < 0 ? '' : s.slice(dot + 1).replace(/0+$/, '');
    if (whole === '0' && frac === '') neg = false;
    return [neg, whole, frac];
  };
  const [na, wa, fa] = split(a);
  const [nb, wb, fb] = split(b);
  if (na !== nb) return na ? -1 : 1;
  let c = 0;
  if (wa.length !== wb.length) c = wa.length < wb.length ? -1 : 1;
  else if (wa !== wb) c = wa < wb ? -1 : 1;
  else if (fa !== fb) c = fa < fb ? -1 : 1;
  return na ? -c : c;
}

// ---------------------------------------------------------------------------
// Reader
// ---------------------------------------------------------------------------

class Fail extends Error {} // internal; the reader adds the line number

function fail(message: string): never {
  throw new Fail(message);
}

interface Scalar {
  kind: 'scalar';
  name: string;
  nullable: boolean;
  min?: string;
  max?: string;
  members?: string[];
}
interface Field {
  name: string;
  type: Type;
}
interface Compound {
  kind: 'compound';
  fields: Field[];
  leaves: number;
}
type Type = Scalar | Compound;
type Obj = { [key: string]: LjonValue };

const ANY: Scalar = { kind: 'scalar', name: 'any', nullable: false };

/** Assigns an own data property; plain assignment would hit the `__proto__` setter. */
function put(obj: Obj, key: string, value: LjonValue): void {
  if (key === '__proto__') Object.defineProperty(obj, key, { value, writable: true, enumerable: true, configurable: true });
  else obj[key] = value;
}

/** Index just past the closing quote of the quoted value at pos, or -1. */
function quotedEnd(s: string, pos: number): number {
  for (let i = pos + 1; i < s.length; i++) {
    if (s[i] === '"') {
      if (s[i + 1] === '"') i++;
      else return i + 1;
    }
  }
  return -1;
}

/** tok starts with `"` and must end with the matching closing quote. */
function unquote(tok: string): string {
  let out = '';
  let i = 1;
  for (;;) {
    if (i >= tok.length) fail('unterminated quoted value');
    const c = tok[i];
    if (c === '"') {
      if (tok[i + 1] === '"') {
        out += '"';
        i += 2;
        continue;
      }
      if (i + 1 !== tok.length) fail('unexpected text after the closing quote');
      return out;
    }
    if (c === '\\') {
      const e = tok[i + 1];
      if (e === undefined) fail('unterminated quoted value');
      if (e === 'n') out += '\n';
      else if (e === 'r') out += '\r';
      else if (e === 't') out += '\t';
      else if (e === '\\') out += '\\';
      else if (e === 'u') {
        const hex = tok.slice(i + 2, i + 6);
        if (!/^[0-9a-fA-F]{4}$/.test(hex)) fail('\\u must be followed by four hexadecimal digits');
        const cp = parseInt(hex, 16);
        if (cp >= 0xd800 && cp <= 0xdfff) fail('\\u escape names a surrogate');
        out += String.fromCharCode(cp);
        i += 4;
      } else fail(`invalid escape '\\${e}' (use \\\\ for a backslash)`);
      i += 2;
      continue;
    }
    if (CONTROL.test(c)) fail('control character in quoted value (use an escape)');
    out += c;
    i++;
  }
}

/** A key (identifier or quoted value) at s[pos]: [key, end], or undefined if there is none. */
function readKey(s: string, pos: number): [string, number] | undefined {
  if (s[pos] === '"') {
    const end = quotedEnd(s, pos);
    if (end < 0) fail('unterminated quoted value');
    return [unquote(s.slice(pos, end)), end];
  }
  const m = /^[A-Za-z_][A-Za-z0-9_]*/.exec(s.slice(pos));
  return m ? [m[0], pos + m[0].length] : undefined;
}

/** Parses type declarations and keeps the alias registry. */
class TypeParser {
  aliases = new Map<string, Type>();
  p = 0; // position after the last parse
  defined = false; // the last parse defined an alias
  private s = '';

  /** body[pos] is just after `<`; parses up to and including the closing `>`. */
  parse(body: string, pos: number): Type {
    this.s = body;
    this.p = pos;
    this.defined = false;
    const t = this.expression(true);
    this.expect('>', 'to close the type declaration');
    return t;
  }

  private expect(c: string, where: string): void {
    if (this.s[this.p] !== c) fail(`expected '${c}' ${where}`);
    this.p++;
  }

  private ident(what: string): string {
    const m = /^[A-Za-z_][A-Za-z0-9_]*/.exec(this.s.slice(this.p));
    if (!m) fail(`expected ${what}`);
    this.p += m[0].length;
    return m[0];
  }

  private expression(top: boolean): Type {
    if (this.s[this.p] === '{') return this.compound();
    const name = this.ident('a type name');
    if (top && this.s[this.p] === ':') {
      this.p++;
      if (SCALAR_NAMES.has(name)) fail(`alias name '${name}' is a predefined type`);
      let t: Type;
      if (this.s[this.p] === '{') t = this.compound();
      else {
        const target = this.ident("a type after ':' in the alias definition");
        if (!SCALAR_NAMES.has(target)) fail(`alias '${name}' must name a predefined or compound type, not '${target}'`);
        t = this.scalar(target);
      }
      this.aliases.set(name, t);
      this.defined = true;
      return t;
    }
    if (SCALAR_NAMES.has(name)) return this.scalar(name);
    const t = this.aliases.get(name);
    if (!t) fail(`unknown type or undefined alias '${name}'`);
    return t;
  }

  private scalar(name: string): Scalar {
    const t: Scalar = { kind: 'scalar', name, nullable: false };
    if (this.s[this.p] === '(') {
      const close = this.s.indexOf(')', this.p);
      if (close < 0) fail("expected ')' to close the constraint");
      const inner = this.s.slice(this.p + 1, close);
      this.p = close + 1;
      if (name === 'string') {
        t.members = inner.split('|');
        for (const m of t.members) {
          if (m === '') fail('empty member in the list of allowed values');
          if (!/^[A-Za-z0-9_.-]+$/.test(m)) fail(`invalid character in allowed value '${m}'`);
        }
      } else if (name === 'int' || name === 'float' || name === 'decimal') {
        const dots = inner.indexOf('..');
        if (dots < 0) fail("expected a range 'min..max'");
        const min = inner.slice(0, dots), max = inner.slice(dots + 2);
        if (min === '' && max === '') fail('a range needs at least one bound');
        for (const b of [min, max]) {
          if (b === '') continue;
          let ok: boolean;
          if (name === 'int') ok = INT.test(b) && BigInt(b) >= INT64_MIN && BigInt(b) <= INT64_MAX;
          else if (name === 'decimal') ok = DECIMAL.test(b);
          else ok = (INT.test(b) || FLOAT.test(b)) && Number.isFinite(Number(b));
          if (!ok) fail(`'${b}' is not a valid ${name} bound`);
        }
        if (min !== '' && max !== '') {
          const ordered = name === 'int' ? BigInt(min) <= BigInt(max) : name === 'float' ? Number(min) <= Number(max) : compareDecimal(min, max) <= 0;
          if (!ordered) fail('range minimum is above its maximum');
        }
        if (min !== '') t.min = min;
        if (max !== '') t.max = max;
      } else fail(`type '${name}' takes no constraint`);
    }
    if (this.s[this.p] === '?') {
      if (name === 'any') fail("'any' is always nullable and takes no '?'");
      t.nullable = true;
      this.p++;
    }
    return name === 'any' ? ANY : t;
  }

  private compound(): Compound {
    const fields: Field[] = [];
    this.p++; // '{'
    for (;;) {
      const k = readKey(this.s, this.p);
      if (!k) fail('expected a field name in the compound type');
      const [name, end] = k;
      this.p = end;
      if (fields.some((f) => f.name === name)) fail(`duplicate field '${name}' in compound type`);
      let type: Type = ANY;
      if (this.s[this.p] === '<') {
        this.p++;
        type = this.expression(false);
        this.expect('>', 'after the field type');
      }
      fields.push({ name, type });
      if (this.s[this.p] === ',') {
        this.p++;
        continue;
      }
      this.expect('}', "or ',' in the compound type");
      return { kind: 'compound', fields, leaves: fields.reduce((n, f) => n + (f.type.kind === 'compound' ? f.type.leaves : 1), 0) };
    }
  }
}

function checkBare(tok: string): void {
  if (isBlank(tok[0]) || isBlank(tok[tok.length - 1])) fail('leading or trailing whitespace in an unquoted value (quote it to keep it)');
  if (CONTROL.test(tok)) fail('control character in an unquoted value');
}

/** An int within 64 bits: a number if it is a safe integer, else a bigint. */
function makeInt(tok: string): number | bigint {
  if (tok.length <= 15) return Number(tok) + 0; // + 0 turns -0 into 0
  const b = BigInt(tok);
  if (b < INT64_MIN || b > INT64_MAX) fail(`integer '${tok}' does not fit in 64 bits`);
  return b >= -MAX_SAFE && b <= MAX_SAFE ? Number(b) : b;
}

function makeFloat(tok: string): number {
  const v = Number(tok);
  if (!Number.isFinite(v)) fail(`float '${tok}' is out of range`);
  return v;
}

/** Typed by its text (spec 5.3). */
function inferred(tok: string): LjonValue {
  if (tok[0] === '"') return unquote(tok);
  checkBare(tok);
  if (tok === '~') return null;
  if (tok === 'true') return true;
  if (tok === 'false') return false;
  if (INT.test(tok)) return makeInt(tok);
  if (FLOAT.test(tok)) return makeFloat(tok);
  return tok;
}

function checkConstraints(t: Scalar, v: number | bigint | string): void {
  if (t.members) {
    if (!t.members.includes(v as string)) fail(`'${String(v)}' is not one of the allowed values`);
    return;
  }
  if (t.min === undefined && t.max === undefined) return;
  let below: boolean, above: boolean;
  if (t.name === 'int') {
    below = t.min !== undefined && BigInt(v as number | bigint) < BigInt(t.min);
    above = t.max !== undefined && BigInt(v as number | bigint) > BigInt(t.max);
  } else if (t.name === 'float') {
    below = t.min !== undefined && (v as number) < Number(t.min);
    above = t.max !== undefined && (v as number) > Number(t.max);
  } else {
    below = t.min !== undefined && compareDecimal(v as string, t.min) < 0;
    above = t.max !== undefined && compareDecimal(v as string, t.max) > 0;
  }
  if (below) fail(`value is below the minimum ${t.min}`);
  if (above) fail(`value is above the maximum ${t.max}`);
}

/** Typed by the declared scalar type (spec 5.4). */
function typed(tok: string, t: Scalar): LjonValue {
  if (t.name === 'any') return inferred(tok);
  const quoted = tok[0] === '"';
  if (!quoted && tok === '~') {
    if (!t.nullable) fail(`null where <${t.name}> is expected (the type is not nullable)`);
    return null;
  }
  let v: number | bigint | string | boolean;
  if (t.name === 'string' || t.name === 'ISODATE') {
    if (quoted) v = unquote(tok);
    else {
      checkBare(tok);
      v = tok;
    }
    if (t.name === 'ISODATE' && !validDate(v)) fail(`'${v}' is not a valid ISODATE`);
  } else {
    if (quoted) fail(`quoted value where <${t.name}> is expected`);
    checkBare(tok);
    if (t.name === 'int') {
      if (!INT.test(tok)) fail(`'${tok}' is not a valid int`);
      v = makeInt(tok);
    } else if (t.name === 'float') {
      if (!INT.test(tok) && !FLOAT.test(tok)) fail(`'${tok}' is not a valid float`);
      v = makeFloat(tok);
    } else if (t.name === 'decimal') {
      if (!DECIMAL.test(tok)) fail(`'${tok}' is not a valid decimal`);
      v = tok;
    } else {
      if (tok !== 'true' && tok !== 'false') fail(`'${tok}' is not a valid bool`);
      return tok === 'true';
    }
  }
  checkConstraints(t, v as number | bigint | string);
  return v;
}

/** Splits a row into raw cells; a quoted cell may hold commas. */
function splitRow(body: string): string[] {
  const cells: string[] = [];
  let pos = 0;
  for (;;) {
    let end: number;
    if (body[pos] === '"') {
      end = quotedEnd(body, pos);
      if (end < 0) fail('unterminated quoted value');
      if (end < body.length && body[end] !== ',') fail("expected ',' after the quoted value");
    } else {
      end = body.indexOf(',', pos);
      if (end < 0) end = body.length;
    }
    cells.push(body.slice(pos, end));
    if (end === body.length) return cells;
    pos = end + 1;
  }
}

function rowObject(t: Compound, cells: string[], next: { k: number }): Obj {
  const obj: Obj = {};
  for (const f of t.fields) {
    if (f.type.kind === 'compound') put(obj, f.name, rowObject(f.type, cells, next));
    else {
      const cell = cells[next.k++];
      if (cell === '') fail('empty cell (write ~ for null or "" for an empty string)');
      put(obj, f.name, typed(cell, f.type));
    }
  }
  return obj;
}

interface Frame {
  container: Obj | LjonValue[];
  type: Type | undefined; // arrays only
  count: number; // arrays: elements seen
  line: number; // line that opened it
}

const ROOT_UNKNOWN = 0, ROOT_OBJECT = 1, ROOT_ARRAY = 2, ROOT_DONE = 3;

/** Line-driven reader with an explicit stack: nesting never recurses. */
class Reader {
  private stack: Frame[];
  private types = new TypeParser();
  private root = ROOT_UNKNOWN;
  private lineNo = 0;
  private rootValue: LjonValue | undefined;
  private rootObject: Obj = {};

  constructor() {
    this.stack = [{ container: this.rootObject, type: undefined, count: 0, line: 0 }];
  }

  line(text: string): void {
    this.lineNo++;
    try {
      this.process(text);
    } catch (e) {
      if (e instanceof Fail) throw new LjonError(e.message, this.lineNo);
      throw e;
    }
  }

  finish(): LjonValue {
    if (this.stack.length > 1) {
      const f = this.stack[this.stack.length - 1];
      throw new LjonError(`unclosed ${Array.isArray(f.container) ? "array (missing ']')" : "object (missing ';')"}`, f.line);
    }
    return this.rootValue !== undefined ? this.rootValue : this.rootObject;
  }

  private process(text: string): void {
    if (this.lineNo === 1 && text.charCodeAt(0) === 0xfeff) fail('a byte order mark is not allowed');
    if (text.endsWith('\r')) text = text.slice(0, -1);
    if (!text.isWellFormed()) fail('invalid UTF-8 (unpaired surrogate)');
    let i = 0;
    while (isBlank(text[i])) i++;
    const body = text.slice(i);
    if (body === '' || body[0] === '#') return;
    if (isBlank(body[body.length - 1])) fail('trailing whitespace');
    if (this.root === ROOT_DONE) fail('content after the end of the root value');
    if (this.root === ROOT_UNKNOWN && !this.decideRoot(body)) return;
    const top = this.stack[this.stack.length - 1];
    if (Array.isArray(top.container)) this.arrayLine(body, top);
    else this.objectLine(body);
  }

  private push(container: Obj | LjonValue[], type?: Type): void {
    if (this.stack.length > MAX_DEPTH) fail(`nesting deeper than ${MAX_DEPTH} levels`);
    this.stack.push({ container, type, count: 0, line: this.lineNo });
  }

  private pop(): void {
    this.stack.pop();
    if (this.stack.length === 1 && this.root === ROOT_ARRAY) this.root = ROOT_DONE;
  }

  /** Adds a value to the open block: under `key` in an object, appended in an array. */
  private add(key: string | undefined, v: LjonValue): void {
    const top = this.stack[this.stack.length - 1];
    if (Array.isArray(top.container)) top.container.push(v);
    else if (key !== undefined) put(top.container, key, v);
    else this.rootValue = v; // keyless array at the root
  }

  /** Decides the root form from the first content line. False when the line was consumed here. */
  private decideRoot(body: string): boolean {
    if (body[0] === '<') {
      if (body.endsWith('>')) return true; // a type definition; the root is still open
      this.root = ROOT_ARRAY;
      this.openArray(body, 1, undefined);
      return false;
    }
    let key: [string, number] | undefined;
    try {
      key = readKey(body, 0);
    } catch (e) {
      if (!(e instanceof Fail)) throw e; // not a key; reported when read as a value
    }
    if (key && (body[key[1]] === ':' || body[key[1]] === '<')) {
      this.root = ROOT_OBJECT;
      return true;
    }
    if (body[0] === ';' || body[0] === ']' || (body[0] !== '"' && /[:<]/.test(body))) {
      this.root = ROOT_OBJECT; // not a root scalar: reported as a malformed statement
      return true;
    }
    this.rootValue = inferred(body);
    this.root = ROOT_DONE;
    return false;
  }

  /** body[pos] is just after `<` of an array opener; key is undefined when keyless. */
  private openArray(body: string, pos: number, key: string | undefined): void {
    const type = this.types.parse(body, pos);
    if (body.slice(this.types.p) !== ':[') {
      fail(key !== undefined ? `expected ':[' after the type declaration of '${key}' (only arrays have a type declaration)` : "expected ':[' after the type declaration");
    }
    const arr: LjonValue[] = [];
    this.add(key, arr);
    this.push(arr, type);
  }

  private objectLine(body: string): void {
    if (body === ';') {
      if (this.stack.length === 1) fail("';' without an open object");
      this.pop();
      return;
    }
    if (CLOSER.test(body)) fail("']' without an open array");
    if (body[0] === '<') {
      if (!body.endsWith('>')) fail('an array needs a key here');
      this.types.parse(body, 1);
      if (this.types.p !== body.length) fail('unexpected text after the type definition');
      if (!this.types.defined) fail("expected a type definition '<Alias:Type>'");
      return;
    }
    const k = readKey(body, 0);
    if (!k) fail('expected a key');
    const [key, pos] = k;
    if (pos === body.length) fail(`expected ':' after key '${key}'`);
    if (body[pos] === ':') {
      const rest = body.slice(pos + 1);
      if (rest === '') {
        const obj: Obj = {};
        this.add(key, obj);
        this.push(obj);
      } else if (rest === '[') fail(`array '${key}' requires a type declaration, e.g. ${keyText(key)}<any>:[`);
      else this.add(key, inferred(rest));
    } else if (body[pos] === '<') this.openArray(body, pos + 1, key);
    else fail(`expected ':' after key '${key}'`);
  }

  private arrayLine(body: string, frame: Frame): void {
    const type = frame.type as Type;
    if (CLOSER.test(body)) {
      if (body.length > 1) {
        if (body[1] === '0' && body.length > 2) fail('closer count has a leading zero');
        if (body.slice(1) !== String(frame.count)) fail(`array has ${frame.count} element(s), its closer says ${body.slice(1)}`);
      }
      this.pop();
      return;
    }
    frame.count++;
    const list = frame.container as LjonValue[];
    if (type.kind === 'compound') {
      const cells = splitRow(body);
      if (cells.length !== type.leaves) fail(`row has ${cells.length} cell(s), expected ${type.leaves}`);
      list.push(rowObject(type, cells, { k: 0 }));
    } else if (type.name === 'any' && body === ':') {
      const obj: Obj = {};
      list.push(obj);
      this.push(obj);
    } else if (type.name === 'any' && body[0] === '<') this.openArray(body, 1, undefined);
    else list.push(typed(body, type));
  }
}

/**
 * Parses an LJON document into plain JS data. Throws LjonError (with `line`) on malformed input.
 * Ints are numbers within the safe-integer range and bigints beyond it; decimal and ISODATE values are strings.
 * Duplicate keys keep the last value at the first position.
 */
export function parse(text: string): LjonValue {
  if (typeof text !== 'string') throw new TypeError('parse() takes a string');
  const reader = new Reader();
  let pos = 0;
  while (pos < text.length) {
    let nl = text.indexOf('\n', pos);
    if (nl < 0) nl = text.length;
    reader.line(text.slice(pos, nl));
    pos = nl + 1;
  }
  return reader.finish();
}

// ---------------------------------------------------------------------------
// Writer: the canonical encoding of spec section 10
// ---------------------------------------------------------------------------

type Kind = 'null' | 'bool' | 'int' | 'float' | 'string' | 'array' | 'object';
type WScalar = { k: 's'; name: string; nullable: boolean };
type WType = WScalar | { k: 'c'; fields: { name: string; type: WType }[] };
type Pos = 'entry' | 'element' | 'cell' | 'root';

const WANY: WScalar = { k: 's', name: 'any', nullable: false };
const MAX_WRITE_DEPTH = 1024;

function bad(message: string): never {
  throw new LjonError(message);
}

/** An integer-valued number in int64 range is an int; JS cannot tell 1.0 from 1. */
function kindOf(v: unknown): Kind {
  switch (typeof v) {
    case 'string':
      return 'string';
    case 'boolean':
      return 'bool';
    case 'bigint':
      if (v < INT64_MIN || v > INT64_MAX) bad(`bigint ${v} does not fit in 64 bits`);
      return 'int';
    case 'number':
      if (!Number.isFinite(v)) bad(`cannot encode ${v}`);
      return Number.isInteger(v) && v >= -(2 ** 63) && v < 2 ** 63 ? 'int' : 'float';
    case 'object': {
      if (v === null) return 'null';
      if (Array.isArray(v)) return 'array';
      const proto = Object.getPrototypeOf(v);
      if (proto === Object.prototype || proto === null) return 'object';
      return bad('cannot encode a non-plain object');
    }
    default:
      return bad(`cannot encode a value of type ${typeof v}`);
  }
}

const isScalarKind = (k: Kind) => k !== 'array' && k !== 'object';

function intText(v: number | bigint): string {
  return typeof v === 'number' && Math.abs(v) <= Number.MAX_SAFE_INTEGER ? String(v) : BigInt(v).toString();
}

/** ECMAScript Number::toString is the spec's float text; keepFloat adds `.0` to plain integers. */
function floatText(v: number, keepFloat: boolean): string {
  const s = String(v);
  return keepFloat && /^-?[0-9]+$/.test(s) ? s + '.0' : s;
}

function stringText(s: string, pos: Pos, inferredTyping: boolean, anyArray: boolean): string {
  if (!s.isWellFormed()) bad('string is not valid Unicode (unpaired surrogate)');
  let q = s === '' || isBlank(s[0]) || isBlank(s[s.length - 1]) || s[0] === '"' || CONTROL.test(s);
  if (!q) {
    q = inferredTyping ? s === '~' || s === 'true' || s === 'false' || INT.test(s) || FLOAT.test(s) : s === '~';
  }
  if (!q) {
    const c = s[0];
    if (pos === 'entry') q = s === '[';
    else if (pos === 'element') q = c === '#' || c === ']' || (anyArray && (s === ':' || c === '<'));
    else if (pos === 'cell') q = c === '#' || c === ']' || s.includes(',');
    else q = c === '#' || c === ';' || c === ']' || c === '\ufeff' || s.includes(':') || s.includes('<'); // U+FEFF: a leading BOM is an error
  }
  return q ? quote(s) : s;
}

function inferredText(v: unknown, pos: Pos, anyArray: boolean): string {
  switch (kindOf(v)) {
    case 'null':
      return '~';
    case 'bool':
      return v ? 'true' : 'false';
    case 'int':
      return intText(v as number | bigint);
    case 'float':
      return floatText(v as number, true);
    default:
      return stringText(v as string, pos, true, anyArray);
  }
}

function typedText(v: unknown, t: WScalar, pos: Pos): string {
  if (t.name === 'any') return inferredText(v, pos, true);
  const k = kindOf(v);
  if (k === 'null') return '~'; // inference only gives `?` when a null is present
  if (t.name === 'string') return stringText(v as string, pos, false, false);
  if (t.name === 'bool') return v ? 'true' : 'false';
  if (k === 'int') return intText(v as number | bigint);
  return floatText(v as number, false);
}

function typeText(t: WType): string {
  if (t.k === 's') return t.name + (t.nullable ? '?' : '');
  const fields = t.fields.map((f) => keyText(f.name) + (f.type.k === 's' && f.type.name === 'any' ? '' : `<${typeText(f.type)}>`));
  return `{${fields.join(',')}}`;
}

/** Rule 2: the type of an array or column of scalars (and nulls). */
function scalarTypeOf(values: unknown[], typedMode: boolean): WScalar {
  let kind = '';
  let nullable = false;
  for (const v of values) {
    const k = kindOf(v);
    if (k === 'null') nullable = true;
    else if (kind === '' || kind === k) kind = k;
    else if ((kind === 'int' && k === 'float') || (kind === 'float' && k === 'int')) kind = 'float';
    else return WANY; // mixed kinds
  }
  return !typedMode || kind === '' ? WANY : { k: 's', name: kind, nullable };
}

/** Rule 3: the compound type shared by all objects, or undefined. */
function uniformType(objects: Record<string, unknown>[], typedMode: boolean): WType | undefined {
  const names = Object.keys(objects[0]);
  if (names.length === 0) return undefined;
  for (const o of objects) {
    if (Object.keys(o).length !== names.length) return undefined;
  }
  const fields: { name: string; type: WType }[] = [];
  for (const name of names) {
    const column: unknown[] = [];
    let scalars = true, objs = true;
    for (const o of objects) {
      if (!Object.hasOwn(o, name)) return undefined;
      const v = o[name];
      column.push(v);
      const k = kindOf(v);
      if (k === 'object') scalars = false;
      else if (isScalarKind(k)) objs = false;
      else return undefined; // an array
    }
    let type: WType | undefined;
    if (scalars) type = scalarTypeOf(column, typedMode);
    else if (objs) type = uniformType(column as Record<string, unknown>[], typedMode);
    if (!type) return undefined;
    fields.push({ name, type });
  }
  return { k: 'c', fields };
}

/** The canonical type of an array (rules 1 to 4). */
function inferType(arr: unknown[], typedMode: boolean): WType {
  if (arr.length === 0) return WANY;
  const kinds = arr.map(kindOf);
  if (kinds.every(isScalarKind)) return scalarTypeOf(arr, typedMode);
  if (kinds.every((k) => k === 'object')) return uniformType(arr as Record<string, unknown>[], typedMode) ?? WANY;
  return WANY;
}

class Writer {
  private lines: string[] = [];
  private typedMode: boolean;
  private counts: boolean;
  private indent: number;

  constructor(options: StringifyOptions) {
    this.typedMode = options.typed ?? true;
    this.counts = options.counts ?? false;
    this.indent = options.indent ?? 2;
    if (!Number.isInteger(this.indent) || this.indent < 0) bad('indent must be a non-negative integer');
  }

  text(): string {
    return this.lines.length ? this.lines.join('\n') + '\n' : '';
  }

  private emit(depth: number, s: string): void {
    if (depth > MAX_WRITE_DEPTH) bad('nesting too deep (cyclic data?)');
    this.lines.push(' '.repeat(depth * this.indent) + s);
  }

  root(v: unknown): void {
    const k = kindOf(v);
    if (k === 'object') this.fields(v as Record<string, unknown>, 0);
    else if (k === 'array') this.array(undefined, v as unknown[], 0);
    else this.emit(0, inferredText(v, 'root', false));
  }

  private fields(obj: Record<string, unknown>, depth: number): void {
    for (const key of Object.keys(obj)) {
      if (!key.isWellFormed()) bad('key is not valid Unicode (unpaired surrogate)');
      const v = obj[key];
      const k = kindOf(v);
      if (k === 'object') {
        this.emit(depth, keyText(key) + ':');
        this.fields(v as Record<string, unknown>, depth + 1);
        this.emit(depth, ';');
      } else if (k === 'array') this.array(key, v as unknown[], depth);
      else this.emit(depth, keyText(key) + ':' + inferredText(v, 'entry', false));
    }
  }

  private array(key: string | undefined, arr: unknown[], depth: number): void {
    if (key !== undefined && !key.isWellFormed()) bad('key is not valid Unicode (unpaired surrogate)');
    const type = inferType(arr, this.typedMode);
    this.emit(depth, (key === undefined ? '' : keyText(key)) + `<${typeText(type)}>:[`);
    for (const v of arr) {
      if (type.k === 'c') this.emit(depth + 1, this.row(type, v as Record<string, unknown>).join(','));
      else if (type.name !== 'any') this.emit(depth + 1, typedText(v, type, 'element'));
      else {
        const k = kindOf(v);
        if (k === 'object') {
          this.emit(depth + 1, ':');
          this.fields(v as Record<string, unknown>, depth + 2);
          this.emit(depth + 1, ';');
        } else if (k === 'array') this.array(undefined, v as unknown[], depth + 1);
        else this.emit(depth + 1, inferredText(v, 'element', true));
      }
    }
    this.emit(depth, this.counts ? `]${arr.length}` : ']');
  }

  private row(type: WType & { k: 'c' }, obj: Record<string, unknown>): string[] {
    const cells: string[] = [];
    for (const f of type.fields) {
      const v = obj[f.name];
      if (f.type.k === 'c') cells.push(...this.row(f.type, v as Record<string, unknown>));
      else cells.push(typedText(v, f.type, 'cell'));
    }
    return cells;
  }
}

/**
 * Canonical JSON to LJON encoding (spec section 10). Accepts null, booleans, numbers, bigints (64-bit),
 * strings, arrays and plain objects. An integer-valued number in int64 range is an int, any other number a float.
 */
export function stringify(value: unknown, options: StringifyOptions = {}): string {
  const w = new Writer(options);
  w.root(value);
  return w.text();
}
