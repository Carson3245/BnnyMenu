import json, re, glob, os

ROOT = r"C:\Users\harri\OneDrive\Documentos\Bnny Scripts\Opencode JB\BnnyMenu"
s = json.load(open(os.path.join(ROOT, r"assets\menace\settings.json"), encoding="utf-8"))
cmds = s["commands"]
print("menace keys", len(cmds))
types = {}
for k, v in cmds.items():
    t = type(v).__name__
    types[t] = types.get(t, 0) + 1
print(types)
seen = set()
for k, v in cmds.items():
    t = type(v).__name__
    if t not in seen:
        seen.add(t)
        print("  ", t, repr(k), repr(v)[:100])

names = set()
for f in glob.iglob(os.path.join(ROOT, r"src\YimMenuV2\src\**\*.cpp"), recursive=True):
    t = open(f, encoding="utf-8", errors="ignore").read()
    for m in re.finditer(r'\{\s*"([a-z0-9_]+)"\s*,\s*"', t):
        names.add(m.group(1))
print("yim names", len(names))
low = {k.lower(): k for k in cmds}
exact = sorted(set(low) & names)
print("exact overlap", len(exact))
print(exact)
# fuzzy: strip trailing repeated letters / underscores / suffix words
def norm(x):
    x = x.lower()
    x = re.sub(r"(xx+|ss+|tt+|rr+|nn+|mm+|pp+|ll+|ee+|oo+|cc+|zz+|bb+|dd+|gg+|kk+)+$", "", x)
    x = x.strip("_")
    return x
fuzzy = {}
for k in cmds:
    n = norm(k)
    if n in names and k.lower() not in names:
        fuzzy[k] = n
print("fuzzy extra", len(fuzzy))
for k, v in list(fuzzy.items())[:60]:
    print("  ", k, "->", v)
