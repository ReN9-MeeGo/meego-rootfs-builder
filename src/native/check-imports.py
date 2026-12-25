"""Check that arm64 libraries export what an armhf executable imports.

Usage: check-imports.py ARMHF_EXE ARMHF_LIB=ARM64_LIB...
Names are compared demangled, with float (armhf qreal) read as double.
"""
import re, subprocess, sys


def nm(f, *opts):
    out = subprocess.run(["nm", "-D", *opts, f], check=True, capture_output=True, text=True).stdout
    return [l.split()[-1].split("@")[0] for l in out.splitlines()]


def names(syms):
    out = subprocess.run(["c++filt"], input="\n".join(syms), capture_output=True, text=True).stdout
    return [re.sub(r"\bfloat\b", "double", l) for l in out.splitlines()]


exe = sys.argv[1]
# Data copied into the executable (staticMetaObject, vtables) is defined there, so look at all names.
used = set(nm(exe))
bad = 0
for pair in sys.argv[2:]:
    old, new = pair.split("=")
    want = sorted(s for s in used & set(nm(old, "--defined-only"))
                  if s not in ("_init", "_fini", "__bss_start", "_edata", "_end", "__end__", "__data_start", "__exidx_start", "__exidx_end",
                               "__bss_start__", "__bss_end__", "_bss_end__"))
    have = set(names(nm(new, "--defined-only")))
    missing = [n for n in names(want) if n not in have]
    # Template instances and inline destructors are emitted by whoever needs them.
    vague = [n for n in missing if re.match(r"(Q\w+<|QDebug::~|QString::~|QByteArray::~|QStringList::~)", n)]
    missing = [n for n in missing if n not in vague]
    soname = re.search(r"\[(lib.*)\]", subprocess.run("readelf -d '%s' | grep SONAME" % new, shell=True,
                                                      capture_output=True, text=True).stdout).group(1)
    print(f"{soname}: {len(want)} used, {len(missing)} missing, {len(vague)} inline")
    for n in missing:
        print("   ", n)
    bad += len(missing)
sys.exit(bool(bad))
