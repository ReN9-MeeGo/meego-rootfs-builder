#!/usr/bin/env python3
"""
Download Debian .debs for specific packages (armhf) from a given release (default: bullseye)
and their immediate dependencies (Depends + Pre-Depends, first-level only).

Usage example:
  python3 download_debian_armhf.py -p libc6 curl -o outdir

No changes to system dpkg/apt state are required.
"""

import argparse
import gzip
import io
import os
import re
import sys
from urllib.request import urlopen, urlretrieve
from urllib.error import HTTPError, URLError

PKG_FIELDS = ("Package", "Filename", "Depends", "Pre-Depends", "Provides", "Version", "Architecture")

def download_packages_index(mirror, release, component, arch):
    url = f"{mirror.rstrip('/')}/dists/{release}/{component}/binary-{arch}/Packages.gz"
    try:
        with urlopen(url) as resp:
            data = resp.read()
    except (HTTPError, URLError) as e:
        raise RuntimeError(f"Failed to fetch {url}: {e}")
    # decompress
    with gzip.GzipFile(fileobj=io.BytesIO(data)) as gz:
        txt = gz.read().decode("utf-8", errors="replace")
    return txt

def parse_packages(txt):
    # Split records separated by blank line
    records = []
    current = {}
    for line in txt.splitlines():
        if not line.strip():
            if current:
                records.append(current)
                current = {}
            continue
        if line.startswith(' '):  # continuation of previous field
            # append to last key
            if current:
                last_key = list(current.keys())[-1]
                current[last_key] += '\n' + line.strip()
            continue
        parts = line.split(":", 1)
        if len(parts) == 2:
            key = parts[0].strip()
            val = parts[1].strip()
            current[key] = val
    if current:
        records.append(current)
    return records

def build_index(records):
    # map package name -> first matching record (could be extended to choose newest)
    idx = {}
    for rec in records:
        name = rec.get("Package")
        if not name:
            continue
        # normalize keys to lowercase for stable lookups
        lname = name.lower()
        if lname not in idx:
            idx[lname] = rec
    return idx

_dep_split_re = re.compile(r'\s*,\s*')
_alt_split_re = re.compile(r'\s*\|\s*')

def normalize_dep_token(token):
    # token examples:
    # "libc6 (>= 2.31)"  -> libc6
    # "pkg:armhf (>= 1)" -> pkg (we remove arch-suffix in dependency list when present)
    # "foo [armhf]" -> foo
    # choose first space/paren/brace as cut
    token = token.strip()
    # drop [architecture] qualifiers
    token = re.sub(r'\s*\[[^\]]+\]\s*', '', token)
    # pick first part before space or '('
    for sep in (' ', '('):
        if sep in token:
            token = token.split(sep, 1)[0]
            break
    # if token has a colon arch suffix (e.g., pkg:armhf) remove it
    if ':' in token:
        token = token.split(':', 1)[0]
    return token.strip()


def parse_dep_field(field_value):
    """Parse a Depends/Pre-Depends field value into a list of alternative lists.

    Example: "libc6 (>= 2.31), foo | bar" -> [["libc6"], ["foo","bar"]]
    """
    out = []
    parts = _dep_split_re.split(field_value)
    for part in parts:
        if not part.strip():
            continue
        alts = _alt_split_re.split(part)
        norms = []
        for a in alts:
            nm = normalize_dep_token(a)
            if nm:
                norms.append(nm.lower())
        if norms:
            out.append(norms)
    return out


def collect_deps_recursive(seeds, index, ignore_set=None, verbose=False):
    """Collect recursive dependency closure (seeds is iterable of package names).

    - index keys are lowercase package names -> record
    - ignore_set contains lowercase package names to skip
    - returns list in BFS order: seeds first, then discovered deps
    """
    from collections import deque
    if ignore_set is None:
        ignore_set = set()
    q = deque()
    seen = set()
    out = []
    # seed queue with normalized names
    for s in seeds:
        ns = s.strip().lower()
        if not ns:
            continue
        q.append(ns)

    while q:
        cur = q.popleft()
        if cur in seen:
            continue
        seen.add(cur)
        out.append(cur)
        if cur in ignore_set:
            if verbose:
                print(f"skip deps for ignored package: {cur}")
            continue
        rec = index.get(cur)
        if not rec:
            if verbose:
                print(f"warning: package '{cur}' not found in index (may be virtual)")
            continue
        # look at Pre-Depends then Depends
        for field in ("Pre-Depends", "Depends"):
            if field not in rec:
                continue
            alt_lists = parse_dep_field(rec[field])
            for alts in alt_lists:
                # choose first alternative that's not ignored and present in index
                selected = None
                for a in alts:
                    if a in ignore_set:
                        continue
                    if a in index:
                        selected = a
                        break
                if not selected:
                    # fallback: pick first not-ignored even if not in index
                    for a in alts:
                        if a in ignore_set:
                            continue
                        selected = a
                        break
                if not selected:
                    # all alternatives ignored
                    if verbose:
                        print(f"all alternatives ignored for dep of {cur}: {alts}")
                    continue
                if selected not in seen and selected not in q:
                    q.append(selected)
    return out

def collect_immediate_deps(pkgname, index):
    rec = index.get(pkgname)
    deps = []
    if not rec:
        return deps
    for field in ("Pre-Depends", "Depends"):
        if field in rec:
            parts = _dep_split_re.split(rec[field])
            for part in parts:
                # pick first alternative
                alts = _alt_split_re.split(part)
                first = alts[0].strip()
                nm = normalize_dep_token(first)
                if nm:
                    deps.append(nm)
    # remove duplicates, preserve order
    seen = set()
    out = []
    for d in deps:
        if d not in seen:
            seen.add(d)
            out.append(d)
    return out

def download_debfile(mirror, filename, outdir, verbose=False):
    if filename.startswith('/'):
        filename = filename[1:]
    url = f"{mirror.rstrip('/')}/{filename}"
    outpath = os.path.join(outdir, os.path.basename(filename))
    if os.path.exists(outpath):
        if verbose:
            print(f"skip (exists): {outpath}")
        return outpath
    try:
        if verbose:
            print(f"downloading: {url} -> {outpath}")
        urlretrieve(url, outpath)
    except Exception as e:
        raise RuntimeError(f"Failed to download {url}: {e}")
    return outpath

def main():
    p = argparse.ArgumentParser(description="Download Debian bullseye armhf packages + immediate deps")
    p.add_argument("-p", "--packages", nargs="+", required=True, help="Package names to fetch (space separated)")
    p.add_argument("-o", "--outdir", default="debs", help="Output directory")
    p.add_argument("-r", "--release", default="bullseye", help="Debian release (default: bullseye)")
    p.add_argument("-a", "--arch", default="armhf", help="Architecture (default: armhf)")
    p.add_argument("-m", "--mirror", default="http://deb.debian.org/debian", help="Debian mirror base URL")
    p.add_argument("-c", "--components", default="main,contrib,non-free", help="Comma-separated components")
    p.add_argument("-v", "--verbose", action="store_true")
    p.add_argument("-i", "--ignore", nargs="*", default=[],
                   help="Packages to ignore when fetching deps (space or comma separated), e.g. -i libc6")
    args = p.parse_args()

    comps = [c.strip() for c in args.components.split(',') if c.strip()]
    # build ignore set (normalized to lowercase)
    ignore_set = set()
    for token in args.ignore:
        for part in str(token).split(','):
            part = part.strip()
            if part:
                ignore_set.add(part.lower())
    if not os.path.isdir(args.outdir):
        os.makedirs(args.outdir, exist_ok=True)

    # Fetch and parse indices for each component
    if args.verbose:
        print(f"Fetching Packages.gz for release={args.release} arch={args.arch} components={comps}")
    all_records = []
    for comp in comps:
        try:
            txt = download_packages_index(args.mirror, args.release, comp, args.arch)
        except Exception as e:
            print(f"warning: failed to fetch index for component '{comp}': {e}", file=sys.stderr)
            continue
        recs = parse_packages(txt)
        all_records.extend(recs)
        if args.verbose:
            print(f"  {comp}: {len(recs)} records")

    index = build_index(all_records)

    # Build recursive dependency closure (including requested packages), honoring ignore list
    requested = [p.strip().lower() for p in args.packages]
    to_fetch = collect_deps_recursive(requested, index, ignore_set=ignore_set, verbose=args.verbose)

    if args.verbose:
        print("Packages to fetch (requested + immediate deps, after ignores):")
        for t in to_fetch:
            print("  -", t)
        if ignore_set:
            print("Ignored packages:")
            for ig in sorted(ignore_set):
                print("  -", ig)

    # Download .debs
    failed = []
    for name in to_fetch:
        if name in ignore_set:
            if args.verbose:
                print(f"not downloading '{name}' because it's in the ignore list")
            continue
        rec = index.get(name)
        if not rec:
            print(f"warning: package '{name}' not found in indexes (may be virtual or missing)", file=sys.stderr)
            failed.append(name)
            continue
        filename = rec.get("Filename")
        if not filename:
            print(f"warning: package '{name}' has no Filename field", file=sys.stderr)
            failed.append(name)
            continue
        try:
            download_debfile(args.mirror, filename, args.outdir, verbose=args.verbose)
        except Exception as e:
            print(f"error downloading {name}: {e}", file=sys.stderr)
            failed.append(name)

    if failed:
        print("\nCompleted with warnings/errors for these packages:")
        for f in failed:
            print("  -", f)
        sys.exit(2)
    else:
        print(f"\nAll requested .debs downloaded into: {os.path.abspath(args.outdir)}")

if __name__ == "__main__":
    main()