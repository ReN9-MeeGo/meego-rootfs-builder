#!/usr/bin/python3
"""Scale the portrait keyboard's fixed widths: scale-keyboard-css.py BASE.css BLANCO.css WIDTH > OUT.css"""
import re, sys
base, blanco = (open(p).read() for p in sys.argv[1:3])
w = int(sys.argv[3])
MARK = "\n/* Portrait widths scaled from the N9's 480 px. */\n"
out = blanco.split(MARK)[0].rstrip("\n") + "\n" + MARK
for sel, body in re.findall(r"^([^\s{}/][^{}]*?)\s*\{([^{}]*)\}", re.sub(r"/\*.*?\*/", "", base, flags=re.S), re.M):
    if ".Portrait" not in sel or not sel.startswith("MImAbstractKeyAreaStyle"):
        continue
    rules = []
    for k, v in re.findall(r"([\w-]+):\s*([^;]+);", body):
        if k == "size":
            rules.append(f"    size: {w} -1;")
        elif re.fullmatch(r"key-width-.*-fixed|(key-margin|padding)-(left|right)", k) and v.endswith("px"):
            rules.append(f"    {k}: {int(v[:-2]) * w // 480}px;")
    if rules:
        out += f"\n{sel} {{\n" + "\n".join(rules) + "\n}\n"
sys.stdout.write(out)
