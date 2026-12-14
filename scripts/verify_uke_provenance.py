"""Check flat or per-driver exports of the Pad 7 deployment or independently rebuilt files."""

import argparse
import hashlib
import json
import re
import struct
import subprocess
from pathlib import Path

MANIFEST = Path(__file__).resolve().parents[1] / "docs" / "uke-deployed-sources.json"
DRIVER_VER = re.compile(rb"(?im)^DriverVer[ \t]*=[ \t]*(\d+/\d+/\d+,\d+(?:\.\d+){3})[ \t]*\r?$")


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def inf_version(data: bytes) -> str:
    version, = DRIVER_VER.findall(data)
    return version.decode("ascii")


def pe_digest(data: bytes, name: str) -> str:
    """Hash the PE headers and sections, excluding signing and build metadata."""
    image = bytearray(data)
    pe, = struct.unpack_from("<I", image, 60)
    if image[:2] != b"MZ" or image[pe:pe+4] != b"PE\0\0":
        raise ValueError(f"Invalid PE: {name}")
    count, size = struct.unpack_from("<H12xH", image, pe + 6)
    opt = pe + 24
    magic, = struct.unpack_from("<H", image, opt)
    if magic not in (0x10B, 0x20B):
        raise ValueError(f"Invalid optional header: {name}")
    directory = opt + (96 if magic == 0x10B else 112)
    cert, length = struct.unpack_from("<II", image, directory + 32)
    debug, span = struct.unpack_from("<II", image, directory + 48)
    end, = struct.unpack_from("<I", image, opt + 60)
    for i in range(count):
        section = opt + size + 40 * i
        rva, raw_size, raw = struct.unpack_from("<III", image, section + 12)
        end = max(end, raw + raw_size)
        if span and rva <= debug and debug + span <= rva + raw_size:
            start = raw + debug - rva
            if span % 28 or image[section:section+8].rstrip(b"\0") not in (b".rdata", b".buildid"):
                raise ValueError(f"Unexpected debug directory: {name}")
            for entry in range(start, start + span, 28):
                struct.pack_into("<I", image, entry + 4, 0)
                kind, n, _, pos = struct.unpack_from("<IIII", image, entry + 12)
                # These two builds used a different absolute PDB output path.
                if name in ("uke_soc_arb.sys", "uke_audio.sys") and kind in (2, 16):
                    if n < 4 or not raw <= pos <= pos + n <= raw + raw_size:
                        raise ValueError(f"Invalid debug record: {name}")
                    image[pos+4:pos+n] = bytes(n - 4)
            span = 0
    if span or end > len(image):
        raise ValueError(f"Invalid section layout: {name}")
    if (cert or length) and (cert != end or cert + length != len(image)):
        raise ValueError(f"Unexpected certificate layout: {name}")
    struct.pack_into("<I", image, pe + 8, 0)       # COFF timestamp
    struct.pack_into("<I", image, opt + 64, 0)     # PE checksum
    struct.pack_into("<II", image, directory + 32, 0, 0)
    return digest(image[:cert] if cert else image)


def verify_sources(root: Path, revisions: dict[str, str]) -> None:
    """Require the reviewed heads and no pending changes to tracked sources."""
    for repo, revision in revisions.items():
        path = root / repo
        if repo == "Silicium-ACPI":
            actual = subprocess.check_output(
                ["git", "-C", root / "uefi-uke", "rev-parse", "HEAD:Silicium-ACPI"]
            )
        else:
            actual = subprocess.check_output(["git", "-C", path, "rev-parse", "HEAD"])
            if subprocess.check_output(["git", "-C", path, "status", "--porcelain", "-uno"]):
                raise SystemExit(f"{repo} has changes to tracked files")
        if actual.decode().strip() != revision:
            raise SystemExit(f"{repo} differs from the reviewed revision {revision}")
    print(f"PASS: {len(revisions)} source revisions verified")


def verify(root: Path, mode: str, manifest_path: Path = MANIFEST) -> None:
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if mode == "sources":
        verify_sources(root, manifest["revisions"])
        return
    # A rebuilt catalog embeds hashes of the newly signed binaries. Only
    # compare catalogs on the device/export that produced the manifest.
    expected = {
        name: record for name, record in manifest["files"].items()
        if mode == "deployed" or not name.endswith(".cat")
    }
    if not expected:
        raise SystemExit(f"No {mode} files in {manifest_path}")
    # GPU and Iris exports can live in separate subdirectories. Both
    # packages may have their own build metadata with identical filenames.
    files = {}
    for path in root.rglob("*"):
        key = path.name.lower()
        if key not in expected or not path.is_file():
            continue
        if key in files:
            raise SystemExit(f"Duplicate file: {key}")
        files[key] = path
    prefix = "deployed" if mode == "deployed" else "source"
    failures = []
    for name, record in expected.items():
        if name not in files:
            failures.append(f"{name} missing")
            continue
        data = files[name].read_bytes()
        if name.endswith((".cat", ".json")):
            ok = digest(data) == record[prefix + "_sha256"]
        elif name.endswith(".inf"):
            try:
                ok = (digest(data) == record[prefix + "_sha256"]
                      and inf_version(data) == record[prefix + "_driverver"])
            except ValueError as error:
                failures.append(f"{name} cannot be verified ({error})")
                continue
        else:
            try:
                ok = pe_digest(data, name) == record["pe_sha256"]
            except (ValueError, struct.error) as error:
                failures.append(f"{name} cannot be verified ({error})")
                continue
            if mode == "deployed":
                ok = ok and digest(data) == record["deployed_sha256"]
        if not ok:
            failures.append(f"{name} mismatch")
    if failures:
        raise SystemExit("\n".join(failures))
    print(f"PASS: {len(expected)} files verified in {root}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["sources", "deployed", "rebuilt"])
    parser.add_argument("directory", type=Path)
    parser.add_argument("--manifest", type=Path, default=MANIFEST,
                        help="Source and file manifest for this deployment")
    args = parser.parse_args()
    verify(args.directory, args.mode, args.manifest)
