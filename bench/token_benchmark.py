#!/usr/bin/env python3
"""Token counts of the same data as JSON, TOON and LJON.

    python3 bench/token_benchmark.py [--toon-encoder PATH] [--markdown]

The data sets are generated here from a fixed seed. LJON text comes from
python/ljon.py (the canonical encoding, specification section 10). TOON text
comes from the program given with --toon-encoder (JSON on stdin, TOON on
stdout; see bench/json_to_toon.cpp); without it the TOON columns are left out.
Tokens are counted with tiktoken, which must be installed.

This measures size in tokens only. It says nothing about how well a model
reads or writes any of the formats.
"""

import argparse
import json
import os
import random
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "python"))
import ljon  # noqa: E402

ENCODINGS = ("o200k_base", "cl100k_base")

FIRST = ["Ada", "Bob", "Chen", "Dana", "Emeka", "Fatima", "Goran", "Hana", "Ivo", "Jun", "Kira", "Luis"]
LAST = ["Smith", "Jensen", "Okafor", "Tanaka", "Novak", "Garcia", "Haddad", "Larsen", "Mills", "Petrov"]
DEPTS = ["Engineering", "Sales", "Support", "Finance", "Operations"]
CITIES = [("Copenhagen", "DK"), ("London", "UK"), ("Lagos", "NG"), ("Osaka", "JP"), ("Lima", "PE")]
WORDS = ["cache", "timeout", "retry", "user", "payment", "queue", "disk", "token", "request", "worker"]


def employees(rng, n=100):
    """Uniform flat rows: the best case for tabular formats."""
    return {"employees": [{
        "id": i + 1,
        "name": rng.choice(FIRST) + " " + rng.choice(LAST),
        "email": "user%d@example.com" % (i + 1),
        "department": rng.choice(DEPTS),
        "salary": rng.randrange(40000, 140000, 500),
        "remote": rng.random() < 0.4,
        "manager": None if rng.random() < 0.1 else rng.randrange(1, 20),
    } for i in range(n)]}


def orders(rng, n=50):
    """Uniform rows holding a nested object and a nested array of rows."""
    out = []
    for i in range(n):
        city, country = rng.choice(CITIES)
        out.append({
            "id": 1000 + i,
            "customer": {"name": rng.choice(FIRST) + " " + rng.choice(LAST), "city": city, "country": country},
            "items": [{"sku": "SKU-%04d" % rng.randrange(10000), "qty": rng.randrange(1, 5),
                       "price": round(rng.uniform(2, 300), 2) + 0.005} for _ in range(rng.randrange(1, 4))],
            "status": rng.choice(["new", "paid", "shipped"]),
        })
    return {"orders": out}


def addresses(rng, n=60):
    """Uniform rows whose nested objects flatten into the row."""
    out = []
    for i in range(n):
        city, country = rng.choice(CITIES)
        out.append({
            "id": i + 1,
            "name": rng.choice(FIRST) + " " + rng.choice(LAST),
            "address": {"street": "%d Main Street" % rng.randrange(1, 200), "city": city,
                        "geo": {"country": country, "lat": round(rng.uniform(-60, 60), 4) + 0.00005,
                                "lon": round(rng.uniform(-170, 170), 4) + 0.00005}},
        })
    return {"people": out}


def config(rng):
    """Deeply nested configuration: no tables at all."""
    def service(name):
        return {
            "image": "registry.example.com/%s:%d.%d.%d" % (name, rng.randrange(1, 5), rng.randrange(20), rng.randrange(20)),
            "replicas": rng.randrange(1, 6),
            "ports": [rng.randrange(1000, 9000) for _ in range(rng.randrange(1, 3))],
            "env": {"LOG_LEVEL": rng.choice(["debug", "info", "warn"]), "REGION": rng.choice(["eu", "us"]),
                    "FEATURE_FLAGS": ",".join(rng.sample(WORDS, 3))},
            "resources": {"limits": {"cpu": "500m", "memory": "%dMi" % rng.randrange(128, 2048)},
                          "requests": {"cpu": "100m", "memory": "64Mi"}},
            "healthcheck": {"path": "/health", "interval": 30, "timeout": 2.5, "enabled": True},
        }
    return {"version": 3, "name": "example-stack",
            "services": {name: service(name) for name in ["api", "worker", "gateway", "scheduler", "auth", "search"]},
            "volumes": {"data": {"driver": "local", "size": "10Gi"}, "logs": {"driver": "local", "size": "2Gi"}},
            "networks": ["frontend", "backend"]}


def events(rng, n=60):
    """Records of differing shape: the worst case for tabular formats."""
    out = []
    for i in range(n):
        e = {"ts": "2026-03-%02dT%02d:%02d:%02dZ" % (rng.randrange(1, 29), rng.randrange(24), rng.randrange(60),
                                                      rng.randrange(60)),
             "level": rng.choice(["info", "warn", "error"]),
             "message": " ".join(rng.sample(WORDS, 4))}
        kind = rng.randrange(4)
        if kind == 0:
            e["user"] = {"id": rng.randrange(1000), "roles": rng.sample(["admin", "dev", "ops", "guest"], 2)}
        elif kind == 1:
            e["duration_ms"] = rng.randrange(5, 5000)
            e["retries"] = rng.randrange(4)
        elif kind == 2:
            e["error"] = {"code": rng.choice(["E_TIMEOUT", "E_DENIED", "E_FULL"]), "detail": None}
        out.append(e)
    return {"events": out}


def series(rng, n=200):
    """A long array of numbers and a long array of short strings."""
    return {"samples": [round(rng.uniform(0, 100), 3) + 0.0005 for _ in range(n)],
            "labels": [rng.choice(WORDS) for _ in range(n)]}


DATASETS = [
    ("employees", "100 uniform flat rows", employees),
    ("addresses", "60 uniform rows with nested objects", addresses),
    ("orders", "50 rows with a nested object and nested rows", orders),
    ("events", "60 records of differing shape", events),
    ("config", "nested configuration, no tables", config),
    ("series", "200 numbers and 200 short strings", series),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--toon-encoder", help="program that reads JSON on stdin and writes TOON on stdout")
    ap.add_argument("--markdown", action="store_true", help="print Markdown tables")
    ap.add_argument("--dump", metavar="DIR", help="also write every encoded text into DIR")
    args = ap.parse_args()

    import tiktoken
    encoders = {name: tiktoken.get_encoding(name) for name in ENCODINGS}

    formats = ["JSON pretty", "JSON compact"]
    if args.toon_encoder:
        formats.append("TOON")
    formats += ["LJON", "LJON untyped"]

    results = {name: [] for name in ENCODINGS}
    for key, description, make in DATASETS:
        data = make(random.Random(20261206))
        compact = json.dumps(data, separators=(",", ":"), ensure_ascii=False)
        texts = {"JSON pretty": json.dumps(data, indent=2, ensure_ascii=False), "JSON compact": compact,
                 "LJON": ljon.dumps(data, indent=0), "LJON untyped": ljon.dumps(data, typed=False, indent=0)}
        for name in ("LJON", "LJON untyped"):
            if ljon.loads(texts[name]) != data:
                sys.exit("%s: %s does not read back as the input" % (key, name))
        if args.toon_encoder:
            texts["TOON"] = subprocess.run([args.toon_encoder], input=compact, capture_output=True, text=True,
                                           check=True).stdout
        if args.dump:
            os.makedirs(args.dump, exist_ok=True)
            for name, text in texts.items():
                with open(os.path.join(args.dump, key + "." + name.lower().replace(" ", "-") + ".txt"), "w") as f:
                    f.write(text)
        for enc_name, enc in encoders.items():
            results[enc_name].append((key, description, [len(enc.encode(texts[f])) for f in formats]))

    for enc_name in ENCODINGS:
        rows = results[enc_name]
        totals = [sum(r[2][i] for r in rows) for i in range(len(formats))]
        base = formats.index("JSON compact")
        if args.markdown:
            print("\n**%s**\n" % enc_name)
            print("| Data set | " + " | ".join(formats) + " |")
            print("|---|" + "---:|" * len(formats))
            for key, description, counts in rows:
                print("| %s: %s | %s |" % (key, description, " | ".join(str(c) for c in counts)))
            print("| **total** | " + " | ".join("**%d**" % t for t in totals) + " |")
            print("| relative to JSON compact | " + " | ".join("%.0f%%" % (100.0 * t / totals[base]) for t in totals) + " |")
        else:
            print("\n%s" % enc_name)
            print("%-12s" % "" + "".join("%14s" % f for f in formats))
            for key, _, counts in rows:
                print("%-12s" % key + "".join("%14d" % c for c in counts))
            print("%-12s" % "total" + "".join("%14d" % t for t in totals))
            print("%-12s" % "vs compact" + "".join("%13.0f%%" % (100.0 * t / totals[base]) for t in totals))


if __name__ == "__main__":
    main()
