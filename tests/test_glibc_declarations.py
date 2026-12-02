"""Functions glibc declares only with a feature macro (2026-12-02 crash).

bestiary.c called strtok_r. Under strict C17 glibc does not declare it
without _POSIX_C_SOURCE (macOS always does), so on the server it was an
implicit declaration returning int: the pointer was cut in half and every
login that read the bestiary's credit file segfaulted. CMake's build makes
an implicit declaration an error and caught it; the Make build only
warned, and Make built what was deployed. Both now refuse to build it.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# POSIX/BSD/GNU string and stdio functions that strict C17 glibc hides
# unless the file asks for them.
HIDDEN = ("strtok_r", "strsep", "strdup", "strndup", "strnlen", "stpcpy",
          "strcasecmp", "strncasecmp", "getline", "fileno", "fdopen", "mkstemp",
          "realpath", "strcasestr")
FEATURE = re.compile(r"#\s*define\s+_(POSIX_C_SOURCE|DEFAULT_SOURCE|GNU_SOURCE|XOPEN_SOURCE|BSD_SOURCE)\b")


class DeclarationTests(unittest.TestCase):
    def test_make_refuses_an_implicit_declaration(self) -> None:
        make = (ROOT / "Makefile").read_text(encoding="utf-8")
        self.assertIn("-Werror=implicit-function-declaration", make)

    def test_no_hidden_function_without_its_feature_macro(self) -> None:
        offenders = []
        for path in sorted((ROOT / "src").glob("*.c")):
            text = path.read_text(encoding="latin-1")
            code = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
            code = re.sub(r'"(?:\\.|[^"\\])*"', '""', code)
            used = [name for name in HIDDEN if re.search(r"\b%s\s*\(" % name, code)]
            if not used:
                continue
            head = text[:text.find("#include")] if "#include" in text else ""
            # strcasecmp and strncasecmp live in <strings.h> on glibc.
            if "#include <strings.h>" in text:
                used = [n for n in used if n not in ("strcasecmp", "strncasecmp")]
            if used and not FEATURE.search(head):
                offenders.append(f"{path.name}: {', '.join(used)}")
        # Files that already call these through a header that declares
        # them on glibc too, checked by the CMake build in CI. A new file
        # should use its own helper or a feature macro before its includes.
        known = {line.split(":")[0] for line in offenders} & KNOWN_OK
        self.assertEqual([o for o in offenders if o.split(":")[0] not in known], [])

    def test_bestiary_has_its_own_tokenizer(self) -> None:
        bestiary = (ROOT / "src" / "bestiary.c").read_text(encoding="latin-1")
        code = re.sub(r"/\*.*?\*/", "", bestiary, flags=re.S)
        self.assertNotIn("strtok_r(", code.replace(" ", ""))
        self.assertIn("bestiary_token(", code)


KNOWN_OK: set = set()

if __name__ == "__main__":
    unittest.main()
