#!/usr/bin/env python3
"""Build ToCAutopilot.xml, a Mudlet package holding one script: the brain
(autopilot.lua, its closing `return AP` dropped so it defines a global)
followed by the Mudlet glue. Run from anywhere; writes next to itself."""
from __future__ import annotations

import sys
from pathlib import Path
from xml.sax.saxutils import escape

HERE = Path(__file__).resolve().parent


def script_text() -> str:
    brain = (HERE / "autopilot.lua").read_text(encoding="utf-8")
    tail = "\nreturn AP\n"
    if not brain.endswith(tail):
        raise SystemExit("autopilot.lua must end with 'return AP'")
    brain = brain[: -len(tail)].replace("local AP = {}", "AP = {}", 1) + "\n"
    paths = (HERE / "hall_paths.lua").read_text(encoding="utf-8")
    paths = paths.replace("\nreturn AP_HALL_PATHS\n", "\n")
    hyrule = (HERE / "hyrule_data.lua").read_text(encoding="utf-8")
    hyrule = hyrule.replace("\nreturn AP_HYRULE\n", "\n")
    glue = (HERE / "mudlet_glue.lua").read_text(encoding="utf-8")
    return paths + "\n" + hyrule + "\n" + brain + "\n" + glue


def package_xml() -> str:
    code = escape(script_text())
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE MudletPackage>
<MudletPackage version="1.001">
    <ScriptPackage>
        <ScriptGroup isActive="yes" isFolder="yes">
            <name>ToCAutopilot</name>
            <packageName>ToCAutopilot</packageName>
            <script></script>
            <eventHandlerList />
            <Script isActive="yes" isFolder="no">
                <name>ToC dungeon autopilot</name>
                <packageName>ToCAutopilot</packageName>
                <script>{code}</script>
                <eventHandlerList />
            </Script>
        </ScriptGroup>
    </ScriptPackage>
</MudletPackage>
"""


def main() -> int:
    out = HERE / "ToCAutopilot.xml"
    text = package_xml()
    if "--check" in sys.argv:
        if not out.exists() or out.read_text(encoding="utf-8") != text:
            print("ToCAutopilot.xml is out of date: run tools/mudlet-autopilot/build.py")
            return 1
        return 0
    out.write_text(text, encoding="utf-8")
    print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
