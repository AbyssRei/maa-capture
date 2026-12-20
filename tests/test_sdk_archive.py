"""Exercise the SDK archive gate without a native build or installed SDK tools."""
import io
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest


VERIFY = Path(__file__).resolve().parents[1] / "scripts" / "verify-sdk.py"
CSHARP_TEST = "bindings/csharp/test/TestProgram.cs"
RUST_PROBE = "bindings/rust/tests/binding_mask.rs"
FIXTURE = "tests/binding_mask/fixture.cpp"


class SDKArchiveTests(unittest.TestCase):
    def verify_archive(self, files):
        with tempfile.TemporaryDirectory(prefix="maa-sdk-archive-test-") as folder:
            asset = Path(folder) / "maa-capture-v4.0.0-linux-x64.tar.gz"
            with tarfile.open(asset, "w:gz") as archive:
                for path, data in files.items():
                    member = tarfile.TarInfo(f"maa-capture/{path}")
                    member.size = len(data)
                    archive.addfile(member, io.BytesIO(data))
            # No manifest: reaching the existing native verifier is the success
            # condition for the archive gate, with no build tools required.
            return subprocess.run(
                [sys.executable, "-B", str(VERIFY), folder, "--platform", "linux-x64"],
                capture_output=True, text=True, check=False,
            )

    def test_clean_archive_preserves_existing_binding_tests_and_documentation(self):
        result = self.verify_archive({
            CSHARP_TEST: b"// ordinary protection status tests\n",
            "bindings/rust/tests/callback_operations.rs": b"// ordinary callback tests\n",
            "docs/D03_MASK_VALIDATION.md": b'`tests/binding_mask` and `"--mask-fixture"`\n',
        })
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("SDK build manifest is missing", result.stderr)
        self.assertNotIn("test-only binding mask fixtures", result.stderr)

    def test_leaks_are_rejected_before_native_verification(self):
        cases = (
            (FIXTURE, b"// test-only native fixture\n", "tests/binding_mask"),
            (RUST_PROBE, b"// independent Cargo test\n", RUST_PROBE),
            (CSHARP_TEST, b'if (args[0] == "--mask-fixture") Probe();\n',
             f"{CSHARP_TEST} (--mask-fixture)"),
        )
        for path, data, diagnostic in cases:
            with self.subTest(path=path):
                result = self.verify_archive({path: data})
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("SDK contains test-only binding mask fixtures: " + diagnostic, result.stderr)
                self.assertNotIn("SDK build manifest is missing", result.stderr)


if __name__ == "__main__":
    unittest.main()
