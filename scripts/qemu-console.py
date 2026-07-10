#!/usr/bin/env python3
"""Drive a qemu serial console over a unix socket: ensure a root shell (log in
if needed), disable input echo, run the commands from stdin, and print output
up to a sentinel. Works whether the console is at a login prompt or already
logged in.

Usage: qemu-console.py <console.sock> <<'CMDS' ... CMDS
"""
import socket, sys, time, select, os

sock_path = sys.argv[1]
cmds = sys.stdin.read()
DONE = "=Z=Z=DONE=Z=Z="
CMD_TIMEOUT = int(os.environ.get("CONSOLE_CMD_TIMEOUT", "200"))

def connect(path, timeout=120):
    end = time.time() + timeout
    while time.time() < end:
        try:
            s = socket.socket(socket.AF_UNIX); s.connect(path); return s
        except (FileNotFoundError, ConnectionRefusedError):
            time.sleep(1)
    sys.exit("could not connect to " + path)

s = connect(sock_path)
buf = ""

def pump(untils, timeout, echo=True):
    """Read until any string in `untils` appears; return the one that matched."""
    global buf
    if isinstance(untils, str):
        untils = [untils]
    end = time.time() + timeout
    while time.time() < end:
        r, _, _ = select.select([s], [], [], 1)
        if r:
            data = s.recv(8192).decode("utf-8", "replace")
            if data:
                if echo:
                    sys.stdout.write(data); sys.stdout.flush()
                buf += data
                for u in untils:
                    if u in buf:
                        return u
    return None

def send(line):
    s.sendall((line + "\n").encode())

# Nudge and figure out whether we're at a login prompt or already at a shell.
# Allow a full cold boot to complete under emulation before giving up.
send("")
where = pump(["login:", "# ", "$ "], 360)
if where == "login:":
    time.sleep(1); send("root")
    pump("assword:", 30); time.sleep(1); send("root")
    if not pump(["# ", "$ "], 60):
        sys.exit("\n!! no shell prompt after login")

# Quiet the console: no input echo, no pager, then run the batch. With echo off
# the DONE sentinel only appears in real output, never in an echoed command.
buf = ""
send("stty -echo; export SYSTEMD_PAGER=cat PAGER=cat")
pump("# ", 10, echo=False)
buf = ""
send(cmds.replace("\n", "\n") + "\necho " + DONE)
pump(DONE, CMD_TIMEOUT, echo=True)
time.sleep(1)
