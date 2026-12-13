import json
import os
import subprocess
import tempfile
import unittest


def run_sheaf(*args, env=None):
    exe = os.environ["SHEAF"]
    merged_env = os.environ.copy()
    # Explicitly strip DISPLAY/WAYLAND_DISPLAY to verify CLI runs headless.
    merged_env.pop("DISPLAY", None)
    merged_env.pop("WAYLAND_DISPLAY", None)
    if env:
        merged_env.update(env)
    return subprocess.run([exe, *args], capture_output=True, text=True, env=merged_env)


def make_test_png(path, width=200, height=120):
    # Minimal valid PNG via python + zlib so CLI tests need zero external packages.
    import struct
    import zlib

    raw = b"".join(b"\x00" + (b"\x30\x70\xc0" * width) for _ in range(height))

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


class SheafCliTests(unittest.TestCase):
    def test_version_and_help(self):
        res = run_sheaf("--version")
        self.assertEqual(res.returncode, 0, res.stderr)
        self.assertIn("sheaf", res.stdout)

        res = run_sheaf("--help")
        self.assertEqual(res.returncode, 0, res.stderr)
        self.assertIn("merge", res.stdout)
        self.assertIn("compress", res.stdout)

    def test_end_to_end_pdf_workflow(self):
        with tempfile.TemporaryDirectory() as tmp:
            img1 = os.path.join(tmp, "p1.png")
            img2 = os.path.join(tmp, "p2.png")
            img3 = os.path.join(tmp, "p3.png")
            make_test_png(img1, 300, 420)
            make_test_png(img2, 420, 300)
            make_test_png(img3, 300, 420)

            merged = os.path.join(tmp, "merged.pdf")
            res = run_sheaf("merge", img1, img2, img3, "-o", merged, "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            data = json.loads(res.stdout)
            self.assertEqual(data["pages"], 3)
            self.assertTrue(os.path.isfile(merged))

            # Inspect merged PDF.
            res = run_sheaf("info", merged, "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            info = json.loads(res.stdout)
            self.assertEqual(info["pageCount"], 3)
            self.assertEqual(info["pages"][0]["orientation"], "portrait")
            self.assertEqual(info["pages"][1]["orientation"], "landscape")

            # Extract & rotate page 1 to landscape.
            extracted = os.path.join(tmp, "extracted.pdf")
            res = run_sheaf("extract", merged, "--pages", "1r90,3", "-o", extracted, "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(json.loads(res.stdout)["pages"], 2)

            res = run_sheaf("info", extracted, "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            ex_info = json.loads(res.stdout)
            self.assertEqual(ex_info["pages"][0]["orientation"], "landscape")
            self.assertEqual(ex_info["pages"][1]["orientation"], "portrait")

            # Rotate specific page.
            rotated = os.path.join(tmp, "rotated.pdf")
            res = run_sheaf("rotate", merged, "--degrees", "90", "--pages", "1", "-o", rotated, "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(json.loads(res.stdout)["rotatedPages"], 1)

            # Split by ranges.
            split_dir = os.path.join(tmp, "split")
            res = run_sheaf("split", merged, "-o", split_dir, "--ranges", "1-2, 3", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            split_data = json.loads(res.stdout)
            self.assertEqual(split_data["count"], 2)
            self.assertEqual(split_data["files"][0]["pages"], 2)
            self.assertEqual(split_data["files"][1]["pages"], 1)

            # Compress via Ghostscript.
            compressed = os.path.join(tmp, "compressed.pdf")
            res = run_sheaf("compress", merged, "-o", compressed, "--preset", "screen", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            comp_data = json.loads(res.stdout)
            self.assertEqual(comp_data["pages"], 3)
            self.assertGreater(comp_data["afterBytes"], 0)

            # Render pages to PNG.
            render_dir = os.path.join(tmp, "rendered")
            res = run_sheaf("render", merged, "-o", render_dir, "--pages", "1,3", "--width", "320", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            render_data = json.loads(res.stdout)
            self.assertEqual(len(render_data["images"]), 2)
            for item in render_data["images"]:
                self.assertTrue(os.path.isfile(item["path"]))

            # Extract text & search commands succeed cleanly on valid PDFs.
            res = run_sheaf("text", merged, "--pages", "1", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(len(json.loads(res.stdout)["pages"]), 1)

            res = run_sheaf("search", merged, "anything", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertIn("matches", json.loads(res.stdout))

            # Sign with text, date, checkmark, and signature image; verify text is searchable.
            signed_pdf = os.path.join(tmp, "signed.pdf")
            res = run_sheaf("sign", merged, "-o", signed_pdf, "--text", "CLI Approved", "--page", "1", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(json.loads(res.stdout)["kind"], "text")

            res = run_sheaf("text", signed_pdf, "--pages", "1", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertIn("CLI Approved", json.loads(res.stdout)["pages"][0]["text"])

            res = run_sheaf("signatures", "--json")
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertIn("signatures", json.loads(res.stdout))

    def test_skill_print_and_install(self):
        res = run_sheaf("skill", "--json")
        self.assertEqual(res.returncode, 0, res.stderr)
        self.assertIn("sheaf merge", json.loads(res.stdout)["skill"])

        with tempfile.TemporaryDirectory() as fake_home:
            os.makedirs(os.path.join(fake_home, ".claude"), exist_ok=True)
            res = run_sheaf("skill", "install", "--json", env={"HOME": fake_home})
            self.assertEqual(res.returncode, 0, res.stderr)
            data = json.loads(res.stdout)
            self.assertTrue(os.path.isfile(data["installed"]))
            self.assertTrue(os.path.islink(data["linked"]))

    def test_error_exit_codes(self):
        res = run_sheaf("info", "/nonexistent/file.pdf")
        self.assertEqual(res.returncode, 1)
        self.assertTrue(res.stderr.strip())


if __name__ == "__main__":
    unittest.main()
