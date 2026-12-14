"""Exercise driver exports using in-memory fixtures and temporary directories."""

import json
import struct
import tempfile
import unittest
from pathlib import Path

from verify_uke_provenance import digest, inf_version, pe_digest, verify


class DriverExport(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.manifest = self.root / "manifest.json"
        self.gpu = self.root / "drivers/gpu"
        self.vpu = self.root / "drivers/vpu"
        for path in (self.gpu, self.vpu):
            path.mkdir(parents=True)
            (path / "pack-manifest.json").write_text("{}")
        self.icd = self.gpu / "Freedreno_ICD.x86.json"
        self.inf = self.vpu / "QcomIris.inf"
        self.cat = self.vpu / "QcomIris.cat"
        self.icd.write_bytes(b'{"file_format_version":"1.0.0"}')
        self.inf.write_bytes(b"[Version]\r\nDriverVer=12/14/2026,2.6.1.3\r\n")
        self.cat.write_bytes(b"catalog")
        files = {}
        for file in (self.icd, self.inf, self.cat):
            data = file.read_bytes()
            record = {"deployed_sha256": digest(data)}
            if file != self.cat:
                record["source_sha256"] = digest(data)
            if file == self.inf:
                record["source_driverver"] = record["deployed_driverver"] = inf_version(data)
            files[file.name.lower()] = record
        self.manifest.write_text(json.dumps({"files": files}))

    def check(self, mode):
        verify(self.root / "drivers", mode, self.manifest)

    def test_nested_exports_and_resigned_catalog(self):
        self.check("deployed")
        self.cat.write_bytes(b"rebuilt catalog")
        self.check("rebuilt")
        with self.assertRaisesRegex(SystemExit, "qcomiris.cat mismatch"):
            self.check("deployed")
        self.cat.unlink()
        self.check("rebuilt")
        with self.assertRaisesRegex(SystemExit, "qcomiris.cat missing"):
            self.check("deployed")

    def test_ambiguous_export(self):
        (self.vpu / self.icd.name.upper()).write_bytes(self.icd.read_bytes())
        with self.assertRaisesRegex(SystemExit, "Duplicate file: freedreno_icd.x86.json"):
            self.check("rebuilt")

    def test_modified_icd_and_inf(self):
        self.icd.write_bytes(b"{}")
        self.inf.write_bytes(b"DriverVer=12/14/2026,2.6.1.2\n")
        for mode in ("rebuilt", "deployed"):
            with self.assertRaises(SystemExit) as failure:
                self.check(mode)
            self.assertEqual(set(str(failure.exception).splitlines()), {
                "freedreno_icd.x86.json mismatch", "qcomiris.inf mismatch",
            })

    def test_flat_pe_and_signature(self):
        # PE32+ header, one section and a certificate table at the end.
        data = bytearray(1040)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 60, 128)
        struct.pack_into("<4sHH12xH", data, 128, b"PE\0\0", 0xAA64, 1, 240)
        opt = 128 + 24
        struct.pack_into("<H", data, opt, 0x20B)
        struct.pack_into("<I", data, opt + 60, 512)
        struct.pack_into("<II", data, opt + 112 + 32, 1024, 16)
        struct.pack_into("<III", data, opt + 240 + 12, 4096, 512, 512)
        name = "adreno732.sys"
        record = {"deployed_sha256": digest(data), "pe_sha256": pe_digest(data, name)}
        self.manifest.write_text(json.dumps({"files": {name: record}}))
        target = self.root / "drivers" / name
        target.write_bytes(data)
        self.check("deployed")
        data[-1] ^= 1
        target.write_bytes(data)
        self.check("rebuilt")
        with self.assertRaisesRegex(SystemExit, "adreno732.sys mismatch"):
            self.check("deployed")
        data[512] ^= 1
        target.write_bytes(data)
        with self.assertRaisesRegex(SystemExit, "adreno732.sys mismatch"):
            self.check("rebuilt")


if __name__ == "__main__":
    unittest.main()
