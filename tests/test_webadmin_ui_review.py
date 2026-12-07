"""The website fixes from the Dec 4, 2026 review.

- theme-dragon.css styled every element whose class ended "-panel", which
  caught the /client utility drawer and its close button. Its
  position: relative beat the drawer's position: fixed at 980 px and below
  (client.css), so the drawer was pushed off-screen on a phone or tablet.
- Operations -> Server Activity read "Page undefined of N" after loading
  while locked, or after locking: the reset state had no page.
- The Changes page asked without the admin token, so a token-unlocked admin
  never saw the staff entries.
- The token and alias dialogs' x and Cancel were submit buttons: Cancel
  hit the required-field check, or unlocked/saved.
- app.js declared formatDuration twice; the later (session) one replaced
  the uptime one everywhere.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
import unittest
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATIC = ROOT / "webadmin" / "static"
NODE = shutil.which("node")


def read(name: str) -> str:
    return (STATIC / name).read_text(encoding="utf-8")


def css_rules(text: str) -> list[tuple[str, str]]:
    """(selector list, declarations) for each innermost rule."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return [(m.group(1).strip(), m.group(2)) for m in re.finditer(r"([^{}]+)\{([^{}]*)\}", text)]


def cut(text: str, signature: str) -> str:
    """A function's whole source, from its signature to its closing brace."""
    start = text.index(signature)
    depth = 0
    for i in range(text.index("{", start), len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    raise AssertionError("unbalanced " + signature)


class Buttons(HTMLParser):
    """Every <button> inside the dialog with the given id."""

    def __init__(self, dialog_id: str) -> None:
        super().__init__()
        self.dialog_id = dialog_id
        self.inside = False
        self.buttons: list[dict] = []

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag == "dialog":
            self.inside = attrs.get("id") == self.dialog_id
        elif tag == "button" and self.inside:
            self.buttons.append(attrs)

    def handle_endtag(self, tag):
        if tag == "dialog":
            self.inside = False


def dialog_buttons(page: str, dialog_id: str) -> list[dict]:
    parser = Buttons(dialog_id)
    parser.feed(read(page))
    assert parser.buttons, f"{dialog_id} has no buttons in {page}"
    return parser.buttons


def asset_version(page: str, asset: str) -> int:
    m = re.search(re.escape(asset) + r"\?v=(\d+)", read(page))
    assert m, f"{asset} not in {page}"
    return int(m.group(1))


class UtilityDrawerTests(unittest.TestCase):
    def test_no_blanket_panel_selector(self) -> None:
        selectors = " ".join(sel for sel, _ in css_rules(read("theme-dragon.css")))
        self.assertNotIn("[class", selectors)

    def test_the_theme_never_positions_the_drawer_or_its_close_button(self) -> None:
        for selectors, body in css_rules(read("theme-dragon.css")):
            names = {s.strip() for s in selectors.split(",")}
            for cls in (".utility-panel", ".close-panel"):
                if any(re.search(re.escape(cls) + r"(?![\w-])", s) for s in names):
                    self.assertNotRegex(body, r"(^|[;\s])position\s*:",
                                        f"{selectors} sets position")
                    self.assertNotIn("border: 1px dashed", body, selectors)

    def test_the_drawer_is_still_fixed_on_a_narrow_screen(self) -> None:
        client = read("client.css")
        narrow = client.split("@media (max-width: 980px) {", 1)[1]
        drawer = narrow.split(".utility-panel {", 1)[1].split("}", 1)[0]
        self.assertIn("position: fixed;", drawer)

    def test_every_dashboard_panel_keeps_its_frame(self) -> None:
        """Each class the old selector matched on the dashboard is named."""
        theme = read("theme-dragon.css")
        framed = set()
        for selectors, body in css_rules(theme):
            if "border: 1px dashed var(--toc-rule-strong)" in body:
                framed |= {s.strip() for s in selectors.split(",")}
        for classes in re.findall(r'class="([^"]*-panel)"', read("index.html")):
            self.assertIn("." + classes.split()[-1], framed, classes)

    def test_the_theme_is_cache_busted_on_both_pages(self) -> None:
        self.assertGreaterEqual(asset_version("index.html", "theme-dragon.css"), 11)
        self.assertEqual(asset_version("index.html", "theme-dragon.css"),
                         asset_version("client.html", "theme-dragon.css"))
        self.assertGreaterEqual(asset_version("index.html", "app.js"), 42)
        self.assertGreaterEqual(asset_version("index.html", "portal.js"), 7)
        self.assertGreaterEqual(asset_version("index.html", "prompt-builder.js"), 2)
        self.assertGreaterEqual(asset_version("index.html", "wizard.js"), 4)
        self.assertGreaterEqual(asset_version("client.html", "client.js"), 14)

    def test_wizard_prompt_and_password_views_exist_with_light_theme(self) -> None:
        index_html = read("index.html")
        app_js = read("app.js")
        theme_css = read("theme-dragon.css")
        prompt_js = read("prompt-builder.js")
        wizard_js = read("wizard.js")

        for view_id, view_name in (("create-view", "create"), ("prompt-view", "prompt")):
            self.assertIn(f'id="{view_id}"', index_html)
            self.assertIn(f'"{view_name}"', app_js)

        # Persistent live region lives outside #create-wizard-root so re-renders never destroy it
        live_pos = index_html.index('id="wiz-live-region"')
        root_pos = index_html.index('id="create-wizard-root"')
        self.assertLess(live_pos, root_pos)

        self.assertIn('id="reset-char-pwd-dialog"', index_html)
        for btn in dialog_buttons("index.html", "reset-char-pwd-dialog"):
            if btn.get("id") in ("reset-char-pwd-close", "reset-char-pwd-cancel"):
                self.assertEqual(btn.get("type"), "button")

        for light_sel in (
            '[data-theme="light"] .wiz-card',
            '[data-theme="light"] .wiz-opt-row',
            '[data-theme="light"] .pb-token-btn',
            '[data-theme="light"] .wiz-pill-good',
            '[data-theme="light"] .wiz-pill-warn',
            '[data-theme="light"] .wiz-feedback-ok',
            '[data-theme="light"] .wiz-feedback-bad',
            '.pb-preview-light',
        ):
            self.assertIn(light_sel, theme_css)

        # Prompt builder derives presets from creation.json colour table & seeds selection when leaving all-mode
        self.assertIn("function buildPresets(", prompt_js)
        self.assertIn("S.selectedNames = new Set(live.map((x) => x.name));", prompt_js)
        # Wizard guards stale help responses and preserves focus across step re-renders
        self.assertIn("helpReqSeq", wizard_js)
        self.assertIn("data-focus-key", wizard_js)


class LightLogoTests(unittest.TestCase):
    """The light theme shows its own logo, dark iron on transparency, not the
    dark logo in a black box (owner, Dec 6, 2026)."""

    def test_each_logo_has_a_light_twin_swapped_by_the_theme(self) -> None:
        static = Path(__file__).resolve().parents[1] / "webadmin" / "static"
        for page in ("index.html", "client.html"):
            html = read(page)
            for dark in re.findall(r'<img class="[^"]*logo-for-dark[^"]*" src="/static/([^"]+)"', html):
                light = dark.replace(".webp", "-light.webp")
                self.assertIn(f'src="/static/{light}"', html, page)
                self.assertTrue((static / light).is_file(), light)
            self.assertIn("logo-for-light", html, page)
            self.assertRegex(html, r'logo-for-light[^>]*loading="lazy"', page)
        theme = read("theme-dragon.css")
        self.assertIn('[data-theme="light"] .logo-for-dark { display: none !important; }', theme)
        self.assertNotIn("background: #09090a;", theme)


class DialogCancelTests(unittest.TestCase):
    # The dashboard's token dialog is gone (staff follows the account,
    # Dec 6, 2026); the game client keeps its own.
    CASES = (("client.html", "auth-dialog"), ("client.html", "alias-dialog"))

    def test_cancel_and_close_never_submit(self) -> None:
        for page, dialog in self.CASES:
            cancels = [b for b in dialog_buttons(page, dialog) if b.get("value") == "cancel"]
            self.assertEqual(len(cancels), 2, f"{page} {dialog}: the x and Cancel")
            for button in cancels:
                self.assertEqual(button.get("type"), "button", f"{page} {dialog}: {button}")

    def test_every_cancel_is_bound_and_the_submit_handlers_refuse_one(self) -> None:
        app = read("app.js")
        self.assertNotIn('querySelector("[value=cancel]")', app)
        self.assertNotIn("function submitAuth(event)", app)
        client = read("client.js")
        self.assertIn('["alias-dialog", "auth-dialog"].forEach', client)
        self.assertIn('querySelectorAll("[value=cancel]")', client)
        for handler in ("function saveAlias(event)", "async function unlockAdmin(event)"):
            body = cut(client, handler)
            guard = body.index('event.submitter?.value === "cancel"')
            self.assertLess(body.index("event.preventDefault()"), guard, handler)


class AppScriptTests(unittest.TestCase):
    def test_changes_are_asked_for_with_the_token(self) -> None:
        self.assertIn('api("/api/changes", { auth: true })', read("app.js"))

    def test_locking_resets_the_activity_page(self) -> None:
        reset = cut(read("app.js"), "function clearProtectedOperations()")
        self.assertRegex(reset, r"state\.operations = \{[^}]*\bpage: 1\b")

    def test_one_formatDuration(self) -> None:
        app = read("app.js")
        self.assertEqual(app.count("function formatDuration("), 1)
        self.assertEqual(app.count("function formatSessionDuration("), 1)
        for call in ("session.duration", "player.played", "player.last_session",
                     "result.finished - result.started"):
            self.assertIn(f"formatSessionDuration({call})", app)
        for call in ("host.uptime_seconds", "status.game_uptime_seconds", "windowSeconds"):
            self.assertIn(f"formatDuration({call})", app)

    @unittest.skipUnless(NODE, "Node.js is required")
    def test_the_functions_behave(self) -> None:
        app = read("app.js")
        script = "\n".join([
            "const PAGE_SIZE = 25;",
            "const els = {};",
            "const byId = (id) => els[id] || (els[id] = { value: id === 'activity-channel' ? 'all' : '',"
            " textContent: '', disabled: false, replaceChildren() {} });",
            "const node = () => ({});",
            "const formatNumber = String, formatRelativeTime = String, stripMudColor = String;",
            cut(app, "function formatDuration(value)"),
            cut(app, "function formatSessionDuration(seconds)"),
            "let state = { operations: { status: null, backups: [], showAllBackups: false, events: [] } };",
            cut(app, "function renderServerActivity()"),
            "const out = {};",
            "renderServerActivity(); out.unset = els['activity-page-label'].textContent;",
            "out.prevDisabled = els['activity-prev'].disabled;",
            "state.operations.events = Array.from({ length: 30 }, (_, i) =>"
            " ({ channel: 'info', message: 'm' + i, timestamp: i }));",
            "state.operations.page = 9; renderServerActivity();",
            "out.past = els['activity-page-label'].textContent;",
            "state.operations.page = 0; renderServerActivity();",
            "out.zero = els['activity-page-label'].textContent;",
            "out.uptime = formatDuration(90061);",
            "out.session = formatSessionDuration(247);",
            "out.sessionNull = formatSessionDuration(null);",
            "out.long = formatSessionDuration(45296);",
            "console.log(JSON.stringify(out));",
        ])
        done = subprocess.run([NODE, "-e", script], capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        out = json.loads(done.stdout)
        self.assertEqual(out["unset"], "Page 1 of 1")
        self.assertTrue(out["prevDisabled"])
        self.assertEqual(out["past"], "Page 2 of 2")
        self.assertEqual(out["zero"], "Page 1 of 2")
        self.assertEqual(out["uptime"], "1d 1h")
        self.assertEqual(out["session"], "4m 07s")
        self.assertEqual(out["sessionNull"], "-")
        self.assertEqual(out["long"], "12h 34m")


if __name__ == "__main__":
    unittest.main()
