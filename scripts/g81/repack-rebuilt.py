#!/usr/bin/python3
"""Put our rebuilt armhf files into Nokia's packages: repack-rebuilt.py OUTDIR

Each package that owns a rebuilt file is unpacked, gets our file (stripped) and the
version suffix +rebuilt1. Dependencies on hardware daemons in DROP are left out.
"""
import glob, hashlib, os, re, shutil, subprocess, sys
M = os.path.expanduser("~/MeeGo")
S = M + "/g81-rebuilt/src"
DEBS = glob.glob(M + "/DFL61_*_debs")[0]
EXTRA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../packages-extra")
STRIP = glob.glob(os.path.expanduser("~/QtSDK/Madde/toolchains/arm-2009q3*/arm-2009q3-67/bin/arm-none-linux-gnueabi-strip"))[0]
SUFFIX = "+rebuilt1"
# Android, modem, NFC, GPS, security and power services the G81 image has no hardware side for.
DROP = {"clean-device", "aegis-certman-common-ca", "tumbler", "telepathy-stream-engine", "ohm-plugin-resolver",
        "ohm-plugin-prolog", "icd2", "nfcd", "osso-wlan", "positioningd", "cellular-adaptation-ui",
        "phoneactivation-sms-handler", "devicelock-settings-remotetnp", "aegis-crypto-tools"}

def sh(*a, **k): return subprocess.run(a, check=True, capture_output=True, text=True, **k).stdout

def rebuilt():
    f = {}
    def add(name, path):
        if not os.path.exists(path): print("MISSING BUILD", path); return
        assert name not in f, name
        f[name] = path
    for d, n in {"libgallerycore-match": ("libgallerycore.so.1.0.0", "libgallerycore.so.1"),
                 "libgallerycamera-match": ("libgallerycamera.so.1.0.0", "libgallerycamera.so.1"),
                 "libqcamera-match": ("libqcamera.so.1.0.0", "libqcamera.so.1"),
                 "gallery-app-match": ("gallery", "gallery"), "camera-ui-match": ("camera-ui", "camera-ui"),
                 "libcallui-match": ("libcallui0.so.2.2011.08",) * 2, "libdialerui-match": ("libdialerui0.so.0.0.12",) * 2,
                 "libemergencycaller-match": ("libemergencycaller.so.0.57.0-2+0m7",) * 2,
                 "callui-events-extension-match": ("libstatusindicatormenu-call.so",) * 2,
                 "call-ui-match": ("call-ui",) * 2, "call-history-match": ("call-history",) * 2, "celluid-match": ("celluid",) * 2,
                 "nokiaswipe-full": ("libnokiaswipeextension.so",) * 2}.items():
        add(n[0], f"{M}/{d}/build/{n[1]}")
    add("libmeegotouchhome.so.1.3.2", M + "/meegotouchhome-pr13/match/lib/build/libmeegotouchhome.so.1.3.2")
    add("meventfeedtool", M + "/meegotouchhome-nokia-match/build/meventfeedtool")
    add("meegotouchhome", M + "/meegotouchhome-nokia-match/build/meegotouchhome")
    for p in glob.glob(S + "/settings-applets-match/*/build/*.so*") + glob.glob(S + "/*-pr13/match/build/*/*"):
        if os.path.isfile(p) and open(p, "rb").read(4) == b"\x7fELF" and not p.endswith(".o"):
            add(os.path.basename(p), p)
    return f

def main():
    out = sys.argv[1]; shutil.rmtree(out, ignore_errors=True); os.makedirs(out)
    files = rebuilt(); left = set(files)
    for deb in sorted(glob.glob(DEBS + "/*_arm*.deb")):
        if re.search(r"-dbg_|-dev_|-tests?_", deb): continue
        extra = f"{EXTRA}/{os.path.basename(deb)}"
        src = extra if os.path.exists(extra) else deb
        names = [l.split()[5][2:] for l in sh("dpkg-deb", "-c", src).splitlines() if l.startswith("-")]
        hit = [n for n in names if os.path.basename(n) in files and re.match("usr/(s?bin|lib)/", n)]
        if not hit: continue
        t = out + "/x"; shutil.rmtree(t, ignore_errors=True); sh("dpkg-deb", "-R", src, t)
        for n in hit:
            p = f"{t}/{n}"; mode = os.stat(p).st_mode; old = open(p, "rb").read()
            os.remove(p); sh(STRIP, "--strip-unneeded", "-o", p, files[os.path.basename(n)]); os.chmod(p, mode)
            assert open(p, "rb").read() != old, n
            left.discard(os.path.basename(n))
        c = open(t + "/DEBIAN/control").read()
        c = re.sub(r"(?m)^(Version: .*)$", lambda m: m[1].rstrip() + SUFFIX, c)
        def deps(m):
            keep = []
            for d in re.sub(r"\n\s+", " ", m[2]).split(","):
                if d.strip().split(" ")[0] in DROP: print("   drop", d.strip()); continue
                keep.append(d.strip().replace("(= ", "(>= "))
            return f"{m[1]}: {', '.join(keep)}\n" if keep else ""
        c = re.sub(r"(?m)^(Depends|Pre-Depends): (.*\n(?:\s+.*\n)*)", deps, c)
        open(t + "/DEBIAN/control", "w").write(c)
        with open(t + "/DEBIAN/md5sums", "w") as f:
            for n in names:
                f.write(hashlib.md5(open(f"{t}/{n}", "rb").read()).hexdigest() + "  " + n + "\n")
        print(sh("dpkg-deb", "-Zgzip", "--root-owner-group", "-b", t, out).split("'")[1], sh("dpkg-deb", "-f", src, "Version").strip() + SUFFIX, " ".join(hit))
    shutil.rmtree(out + "/x", ignore_errors=True)
    print("NOT IN ANY PACKAGE:", sorted(left))
main()
