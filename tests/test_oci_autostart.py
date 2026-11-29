"""tools/oci_autostart.py and its workflow (owner, 2026-11-29).

Oracle stopped the instance and the game was down seven hours. A job
every fifteen minutes starts it again if, and only if, the website does
not answer and Oracle says the instance is STOPPED. No Oracle SDK or
credentials here: a stand-in client and a local web server.
"""
from __future__ import annotations

import http.server
import os
import subprocess
import sys
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import oci_autostart  # noqa: E402


class FakeClient:
    def __init__(self, state: str, refuse: bool = False, unreadable: bool = False) -> None:
        self.state, self.refuse, self.unreadable = state, refuse, unreadable
        self.actions: list[tuple[str, str]] = []

    def get_instance(self, instance_id: str):
        if self.unreadable:
            raise RuntimeError("network")
        return SimpleNamespace(data=SimpleNamespace(lifecycle_state=self.state))

    def instance_action(self, instance_id: str, action: str):
        if self.refuse:
            err = RuntimeError("throttled")
            err.status, err.code, err.message = 429, "TooManyRequests", "Too many requests for the tenant"
            raise err
        self.actions.append((instance_id, action))


class DecisionTests(unittest.TestCase):
    def run_check(self, client):
        said: list[str] = []
        return oci_autostart.check(client, "ocid1.instance.test", said.append), said

    def test_a_stopped_instance_is_started_and_the_run_fails_to_tell(self) -> None:
        client = FakeClient("STOPPED")
        code, said = self.run_check(client)
        self.assertEqual(client.actions, [("ocid1.instance.test", "START")])
        self.assertEqual(code, 1, "marked failed so GitHub emails the owner")
        self.assertIn("has been started", said[-1])

    def test_anything_but_stopped_is_left_alone(self) -> None:
        for state in ("RUNNING", "STARTING", "STOPPING", "PROVISIONING"):
            with self.subTest(state=state):
                client = FakeClient(state)
                code, _ = self.run_check(client)
                self.assertEqual((code, client.actions), (0, []))

    def test_a_refused_start_or_an_unreadable_state_fails_and_retries_next_run(self) -> None:
        code, said = self.run_check(FakeClient("STOPPED", refuse=True))
        self.assertEqual(code, 1)
        self.assertIn("429 TooManyRequests", said[-1])
        code, said = self.run_check(FakeClient("STOPPED", unreadable=True))
        self.assertEqual(code, 1)
        self.assertIn("could not read", said[-1])


class ProbeTests(unittest.TestCase):
    def serve(self, status: int) -> str:
        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):  # noqa: N802
                self.send_response(status)
                self.end_headers()

            def log_message(self, *args):
                pass

        server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.shutdown)
        return f"http://127.0.0.1:{server.server_port}/"

    def test_any_answer_is_up_and_silence_is_down(self) -> None:
        self.assertTrue(oci_autostart.site_answers(self.serve(200)))
        self.assertTrue(oci_autostart.site_answers(self.serve(503)), "degraded is still on")
        self.assertFalse(oci_autostart.site_answers("http://127.0.0.1:9/", timeout=2))

    def test_not_set_up_is_not_a_failure(self) -> None:
        env = {k: v for k, v in os.environ.items() if not k.startswith("OCI_")}
        env["TOC_PROBE_URL"] = "http://127.0.0.1:9/"
        done = subprocess.run([sys.executable, str(ROOT / "tools" / "oci_autostart.py")],
                              env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("auto-start is not set up", done.stdout)
        env["TOC_PROBE_URL"] = self.serve(200)
        done = subprocess.run([sys.executable, str(ROOT / "tools" / "oci_autostart.py")],
                              env=env, capture_output=True, text=True, timeout=60)
        self.assertIn("nothing to do", done.stdout)


class WorkflowTests(unittest.TestCase):
    def test_the_workflow_keeps_credentials_in_secrets_and_runs_often(self) -> None:
        text = (ROOT / ".github" / "workflows" / "oci-autostart.yml").read_text()
        self.assertIn('cron: "7,22,37,52 * * * *"', text)
        for name in oci_autostart.NEEDED:
            self.assertIn(f"{name}: ${{{{ secrets.{name} }}}}", text)
        self.assertIn("if: steps.probe.outputs.up == 'no'", text)
        self.assertNotRegex(text, r"ocid1\.|BEGIN [A-Z ]*PRIVATE KEY")


if __name__ == "__main__":
    unittest.main()
