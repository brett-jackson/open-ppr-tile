#!/usr/bin/env python3
"""Restore cold-archived datasets documented by a Frictionless `datapackage.json`.

Usage:
    python scripts/restore_from_datapackage.py data/radar_precip/datapackage.json --list
    python scripts/restore_from_datapackage.py data/isu_td/datapackage.json
    python scripts/restore_from_datapackage.py data/radar_precip/datapackage.json --match interp_mrms --workers 3
"""
from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def run_with_retry(cmd: list[str], retries: int = 6) -> subprocess.CompletedProcess:
    delays = [10, 25, 45, 70, 100, 140]
    for attempt in range(retries + 1):
        res = subprocess.run(cmd, text=True, capture_output=True)
        if res.returncode == 0:
            return res
        combined = (res.stdout + "\n" + res.stderr).lower()
        transient = any(
            k in combined
            for k in ("ratelimit", "quota exceeded", "429", "500", "502", "503", "504", "timeout", "eof")
        )
        if transient and attempt < retries:
            wait = delays[min(attempt, len(delays) - 1)]
            print(f"  [retry {attempt + 1}/{retries}] Drive rate-limit/transient error; waiting {wait}s...", flush=True)
            time.sleep(wait)
            continue
        raise RuntimeError(f"Command failed ({res.returncode}): {' '.join(cmd)}\n{res.stderr}")
    raise RuntimeError("Unreachable")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def restore_archive_entry(entry: dict, repo_root: Path, tmp_dir: Path, keep_archive: bool) -> str:
    name = entry["name"]
    fid = entry.get("drive_id")
    if not fid:
        return f"[SKIP] {name}: no Google Drive file_id recorded"
    dest_file = tmp_dir / name
    extract_dir = repo_root / entry.get("extract_cwd", ".")
    extract_dir.mkdir(parents=True, exist_ok=True)

    print(f"[DOWNLOAD] {name} (ID={fid})...", flush=True)
    run_with_retry(["gdrive", "readonly", "download", fid, "--out", str(dest_file)])

    expected_sha = entry.get("sha256")
    if expected_sha:
        actual_sha = sha256_file(dest_file)
        if actual_sha != expected_sha:
            raise ValueError(f"SHA-256 mismatch for {name}: expected {expected_sha}, got {actual_sha}")

    if name.endswith(".tar.zst"):
        print(f"[EXTRACT]  {name} -> {extract_dir}", flush=True)
        subprocess.run(["tar", "--zstd", "-xf", str(dest_file), "-C", str(extract_dir)], check=True)
        if not keep_archive:
            dest_file.unlink(missing_ok=True)
    else:
        target = extract_dir / name
        dest_file.replace(target)
    return f"[OK] {name}"


def main() -> int:
    parser = argparse.ArgumentParser(description="Restore datasets from a Frictionless datapackage.json stub.")
    parser.add_argument("datapackage", type=Path, help="Path to datapackage.json")
    parser.add_argument("--list", action="store_true", help="List available backup archives without downloading")
    parser.add_argument("--match", default="", help="Substring filter to restore only matching archive names")
    parser.add_argument("--repo-root", type=Path, default=None, help="Extraction root (defaults to git root)")
    parser.add_argument("--workers", type=int, default=2, help="Concurrent download workers (default: 2)")
    parser.add_argument("--keep-archive", action="store_true", help="Keep downloaded .tar.zst files")
    args = parser.parse_args()

    pkg_path = args.datapackage.resolve()
    pkg = json.loads(pkg_path.read_text())
    archive_block = pkg.get("x-archive") or {}
    archives = archive_block.get("archives") or []
    if not archives:
        print(f"No x-archive.archives entries found in {pkg_path}", file=sys.stderr)
        return 1

    selected = [a for a in archives if args.match.lower() in a["name"].lower()]
    if args.list:
        print(f"{pkg.get('title', pkg.get('name'))} — {len(selected)} archive(s):")
        for a in selected:
            mb = (a.get("bytes") or a.get("compressed_bytes") or 0) / 1e6
            print(f"  {a['name']:62s} | {mb:8.1f} MB | ID={a.get('drive_id', '-')}")
        return 0

    repo_root = args.repo_root
    if repo_root is None:
        # Walk up to find .git
        cur = pkg_path.parent
        while cur != cur.parent and not (cur / ".git").exists():
            cur = cur.parent
        repo_root = cur if (cur / ".git").exists() else pkg_path.parent

    with tempfile.TemporaryDirectory(prefix="ppr_restore_") as td:
        tmp_dir = Path(td)
        with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.workers)) as pool:
            futs = [pool.submit(restore_archive_entry, a, repo_root, tmp_dir, args.keep_archive) for a in selected]
            for fut in concurrent.futures.as_completed(futs):
                print(fut.result(), flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
