// Runs the language-neutral fixtures in ../tests/fixtures plus a few extra checks.
// Usage: node test_fixtures.ts   (exit code 1 on any failure)
import { readFileSync } from 'node:fs';
import { parse, stringify, LjonError } from './ljon.ts';

const fixture = (name: string) => JSON.parse(readFileSync(new URL(`../tests/fixtures/${name}`, import.meta.url), 'utf8'));

/** Deep equality: numbers by value (bigint converted), objects with key order. */
function same(a: unknown, b: unknown): boolean {
  const num = (x: unknown) => typeof x === 'number' || typeof x === 'bigint';
  if (num(a) || num(b)) return num(a) && num(b) && Number(a) === Number(b);
  if (a === null || b === null || typeof a !== 'object' || typeof b !== 'object') return a === b;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  if (Array.isArray(a)) {
    const bb = b as unknown[];
    return a.length === bb.length && a.every((x, i) => same(x, bb[i]));
  }
  const ka = Object.keys(a), kb = Object.keys(b);
  return ka.length === kb.length && ka.every((k, i) => k === kb[i] && same((a as any)[k], (b as any)[k]));
}

const failures: string[] = [];
let total = 0;
function check(label: string, ok: boolean, detail = ''): void {
  total++;
  if (!ok) failures.push(`${label}${detail ? ': ' + detail : ''}`);
}
const show = (v: unknown) => JSON.stringify(v, (_k, x) => (typeof x === 'bigint' ? `${x}n` : x));

// ---- fixtures ----
const decode = fixture('decode.json').tests;
decode.forEach((t: any, i: number) => {
  const label = `decode[${i}] ${t.name}`;
  let result: unknown, error: unknown;
  try {
    result = parse(t.input);
  } catch (e) {
    error = e;
  }
  if (t.error) {
    if (!(error instanceof LjonError)) check(label, false, error ? `wrong error type: ${error}` : 'accepted');
    else if (t.line !== undefined && error.line !== t.line) check(label, false, `line ${error.line}, expected ${t.line}: ${error.message}`);
    else check(label, true);
  } else if (error) check(label, false, String(error));
  else check(label, same(result, t.expected), `got ${show(result)}`);
});

const encode = fixture('encode.json').tests;
encode.forEach((t: any, i: number) => {
  const label = `encode[${i}] ${t.name}`;
  const opts = { typed: !t.options?.untyped, counts: !!t.options?.counts };
  let text: string;
  try {
    text = stringify(t.input, opts);
  } catch (e) {
    check(label, false, String(e));
    return;
  }
  if (text !== t.expected) return check(label, false, `got ${JSON.stringify(text)}`);
  if (t.lossy) return check(label, true);
  try {
    check(label, same(parse(t.expected), t.input), `reads back as ${show(parse(t.expected))}`);
  } catch (e) {
    check(label, false, `expected text does not parse: ${e}`);
  }
});

// ---- extra checks ----
const throws = (f: () => unknown) => {
  try {
    f();
    return false;
  } catch (e) {
    return e instanceof LjonError;
  }
};
const lineOf = (text: string) => {
  try {
    parse(text);
  } catch (e) {
    return e instanceof LjonError ? e.line : -1;
  }
  return undefined;
};

check('encode rejects NaN', throws(() => stringify({ a: NaN })));
check('encode rejects Infinity', throws(() => stringify([1, Infinity])));
check('encode rejects -Infinity', throws(() => stringify(-Infinity)));
check('encode rejects bigint above 64 bits', throws(() => stringify(2n ** 63n)));
check('encode rejects bigint below 64 bits', throws(() => stringify(-(2n ** 63n) - 1n)));
check('encode rejects undefined', throws(() => stringify({ a: undefined })));
check('encode rejects function', throws(() => stringify({ a: () => 1 })));
check('encode rejects symbol', throws(() => stringify([Symbol('x')])));
check('encode rejects Date', throws(() => stringify({ a: new Date(0) })));
check('encode rejects lone surrogate', throws(() => stringify('a\ud800')));
check('encode bigint max', stringify({ a: 2n ** 63n - 1n }) === 'a:9223372036854775807\n');
check('encode bigint min', stringify([-(2n ** 63n)]) === '<int>:[\n  -9223372036854775808\n]\n');
check('encode bigint in float column', stringify([2n ** 62n, 1.5]) === '<float>:[\n  4611686018427387904\n  1.5\n]\n');
check('encode large integer-valued number is exact', stringify({ a: 2 ** 60 }) === 'a:1152921504606846976\n');
check('encode integer-valued number beyond int64 is a float', stringify({ a: 1e20 }) === 'a:100000000000000000000.0\n');
check("encode root string with a leading U+FEFF is quoted", stringify("\ufeffx") === "\"\ufeffx\"\n");
check('encode negative zero', stringify({ a: -0 }) === 'a:0\n');
check('encode indent option', stringify({ a: { b: 1 } }, { indent: 4 }) === 'a:\n    b:1\n;\n');
check('parse safe int is a number', parse('a:9007199254740991').a === 9007199254740991);
check('parse int beyond safe range is a bigint', parse('a:9007199254740992').a === 9007199254740992n);
check('parse int64 min is a bigint', parse('-9223372036854775808') === -(2n ** 63n));
check('parse -0 int is 0', Object.is(parse('-0'), 0));
check('parse rejects int beyond 64 bits', throws(() => parse('-9223372036854775809')));
check('parse rejects lone surrogate', lineOf('a:1\nb:\ud800\n') === 2);
check('parse rejects NUL in a bare value', lineOf('a:x\0y') === 1);
check('parse rejects 0x7f in a bare value', lineOf('a:x\x7fy') === 1);
check('parse rejects a bare CR in the middle', lineOf('a:x\ry\n') === 1);
check('parse accepts a root array with trailing comments', same(parse('<int>:[\n1\n]\n# end\n\n'), [1]));
check('parse closer count with an alias', same(parse('<P:int>\nv<P>:[\n1\n]1\n'), { v: [1] }));
check('parse unclosed array reports opening line', lineOf('a:1\nv<int>:[\n1\n') === 2);
check('parse enum on a nullable column', same(parse('c<string(a|b)?>:[\na\n~\n]\n'), { c: ['a', null] }));
check('parse decimal range with sign and zeros', throws(() => parse('d<decimal(-1.5..-1)>:[\n-0.99\n]\n')));
check('parse float range accepts int text', same(parse('f<float(0..1)>:[\n1\n]\n'), { f: [1] }));

const nest = (n: number) => 'o:\n'.repeat(n) + ';\n'.repeat(n);
check('nesting depth 128 is accepted', !throws(() => parse(nest(128))));
check('nesting depth 129 is rejected', throws(() => parse(nest(129))));
check('nesting of arrays counts too', throws(() => parse('<any>:[\n' + '<any>:[\n'.repeat(128) + ']\n'.repeat(129))));

// __proto__ must be an ordinary own key
{
  const o = parse('"__proto__":1\nx:2\n"__proto__":3\n') as any;
  check('__proto__ key kept in order, last value wins', same(o, JSON.parse('{"__proto__":3,"x":2}')) && Object.keys(o).join() === '__proto__,x');
  check('__proto__ does not change the prototype', Object.getPrototypeOf(o) === Object.prototype && o.polluted === undefined && o.x === 2);
  const row = parse('v<{"__proto__",b}>:[\n{"a":1},2\n]\n') as any;
  check('__proto__ as a field name', Object.keys(row.v[0]).join() === '__proto__,b' && Object.getPrototypeOf(row.v[0]) === Object.prototype);
  const j = JSON.parse('{"__proto__":{"a":1},"k":[{"__proto__":1},{"__proto__":2}]}');
  const text = stringify(j);
  check('__proto__ encodes and round-trips', same(parse(text), j) && ({} as any).a === undefined, JSON.stringify(text));
}

// seeded randomised round-trip (no integer-like keys: plain objects would reorder them)
function mulberry32(seed: number) {
  return () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const rnd = mulberry32(20240607);
const pick = <T>(xs: T[]): T => xs[Math.floor(rnd() * xs.length)];
const STRINGS = ['', ' ', 'a', 'hello world', ' x', 'x ', 'a,b', '"q"', 'a"b', '\\', 'a\\b', '#c', ']', ']3', ':', 'k:v', '<', '<b>', '[', '~', 'true', 'false', '12', '-1', '01', '1.5', '1e3', '+5', '.5',
  'tab\there', 'l1\nl2', 'cr\r', '\u0001', '\u007f', 'é', '😀', ';', 'x;y', '\ufeff', '-', '\u2028', '99999999999999999999'];
const KEYS = ['a', 'b', 'c', 'my key', '', 'a:b', '1st', 'é', 'x,y', '"', '__proto__', 'k_1'];
function scalar(): unknown {
  switch (Math.floor(rnd() * 8)) {
    case 0: return null;
    case 1: return rnd() < 0.5;
    case 2: return Math.floor((rnd() - 0.5) * 2000);
    case 3: return (rnd() - 0.5) * 1000;
    case 4: return pick([0, -0, 1e21, 1e20, 5e-324, 1.7976931348623157e308, 2 ** 53, 2 ** 62, -(2 ** 63), 2 ** 63, 1e-7, 123456789.125, 0.1 + 0.2]);
    case 5: return BigInt(Math.floor((rnd() - 0.5) * 2 ** 40)) * 1000n;
    default: return pick(STRINGS);
  }
}
function keysFor(): string[] {
  return KEYS.filter(() => rnd() < 0.5); // pool order: equal key sets always share an order
}
function randObject(depth: number): Record<string, unknown> {
  const o: Record<string, unknown> = {};
  for (const k of keysFor()) Object.defineProperty(o, k, { value: randValue(depth - 1), writable: true, enumerable: true, configurable: true });
  return o;
}
function uniformRows(depth: number): unknown[] {
  const keys = keysFor();
  const n = Math.floor(rnd() * 4);
  const mode = keys.map(() => pick(['scalar', 'int', 'string', 'nullstr', 'null', 'group']));
  return Array.from({ length: n }, () => {
    const o: Record<string, unknown> = {};
    keys.forEach((k, i) => {
      const m = mode[i];
      const v = m === 'int' ? Math.floor(rnd() * 100) : m === 'string' ? pick(STRINGS) : m === 'nullstr' ? (rnd() < 0.3 ? null : pick(STRINGS))
        : m === 'null' ? null : m === 'group' ? { x: pick(STRINGS), y: rnd() < 0.5 ? 1 : 2.5 } : scalar();
      Object.defineProperty(o, k, { value: v, writable: true, enumerable: true, configurable: true });
    });
    return o;
  });
}
function randArray(depth: number): unknown[] {
  const r = rnd();
  if (r < 0.3) return uniformRows(depth);
  if (r < 0.5) return Array.from({ length: Math.floor(rnd() * 5) }, () => (rnd() < 0.2 ? null : pick([Math.floor(rnd() * 50), 0.5, true, 'x'])));
  return Array.from({ length: Math.floor(rnd() * 5) }, () => randValue(depth - 1));
}
function randValue(depth: number): unknown {
  const r = rnd();
  if (depth <= 0 || r < 0.4) return scalar();
  return r < 0.7 ? randArray(depth) : randObject(depth);
}
let roundTrips = 0;
for (let i = 0; i < 3000; i++) {
  const v = rnd() < 0.5 ? randObject(4) : randValue(4);
  for (const opts of [{}, { typed: false }, { counts: true }, { indent: 0 }]) {
    let text = '';
    try {
      text = stringify(v, opts);
      check(`round trip #${i} ${JSON.stringify(opts)}`, same(parse(text), v), `${show(v)} -> ${JSON.stringify(text)}`);
    } catch (e) {
      check(`round trip #${i} ${JSON.stringify(opts)}`, false, `${e} for ${show(v)} -> ${JSON.stringify(text)}`);
    }
    roundTrips++;
  }
}

const fixtureCount = decode.length + encode.length;
const extra = total - fixtureCount - roundTrips;
if (failures.length) {
  for (const f of failures.slice(0, 30)) console.log('FAIL ' + f);
  if (failures.length > 30) console.log(`... and ${failures.length - 30} more`);
}
console.log(`${failures.length ? 'FAILED' : 'ok'}: ${fixtureCount - failures.filter((f) => /^(decode|encode)\[/.test(f)).length}/${fixtureCount} fixtures (${decode.length} decode, ${encode.length} encode), ${extra} extra checks, ${roundTrips} round trips, ${failures.length} failures`);
process.exitCode = failures.length ? 1 : 0;
