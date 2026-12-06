"""The deploys keep the host's Caddyfile the repository's (owner, Dec 6,
2026: the P-384 certificate key change was merged, but only toc-web-proxy,
run once by hand, ever installed the Caddyfile. "If it doesn't do that on
its own then I want you to modify it to do that. This needs to be the only
thing I need to do to hit the chrome compatibility in march").

deploy/windows-vm/toc-caddy-sync, run against a fake caddy and systemctl:
nothing when unchanged or Caddy is not set up; a valid new file installed
with the old one kept and a graceful reload; an invalid one refused; one
Caddy will not reload put back. toc-deploy and toc-auto-deploy both call it.
"""
from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SYNC = ROOT / "deploy" / "windows-vm" / "toc-caddy-sync"

FAKE = """#!/bin/sh
echo "$(basename "$0") $*" >> "$CALLS"
case "$(basename "$0") $1" in
  "caddy validate") grep -q BROKEN "$3" && exit 1; exit 0 ;;
  "systemctl is-active") [ -f "$STATE/inactive" ] && exit 3; exit 0 ;;
  "systemctl reload") [ -f "$STATE/noreload" ] && grep -q NEW "$STATE/etc/Caddyfile" && exit 1; exit 0 ;;
esac
exit 0
"""


class CaddySyncTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        (self.dir / "etc").mkdir()
        (self.dir / "bin").mkdir()
        for name in ("caddy", "systemctl"):
            p = self.dir / "bin" / name
            p.write_text(FAKE, encoding="utf-8")
            p.chmod(0o755)
        self.live = self.dir / "etc" / "Caddyfile"
        self.live.write_text("OLD\n", encoding="utf-8")
        self.src = self.dir / "Caddyfile"
        self.calls = self.dir / "calls"

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def run_sync(self, text: str | None) -> subprocess.CompletedProcess:
        if text is not None:
            self.src.write_text(text, encoding="utf-8")
        env = dict(os.environ, CALLS=str(self.calls), STATE=str(self.dir),
                   TOC_CADDY_DIR=str(self.dir / "etc"),
                   TOC_CADDY=str(self.dir / "bin" / "caddy"),
                   TOC_SYSTEMCTL=str(self.dir / "bin" / "systemctl"),
                   PATH=f"{self.dir / 'bin'}:{os.environ['PATH']}")
        return subprocess.run(["sh", str(SYNC), str(self.src)], env=env, capture_output=True,
                              text=True, timeout=30)

    def called(self) -> str:
        return self.calls.read_text(encoding="utf-8") if self.calls.exists() else ""

    def test_a_new_valid_file_is_installed_and_reloaded(self) -> None:
        r = self.run_sync("NEW\n{\n\tkey_type p384\n}\n")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("key_type p384", self.live.read_text(encoding="utf-8"))
        self.assertEqual((self.dir / "etc" / "Caddyfile.previous").read_text(encoding="utf-8"),
                         "OLD\n")
        self.assertIn("caddy validate --config", self.called())
        self.assertIn("systemctl reload caddy", self.called())
        self.assertNotIn("restart", self.called())
        self.assertIn("caddy reloaded", r.stdout)

    def test_unchanged_does_nothing(self) -> None:
        r = self.run_sync("OLD\n")
        self.assertEqual(r.returncode, 0)
        self.assertNotIn("validate", self.called())
        self.assertNotIn("reload", self.called())
        self.assertFalse((self.dir / "etc" / "Caddyfile.previous").exists())

    def test_an_invalid_file_is_refused(self) -> None:
        r = self.run_sync("NEW BROKEN\n")
        self.assertEqual(r.returncode, 1)
        self.assertEqual(self.live.read_text(encoding="utf-8"), "OLD\n")
        self.assertNotIn("reload", self.called())
        self.assertIn("CADDYFILE REFUSED", r.stdout)

    def test_one_caddy_will_not_reload_is_put_back(self) -> None:
        (self.dir / "noreload").touch()
        r = self.run_sync("NEW\n")
        self.assertEqual(r.returncode, 1)
        self.assertEqual(self.live.read_text(encoding="utf-8"), "OLD\n")
        self.assertEqual(self.called().count("systemctl reload caddy"), 2)
        self.assertIn("previous one is back", r.stdout)

    def test_nothing_where_caddy_is_not_set_up(self) -> None:
        (self.dir / "inactive").touch()             # stopped by toc-web-proxy --rollback
        r = self.run_sync("NEW\n")
        self.assertEqual((r.returncode, self.live.read_text(encoding="utf-8")), (0, "OLD\n"))
        (self.dir / "inactive").unlink()
        self.live.unlink()                          # toc-web-proxy never ran
        r = self.run_sync("NEW\n")
        self.assertEqual(r.returncode, 0)
        self.assertFalse(self.live.exists())
        self.assertNotIn("reload", self.called())


class WiringTests(unittest.TestCase):
    def test_both_deploys_call_it(self) -> None:
        line = ('sh "$BUILD/deploy/windows-vm/toc-caddy-sync" '
                '"$BUILD/deploy/windows-vm/Caddyfile"')
        deploy = (ROOT / "deploy" / "windows-vm" / "toc-deploy").read_text(encoding="utf-8")
        auto = (ROOT / "deploy" / "windows-vm" / "toc-auto-deploy").read_text(encoding="utf-8")
        self.assertIn(line, deploy)
        self.assertLess(deploy.index("toc-install-units\" \"$BUILD"), deploy.index(line))
        self.assertIn(line, auto)
        # Under the deploy lock, from the build tree at the live commit
        # (before the fetch moves anything).
        self.assertLess(auto.index('if ! flock -w "${TOC_AUTO_DEPLOY_LOCK_WAIT:-30}" 9; then'), auto.index(line))
        self.assertLess(auto.index(line), auto.index('git -C "$BUILD" fetch --quiet origin main'))
        self.assertTrue(os.access(SYNC, os.X_OK))

    def test_the_caddyfile_asks_for_p384(self) -> None:
        caddy = (ROOT / "deploy" / "windows-vm" / "Caddyfile").read_text(encoding="utf-8")
        self.assertIn("key_type p384", caddy)


if __name__ == "__main__":
    unittest.main()
