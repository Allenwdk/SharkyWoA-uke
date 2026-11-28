#!/usr/bin/env python3
"""
gh_dl_mt.py - Multi-threaded (16-connection) GitHub Actions artifact downloader.
Uses aria2c if installed, otherwise built-in 16-thread HTTP Range downloader.
Usage: gh_dl_mt.py <owner/repo> <run_id> <output_dir>
"""
import concurrent.futures
import json
import shutil
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

def download_range_mt(url: str, dst: Path, threads: int = 16) -> None:
    req = urllib.request.Request(url, method="HEAD")
    with urllib.request.urlopen(req) as resp:
        total = int(resp.headers.get("Content-Length", "0"))
        accept_ranges = resp.headers.get("Accept-Ranges", "")
    if total < 2 * 1024 * 1024 or "bytes" not in accept_ranges.lower():
        with urllib.request.urlopen(url) as resp, open(dst, "wb") as f:
            shutil.copyfileobj(resp, f, length=1024 * 1024)
        return

    chunk = (total + threads - 1) // threads
    with open(dst, "wb") as f:
        f.truncate(total)

    def fetch(idx: int) -> None:
        start = idx * chunk
        if start >= total:
            return
        end = min(total - 1, start + chunk - 1)
        r = urllib.request.Request(url, headers={"Range": f"bytes={start}-{end}"})
        with urllib.request.urlopen(r) as resp:
            data = resp.read()
        with open(dst, "r+b") as fp:
            fp.seek(start)
            fp.write(data)

    with concurrent.futures.ThreadPoolExecutor(max_workers=threads) as ex:
        list(ex.map(fetch, range(threads)))

def main() -> int:
    if len(sys.argv) != 4:
        print("Usage: gh_dl_mt.py <owner/repo> <run_id> <output_dir>")
        return 1
    repo, run_id, out_dir = sys.argv[1], sys.argv[2], Path(sys.argv[3])
    out_dir.mkdir(parents=True, exist_ok=True)
    token = subprocess.check_output(["gh", "auth", "token"], text=True).strip()
    arts = json.loads(subprocess.check_output(["gh", "api", f"repos/{repo}/actions/runs/{run_id}/artifacts"]))
    aria2 = shutil.which("aria2c")
    for a in arts.get("artifacts", []):
        name = a["name"]
        url = a["archive_download_url"]
        zip_path = out_dir / f"{name}.zip"
        if zip_path.exists():
            zip_path.unlink()
        loc = subprocess.check_output(
            ["curl", "-sI", "-H", f"Authorization: Bearer {token}", "-H", "Accept: application/vnd.github+json", url],
            text=True,
        )
        dl_url = url
        for line in loc.splitlines():
            if line.lower().startswith("location:"):
                dl_url = line.split(":", 1)[1].strip()
                break
        if aria2:
            subprocess.check_call([
                aria2, "-x", "16", "-s", "16", "-k", "1M",
                "--allow-overwrite=true", "--console-log-level=warn",
                "-d", str(out_dir), "-o", f"{name}.zip", dl_url,
            ])
        else:
            download_range_mt(dl_url, zip_path, threads=16)
        dest = out_dir / name
        dest.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(zip_path, "r") as zf:
            zf.extractall(dest)
        zip_path.unlink()
        print(f"[OK] 16-thread downloaded & extracted {repo}:{name} -> {dest}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
