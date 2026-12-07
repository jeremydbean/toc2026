"""Stubbed host-tooling tests for the TLS player port (Phase 2).

Exercises deploy/windows-vm/toc-tls.conf, toc-tls-cert-sync, toc-tls-setup,
toc-tls-check, and toc-game-probe --tls against stubbed host commands
(openssl, nginx, systemctl, ss) and a local Python TLS server, matching the
style of tests/test_deploy_install.py and tests/test_web_proxy.py.
"""
from __future__ import annotations

import datetime
import os
import pathlib
import re
import shutil
import socket
import ssl
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
VM = ROOT / "deploy" / "windows-vm"
TLS_CONF = VM / "toc-tls.conf"
CERT_SYNC = VM / "toc-tls-cert-sync"
TLS_CHECK = VM / "toc-tls-check"
TLS_SETUP = VM / "toc-tls-setup"
GAME_PROBE = VM / "toc-game-probe"

IAC, SB, SE, DO, MSSP = 255, 250, 240, 253, 70


class TlsConfigTemplateTests(unittest.TestCase):
    def test_nginx_stream_config_directives(self) -> None:
        text = TLS_CONF.read_text(encoding="utf-8")
        self.assertIn("stream {", text)
        self.assertRegex(text, r"listen\s+9443\s+ssl\s+so_keepalive=120s:30s:4;")
        # Never put proxy_protocol on listen (that expects PROXY from Mudlet!).
        self.assertNotRegex(text, r"listen\s+9443[^;]*proxy_protocol")
        self.assertRegex(text, r"proxy_protocol\s+on;")
        self.assertRegex(text, r"proxy_bind\s+127\.0\.0\.2;")
        self.assertRegex(text, r"proxy_pass\s+127\.0\.0\.1:9002;")
        self.assertRegex(text, r"ssl_protocols\s+TLSv1\.2\s+TLSv1\.3;")
        self.assertRegex(text, r"ssl_session_tickets\s+off;")
        self.assertIn("/etc/nginx/toc-tls/current/fullchain.pem", text)
        self.assertIn("/etc/nginx/toc-tls/current/privkey.pem", text)

    def test_timers_and_services_point_to_installed_paths(self) -> None:
        for unit in ("toc-tls-cert-sync", "toc-tls-check"):
            svc = (VM / f"{unit}.service").read_text(encoding="utf-8")
            tmr = (VM / f"{unit}.timer").read_text(encoding="utf-8")
            self.assertIn(f"ExecStart=/usr/local/sbin/{unit}", svc)
            self.assertIn("OnCalendar=", tmr)
            self.assertIn("Persistent=true", tmr)


class CertSyncStubTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.bin_dir = self.tmp / "bin"
        self.bin_dir.mkdir()
        self.tls_dir = self.tmp / "toc-tls"
        self.caddy_dir = self.tmp / "caddy"
        self.caddy_dir.mkdir()
        self.queue = self.tmp / "webadmin.queue"
        self.queue.write_text("", encoding="ascii")
        self.log = self.tmp / "calls.log"
        self.log.write_text("", encoding="utf-8")
        self.served_fp_file = self.tmp / "served.fp"

        self._write_stub("openssl", r"""#!/bin/sh
echo "openssl $*" >> "$STUB_LOG"
case "$1" in
    x509)
        in_file=""
        prev=""
        want_fp=0
        want_pub=0
        want_end=0
        want_checkend=0
        want_checkhost=0
        for a in "$@"; do
            if [ "$prev" = "-in" ]; then in_file=$a; fi
            [ "$a" = "-fingerprint" ] && want_fp=1
            [ "$a" = "-pubkey" ] && want_pub=1
            [ "$a" = "-enddate" ] && want_end=1
            [ "$a" = "-checkend" ] && want_checkend=1
            [ "$a" = "-checkhost" ] && want_checkhost=1
            prev=$a
        done
        if [ -n "$in_file" ]; then
            content=$(cat "$in_file")
        else
            content=$(cat)
        fi
        if [ "$want_checkend" = 1 ]; then
            case "$content" in *EXPIRED*) exit 1 ;; esac
            exit 0
        fi
        if [ "$want_checkhost" = 1 ]; then
            case "$content" in *WRONGHOST*) exit 1 ;; esac
            exit 0
        fi
        if [ "$want_pub" = 1 ]; then
            printf '%s\n' "$content" | grep "^PUB="
            exit 0
        fi
        if [ "$want_end" = 1 ]; then
            printf 'notAfter=Jun 01 00:00:00 2027 GMT\n'
            exit 0
        fi
        if [ "$want_fp" = 1 ]; then
            printf '%s\n' "$content" | grep "^SHA256 Fingerprint="
            exit 0
        fi
        exit 0
        ;;
    pkey)
        in_file=""
        prev=""
        for a in "$@"; do
            if [ "$prev" = "-in" ]; then in_file=$a; fi
            prev=$a
        done
        grep "^PUB=" "$in_file"
        exit 0
        ;;
    s_client)
        if [ -n "${STUB_SERVED_FP:-}" ]; then
            printf 'SHA256 Fingerprint=%s\n' "$STUB_SERVED_FP"
        elif [ -f "$STUB_SERVED_FP_FILE" ]; then
            cat "$STUB_SERVED_FP_FILE"
        fi
        exit "${STUB_SCLIENT_RC:-0}"
        ;;
esac
exit 0
""")
        self._write_stub("nginx", r"""#!/bin/sh
echo "nginx $*" >> "$STUB_LOG"
exit "${STUB_NGINX_T:-0}"
""")
        self._write_stub("systemctl", r"""#!/bin/sh
echo "systemctl $*" >> "$STUB_LOG"
if [ "$1" = "reload" ] && [ "$2" = "nginx" ]; then
    if [ "${STUB_RELOAD_RC:-0}" != 0 ]; then
        exit "$STUB_RELOAD_RC"
    fi
    if [ -r "$TOC_TLS_DIR/current/fullchain.pem" ]; then
        grep "^SHA256 Fingerprint=" "$TOC_TLS_DIR/current/fullchain.pem" > "$STUB_SERVED_FP_FILE"
    fi
fi
exit 0
""")

    def _write_stub(self, name: str, body: str) -> None:
        p = self.bin_dir / name
        p.write_text(body, encoding="utf-8")
        p.chmod(p.stat().st_mode | stat.S_IEXEC)

    def _write_pair(self, fp: str, pub: str = "KEY1", key_pub: str | None = None, extra: str = "") -> None:
        (self.caddy_dir / "timesofchaos.com.crt").write_text(
            f"SHA256 Fingerprint={fp}\nPUB={pub}\n{extra}", encoding="utf-8"
        )
        (self.caddy_dir / "timesofchaos.com.key").write_text(
            f"PUB={key_pub or pub}\nSECRET_PRIVATE_KEY_MATERIAL\n", encoding="utf-8"
        )

    def _run_sync(self, *args: str, **extra_env: str) -> subprocess.CompletedProcess[str]:
        env = dict(
            os.environ,
            PATH=f"{self.bin_dir}:{os.environ['PATH']}",
            TOC_TLS_CADDY_CERT=str(self.caddy_dir / "timesofchaos.com.crt"),
            TOC_TLS_CADDY_KEY=str(self.caddy_dir / "timesofchaos.com.key"),
            TOC_TLS_DIR=str(self.tls_dir),
            TOC_TLS_LOCK=str(self.tmp / "tls.lock"),
            QUEUE=str(self.queue),
            STUB_LOG=str(self.log),
            STUB_SERVED_FP_FILE=str(self.served_fp_file),
            **extra_env,
        )
        return subprocess.run(["sh", str(CERT_SYNC), *args], env=env, capture_output=True, text=True, timeout=30)

    def test_three_renewals_retention_noop_and_permissions(self) -> None:
        releases = []
        for idx in range(1, 5):
            self._write_pair(f"AA:0{idx}", pub=f"KEY{idx}")
            r = self._run_sync()
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertNotIn("SECRET_PRIVATE_KEY_MATERIAL", r.stdout + r.stderr)
            cur = os.readlink(self.tls_dir / "current")
            releases.append(cur)
            if idx >= 2:
                prev = os.readlink(self.tls_dir / "previous")
                self.assertEqual(prev, releases[-2])
            # Private key and cert must be mode 0600, directory 0700
            self.assertEqual(stat.S_IMODE((self.tls_dir / cur / "privkey.pem").stat().st_mode), 0o600)
            self.assertEqual(stat.S_IMODE((self.tls_dir / cur / "fullchain.pem").stat().st_mode), 0o600)
            time.sleep(0.05)

        # Retention keeps 3 newest (plus current/previous), deleting release #1
        remaining = sorted(p.name for p in self.tls_dir.iterdir() if p.is_dir() and not p.is_symlink())
        self.assertEqual(len(remaining), 3, remaining)
        self.assertNotIn(releases[0], remaining)
        self.assertIn(releases[-1], remaining)
        self.assertIn(releases[-2], remaining)

        # Unchanged fingerprint is a no-op (no nginx reload)
        self.log.write_text("", encoding="utf-8")
        r_noop = self._run_sync()
        self.assertEqual(r_noop.returncode, 0, r_noop.stdout + r_noop.stderr)
        self.assertIn("unchanged", r_noop.stdout)
        self.assertNotIn("systemctl reload", self.log.read_text(encoding="utf-8"))

    def test_rollbacks_on_mismatch_nginx_t_reload_and_served_fp(self) -> None:
        self._write_pair("BB:01", pub="KEY1")
        self.assertEqual(self._run_sync().returncode, 0)
        good_rel = os.readlink(self.tls_dir / "current")

        # Key mismatch refused before touching current
        self._write_pair("BB:02", pub="KEY2", key_pub="WRONGKEY")
        r_key = self._run_sync()
        self.assertNotEqual(r_key.returncode, 0)
        self.assertEqual(os.readlink(self.tls_dir / "current"), good_rel)

        # Failed nginx -t rolls current back to good_rel
        self._write_pair("BB:03", pub="KEY3")
        r_nt = self._run_sync(STUB_NGINX_T="1")
        self.assertNotEqual(r_nt.returncode, 0)
        self.assertEqual(os.readlink(self.tls_dir / "current"), good_rel)

        # Failed systemctl reload rolls current back to good_rel
        self._write_pair("BB:04", pub="KEY4")
        r_rel = self._run_sync(STUB_RELOAD_RC="1")
        self.assertNotEqual(r_rel.returncode, 0)
        self.assertEqual(os.readlink(self.tls_dir / "current"), good_rel)

        # Served fingerprint mismatch rolls current back and alerts WIZINFO
        self._write_pair("BB:05", pub="KEY5")
        r_fp = self._run_sync(STUB_SERVED_FP="DE:AD:BE:EF")
        self.assertNotEqual(r_fp.returncode, 0)
        self.assertEqual(os.readlink(self.tls_dir / "current"), good_rel)
        q = self.queue.read_text(encoding="ascii")
        self.assertIn("wizinfo|60|", q)
        self.assertNotIn("announce|", q.lower())

    def test_interrupted_leftovers_cleaned_and_broken_current_repaired(self) -> None:
        self._write_pair("CC:01", pub="KEY1")
        self.assertEqual(self._run_sync().returncode, 0)
        r1 = os.readlink(self.tls_dir / "current")

        self._write_pair("CC:02", pub="KEY2")
        self.assertEqual(self._run_sync().returncode, 0)

        # Simulate interrupted run: stray .partial dir, stray .tmp link, and broken current
        (self.tls_dir / "r20261207T000000Z-99.partial").mkdir()
        os.symlink("bogus", self.tls_dir / "current.tmp.999")
        (self.tls_dir / "current").unlink()
        os.symlink("r-missing-dir", self.tls_dir / "current")

        # Next run repairs current back to previous (r1), cleans leftovers, and publishes CC:02 cleanly
        res = self._run_sync()
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        self.assertFalse((self.tls_dir / "r20261207T000000Z-99.partial").exists())
        self.assertFalse((self.tls_dir / "current.tmp.999").is_symlink())
        self.assertTrue((self.tls_dir / "current" / "fullchain.pem").is_file())
        self.assertEqual(os.readlink(self.tls_dir / "previous"), r1)

    def test_concurrent_runs_serialize_cleanly(self) -> None:
        self._write_pair("DD:01", pub="KEY1")
        env = dict(
            os.environ,
            PATH=f"{self.bin_dir}:{os.environ['PATH']}",
            TOC_TLS_CADDY_CERT=str(self.caddy_dir / "timesofchaos.com.crt"),
            TOC_TLS_CADDY_KEY=str(self.caddy_dir / "timesofchaos.com.key"),
            TOC_TLS_DIR=str(self.tls_dir),
            TOC_TLS_LOCK=str(self.tmp / "tls.lock"),
            QUEUE=str(self.queue),
            STUB_LOG=str(self.log),
            STUB_SERVED_FP_FILE=str(self.served_fp_file),
        )
        p1 = subprocess.Popen(["sh", str(CERT_SYNC)], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        p2 = subprocess.Popen(["sh", str(CERT_SYNC)], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        out1, err1 = p1.communicate(timeout=30)
        out2, err2 = p2.communicate(timeout=30)
        self.assertEqual(p1.returncode, 0, out1 + err1)
        self.assertEqual(p2.returncode, 0, out2 + err2)
        # Exactly one published and the second saw "unchanged" once it got the lock.
        combined = [out1.strip(), out2.strip()]
        self.assertTrue(any("published " in o for o in combined), combined)
        self.assertTrue(any("unchanged" in o for o in combined), combined)


class TlsSetupStubTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.bin_dir = self.tmp / "bin"
        self.bin_dir.mkdir()
        self.build = self.tmp / "build"
        (self.build / "deploy" / "windows-vm").mkdir(parents=True)
        for name in (
            "toc-tls.conf", "toc-tls-cert-sync", "toc-tls-check", "toc-game-probe",
            "toc-tls-cert-sync.service", "toc-tls-cert-sync.timer",
            "toc-tls-check.service", "toc-tls-check.timer", "toc-tls-setup",
        ):
            shutil.copy(VM / name, self.build / "deploy" / "windows-vm" / name)
        self.nginx_dir = self.tmp / "etc" / "nginx"
        self.nginx_dir.mkdir(parents=True)
        (self.nginx_dir / "sites-enabled").mkdir()
        (self.nginx_dir / "sites-available").mkdir()
        (self.nginx_dir / "sites-available" / "default").write_text("server { listen 80; }\n", encoding="utf-8")
        os.symlink(str(self.nginx_dir / "sites-available" / "default"), self.nginx_dir / "sites-enabled" / "default")
        self.nginx_conf = self.nginx_dir / "nginx.conf"
        self.orig_nginx_conf = (
            "user www-data;\n"
            "include /etc/nginx/modules-enabled/*.conf;\n"
            "events { worker_connections 768; }\n"
            "http { include /etc/nginx/conf.d/*.conf; }\n"
        )
        self.nginx_conf.write_text(self.orig_nginx_conf, encoding="utf-8")
        self.caddy_dir = self.tmp / "caddy"
        self.caddy_dir.mkdir()
        (self.caddy_dir / "timesofchaos.com.crt").write_text(
            "SHA256 Fingerprint=11:22\nPUB=KEY1\n", encoding="utf-8"
        )
        (self.caddy_dir / "timesofchaos.com.key").write_text("PUB=KEY1\n", encoding="utf-8")
        self.log = self.tmp / "calls.log"
        self.log.write_text("", encoding="utf-8")

        self._write_stub("nginx", r"""#!/bin/sh
echo "nginx $*" >> "$STUB_LOG"
case "$1" in
    -V)
        printf 'nginx version: nginx/1.24.0\nconfigure arguments: --with-stream=dynamic --with-stream_ssl_module\n' >&2
        exit 0 ;;
    -T)
        printf '%s' "${STUB_NGINX_DUMP:-}"
        exit 0 ;;
    -t)
        exit "${STUB_NGINX_T:-0}" ;;
esac
exit 0
""")
        self._write_stub("ss", r"""#!/bin/sh
printf '%s' "${STUB_SS_OUT:-}"
exit 0
""")
        self._write_stub("systemctl", r"""#!/bin/sh
echo "systemctl $*" >> "$STUB_LOG"
if [ "$1" = "is-active" ]; then
    exit "${STUB_NGINX_ACTIVE:-1}"
fi
exit 0
""")
        self._write_stub("openssl", r"""#!/bin/sh
case "$1" in
    x509)
        in_file=""; prev=""
        for a in "$@"; do
            [ "$prev" = "-in" ] && in_file=$a
            prev=$a
        done
        case "$*" in
            *-fingerprint*) grep "^SHA256 Fingerprint=" "$in_file" ;;
            *-pubkey*) grep "^PUB=" "$in_file" ;;
            *-enddate*) echo "notAfter=Jun 01 00:00:00 2027 GMT" ;;
        esac
        exit 0 ;;
    pkey)
        in_file=""; prev=""
        for a in "$@"; do
            [ "$prev" = "-in" ] && in_file=$a
            prev=$a
        done
        grep "^PUB=" "$in_file"
        exit 0 ;;
esac
exit 0
""")

    def _write_stub(self, name: str, body: str) -> None:
        p = self.bin_dir / name
        p.write_text(body, encoding="utf-8")
        p.chmod(p.stat().st_mode | stat.S_IEXEC)

    def _run_setup(self, *args: str, **extra_env: str) -> subprocess.CompletedProcess[str]:
        env = dict(
            os.environ,
            PATH=f"{self.bin_dir}:{os.environ['PATH']}",
            BUILD=str(self.build),
            TOC_NGINX_DIR=str(self.nginx_dir),
            TOC_NGINX_CONF=str(self.nginx_conf),
            TOC_STREAM_DIR=str(self.nginx_dir / "toc-stream.d"),
            TOC_TLS_DIR=str(self.nginx_dir / "toc-tls"),
            TOC_SBIN_DIR=str(self.tmp / "sbin"),
            TOC_UNIT_DIR=str(self.tmp / "systemd"),
            TOC_TLS_STATE=str(self.tmp / "state"),
            TOC_TLS_ENABLED=str(self.tmp / "etc" / "toc" / "tls.enabled"),
            TOC_TLS_LOCK=str(self.tmp / "tls.lock"),
            TOC_TLS_CADDY_CERT=str(self.caddy_dir / "timesofchaos.com.crt"),
            TOC_TLS_CADDY_KEY=str(self.caddy_dir / "timesofchaos.com.key"),
            TOC_TLS_SETUP_ANY_USER="1",
            STUB_LOG=str(self.log),
            **extra_env,
        )
        return subprocess.run(["sh", str(TLS_SETUP), *args], env=env, capture_output=True, text=True, timeout=30)

    def test_dry_run_changes_nothing(self) -> None:
        r = self._run_setup("--dry-run")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("dry run: nothing was changed", r.stdout)
        self.assertEqual(self.nginx_conf.read_text(encoding="utf-8"), self.orig_nginx_conf)
        self.assertFalse((self.nginx_dir / "toc-stream.d" / "toc-tls.conf").exists())

    def test_refuses_existing_stream_block_or_busy_ports_or_failed_nginx_t(self) -> None:
        # Unrelated stream block refused
        r_stream = self._run_setup(
            STUB_NGINX_DUMP="# configuration file /etc/nginx/nginx.conf:\nstream {\n  server {}\n}\n"
        )
        self.assertNotEqual(r_stream.returncode, 0)
        self.assertIn("stream {}", r_stream.stdout + r_stream.stderr)

        # Busy port 9443 (non-nginx) refused
        r_9443 = self._run_setup(
            STUB_SS_OUT='LISTEN 0 128 0.0.0.0:9443 0.0.0.0:* users:(("caddy",pid=1,fd=7))\n'
        )
        self.assertNotEqual(r_9443.returncode, 0)
        self.assertIn("9443", r_9443.stdout + r_9443.stderr)

        # Busy port 9002 (non-merc) refused
        r_9002 = self._run_setup(
            STUB_SS_OUT='LISTEN 0 128 127.0.0.1:9002 0.0.0.0:* users:(("python3",pid=2,fd=8))\n'
        )
        self.assertNotEqual(r_9002.returncode, 0)
        self.assertIn("9002", r_9002.stdout + r_9002.stderr)

        # Failed staged nginx -t leaves nginx.conf completely untouched
        r_bad = self._run_setup(STUB_NGINX_T="1")
        self.assertNotEqual(r_bad.returncode, 0)
        self.assertEqual(self.nginx_conf.read_text(encoding="utf-8"), self.orig_nginx_conf)
        self.assertFalse((self.nginx_dir / "toc-stream.d" / "toc-tls.conf").exists())

    def test_apply_is_idempotent_and_rollback_restores_everything(self) -> None:
        r1 = self._run_setup("--disable-default-site")
        self.assertEqual(r1.returncode, 0, r1.stdout + r1.stderr)
        conf_after = self.nginx_conf.read_text(encoding="utf-8")
        inc = f"include {self.nginx_dir / 'toc-stream.d'}/*.conf;"
        self.assertEqual(conf_after.count(inc), 1)
        # Main level: must appear BEFORE http {
        self.assertLess(conf_after.index(inc), conf_after.index("http {"))
        self.assertTrue((self.nginx_dir / "toc-stream.d" / "toc-tls.conf").is_file())
        self.assertTrue((self.nginx_dir / "toc-tls" / "current" / "fullchain.pem").is_file())
        self.assertFalse((self.nginx_dir / "sites-enabled" / "default").is_symlink())
        calls = self.log.read_text(encoding="utf-8")
        self.assertLess(calls.index("nginx -t -c"), calls.index("systemctl start nginx"))
        self.assertIn("systemctl enable --now toc-tls-cert-sync.timer toc-tls-check.timer", calls)

        # Re-run is idempotent: no duplicate include line, reloads active nginx
        self.log.write_text("", encoding="utf-8")
        r2 = self._run_setup(STUB_NGINX_ACTIVE="0")
        self.assertEqual(r2.returncode, 0, r2.stdout + r2.stderr)
        self.assertEqual(self.nginx_conf.read_text(encoding="utf-8").count(inc), 1)
        self.assertIn("systemctl reload nginx", self.log.read_text(encoding="utf-8"))

        # Rollback restores nginx.conf, default site symlink, removes toc-tls.conf
        r_rb = self._run_setup("--rollback", STUB_NGINX_ACTIVE="0")
        self.assertEqual(r_rb.returncode, 0, r_rb.stdout + r_rb.stderr)
        self.assertEqual(self.nginx_conf.read_text(encoding="utf-8"), self.orig_nginx_conf)
        self.assertFalse((self.nginx_dir / "toc-stream.d" / "toc-tls.conf").exists())
        self.assertTrue((self.nginx_dir / "sites-enabled" / "default").is_symlink())


class TlsCheckStubTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.bin_dir = self.tmp / "bin"
        self.bin_dir.mkdir()
        self.marker = self.tmp / "toc-tls.status"
        self.queue = self.tmp / "webadmin.queue"
        self.queue.write_text("", encoding="ascii")

        self._write_stub("openssl", r"""#!/bin/sh
case "$1" in
    s_client)
        [ "${STUB_TLS_OK:-1}" = 1 ] || exit 1
        printf 'CERT\n'
        exit 0 ;;
    x509)
        cat >/dev/null
        printf 'notBefore=%s\nnotAfter=%s\n' "$STUB_NB" "$STUB_NA"
        exit 0 ;;
esac
exit 0
""")
        self._write_stub("toc-game-probe", r"""#!/bin/sh
printf '%s\n' "${STUB_PROBE:-2}"
exit 0
""")

    def _write_stub(self, name: str, body: str) -> None:
        p = self.bin_dir / name
        p.write_text(body, encoding="utf-8")
        p.chmod(p.stat().st_mode | stat.S_IEXEC)

    def _fmt(self, dt: datetime.datetime) -> str:
        return dt.strftime("%b %d %H:%M:%S %Y GMT")

    def _run_check(self, days_ago: int, days_left: int, **extra_env: str) -> subprocess.CompletedProcess[str]:
        now = datetime.datetime.now(datetime.timezone.utc)
        env = dict(
            os.environ,
            PATH=f"{self.bin_dir}:{os.environ['PATH']}",
            TOC_TLS_MARKER=str(self.marker),
            TOC_GAME_PROBE=str(self.bin_dir / "toc-game-probe"),
            QUEUE=str(self.queue),
            STUB_NB=self._fmt(now - datetime.timedelta(days=days_ago)),
            STUB_NA=self._fmt(now + datetime.timedelta(days=days_left)),
            **extra_env,
        )
        return subprocess.run(["sh", str(TLS_CHECK)], env=env, capture_output=True, text=True, timeout=30)

    def test_healthy_warning_critical_and_probe_failure(self) -> None:
        # Healthy: 60/90 days remaining (> 1/3) and probe returns 3
        r_ok = self._run_check(30, 60, STUB_PROBE="3")
        self.assertEqual(r_ok.returncode, 0, r_ok.stdout + r_ok.stderr)
        self.assertTrue(self.marker.read_text(encoding="utf-8").startswith("ok "))
        self.assertEqual(self.queue.read_text(encoding="ascii"), "")

        # Warning: 25/90 days remaining (< 1/3, >= 1/6) -> fails and sends wizinfo
        r_warn = self._run_check(65, 25, STUB_PROBE="1")
        self.assertNotEqual(r_warn.returncode, 0)
        self.assertIn("warning", r_warn.stderr.lower())
        self.assertIn("wizinfo|60|", self.queue.read_text(encoding="ascii"))

        # Critical: 10/90 days remaining (< 1/6)
        r_crit = self._run_check(80, 10, STUB_PROBE="1")
        self.assertNotEqual(r_crit.returncode, 0)
        self.assertIn("critical", r_crit.stderr.lower())

        # Healthy cert, but MSSP probe returns unknown -> fails
        r_probe = self._run_check(30, 60, STUB_PROBE="unknown")
        self.assertNotEqual(r_probe.returncode, 0)
        self.assertIn("unknown", r_probe.stderr)

        # TLS verify failure -> fails
        r_tls = self._run_check(30, 60, STUB_TLS_OK="0", STUB_PROBE="2")
        self.assertNotEqual(r_tls.returncode, 0)
        self.assertIn("verification failed", r_tls.stderr.lower())


@unittest.skipUnless(shutil.which("openssl"), "needs openssl for ephemeral test cert")
class GameProbeTlsTests(unittest.TestCase):
    def test_probe_tls_verifies_cert_and_reads_mssp_players(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tdir = pathlib.Path(tmp)
            cert = tdir / "cert.pem"
            key = tdir / "key.pem"
            gen = subprocess.run(
                [
                    "openssl", "req", "-x509", "-newkey", "rsa:2048",
                    "-keyout", str(key), "-out", str(cert),
                    "-days", "2", "-nodes",
                    "-subj", "/CN=timesofchaos.com",
                    "-addext", "subjectAltName=DNS:timesofchaos.com",
                ],
                capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(gen.returncode, 0, gen.stderr)

            srv_ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            srv_ctx.load_cert_chain(certfile=str(cert), keyfile=str(key))

            listen_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            listen_sock.bind(("127.0.0.1", 0))
            port = listen_sock.getsockname()[1]
            listen_sock.listen(4)
            listen_sock.settimeout(0.2)
            stop = threading.Event()

            def serve() -> None:
                while not stop.is_set():
                    try:
                        conn, _ = listen_sock.accept()
                    except socket.timeout:
                        continue
                    except OSError:
                        break
                    try:
                        with srv_ctx.wrap_socket(conn, server_side=True) as tls:
                            tls.settimeout(3.0)
                            data = tls.recv(1024)
                            if bytes([IAC, DO, MSSP]) in data:
                                reply = (
                                    bytes([IAC, SB, MSSP])
                                    + b"\x01PLAYERS\x027\x01MORTALS\x025"
                                    + bytes([IAC, SE])
                                )
                                tls.sendall(reply)
                    except OSError:
                        pass

            t = threading.Thread(target=serve, daemon=True)
            t.start()
            try:
                # Verified TLS with matching CA + SNI -> returns PLAYERS (7)
                ok = subprocess.run(
                    [sys.executable, str(GAME_PROBE), "--tls", "--sni", "timesofchaos.com",
                     "--cafile", str(cert), "127.0.0.1", str(port)],
                    capture_output=True, text=True, timeout=15,
                )
                self.assertEqual(ok.returncode, 0)
                self.assertEqual(ok.stdout.strip(), "7")

                # Wrong SNI fails hostname verification -> "unknown" (never a count)
                bad_sni = subprocess.run(
                    [sys.executable, str(GAME_PROBE), "--tls", "--sni", "wrong.example",
                     "--cafile", str(cert), "127.0.0.1", str(port)],
                    capture_output=True, text=True, timeout=15,
                )
                self.assertEqual(bad_sni.stdout.strip(), "unknown")

                # Untrusted cert (no --cafile) fails verification -> "unknown"
                untrusted = subprocess.run(
                    [sys.executable, str(GAME_PROBE), "--tls", "--sni", "timesofchaos.com",
                     "127.0.0.1", str(port)],
                    capture_output=True, text=True, timeout=15,
                )
                self.assertEqual(untrusted.stdout.strip(), "unknown")
            finally:
                stop.set()
                listen_sock.close()
                t.join(timeout=2)

            # Closed port -> "down"
            down = subprocess.run(
                [sys.executable, str(GAME_PROBE), "--tls", "127.0.0.1", str(port)],
                capture_output=True, text=True, timeout=15,
            )
            self.assertEqual(down.stdout.strip(), "down")


if __name__ == "__main__":
    unittest.main()
