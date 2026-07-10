#!/usr/bin/env python3
"""Grab a screendump from a running qemu via its QMP unix socket.

Usage: qmp-screenshot.py <qmp.sock> <out.png> [--quit]
"""
import json, socket, sys

sock_path, out = sys.argv[1], sys.argv[2]
do_quit = "--quit" in sys.argv[3:]

s = socket.socket(socket.AF_UNIX)
s.connect(sock_path)
f = s.makefile("rw")

def send(cmd):
    f.write(json.dumps(cmd) + "\n"); f.flush()
def recv():
    return json.loads(f.readline())

recv()                                   # QMP greeting
send({"execute": "qmp_capabilities"}); recv()

# Prefer PNG (qemu >= 7.1); fall back to default (PPM) if rejected.
send({"execute": "screendump", "arguments": {"filename": out, "format": "png"}})
r = recv()
if "error" in r:
    send({"execute": "screendump", "arguments": {"filename": out}}); r = recv()
print(json.dumps(r))

if do_quit:
    send({"execute": "quit"})
