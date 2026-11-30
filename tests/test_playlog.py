"""The play journal, the crash recorder and the anomaly checks (src/playlog.c).

Owner, 2026-10-21: "really advanced logging for players who play to help
identify potential bugs through gameplay". log/play.tsv holds one line per
command -- what was typed, what the game answered, how long it took -- plus
BUG lines with the command that was running, anomalies, session summaries
and BUG/TYPO/IDEA reports with the last few commands. log/crash.log gets
the last commands when the game crashes. log/ is public, so the private
commands' words and answers are never written, and an unknown word is
written alone.
"""
from __future__ import annotations

import os
import pathlib
import signal
import time
import unittest

from live_mud import LiveMud, create_character, login, patch_player_file, skip_reason

SKIP = skip_reason()
ROOT = pathlib.Path(__file__).resolve().parents[1]
PASSWORD = "Zplay1pass"
TEMPLE = 4207
QUESTMASTER = 2497        # Questor Thews, top of the Oak Tree


def source(name: str) -> str:
    return (ROOT / "src" / name).read_text(encoding="latin-1")


def rows(mud) -> list[list[str]]:
    path = mud.root / "log" / "play.tsv"
    if not path.exists():
        return []
    return [line.split("\t") for line in path.read_text(encoding="latin-1").splitlines()]


class PlaylogSourceTests(unittest.TestCase):
    def test_every_command_passes_the_wrapper(self) -> None:
        interp = source("interp.c")
        self.assertIn("static void interpret_body( CHAR_DATA *ch, char *argument );", interp)
        self.assertEqual(interp.count("interpret_body( ch, argument );"), 2)
        self.assertIn('play_note( ch, "(unknown)", command, false, true );', interp,
                      "an unknown word is written alone")

    def test_a_position_refusal_is_not_an_unknown_word(self) -> None:
        # SOUTH typed in a fight was journalled refusal:unknown-command
        # (2026-11-04): the position check sets the same refused flag.
        interp = source("interp.c")
        check = interp[interp.index("if ( ch->position < cmd_table[cmd].position )"):]
        check = check[:check.index("switch( ch->position )")]
        self.assertIn('playlog_result( ch, "refusal", "position" );', check)
        self.assertIn('refused ? "refusal:unknown-command"', source("playlog.c"),
                      "an unknown word keeps its label")

    def test_private_words_are_never_journalled(self) -> None:
        interp = source("interp.c")
        self.assertIn("privacy != LINE_PUBLIC, false );", interp)
        # ALIAS bodies hold any command, and AT/FORCE/ORDER carry one.
        self.assertIn('"remort", "pkill", "alias", NULL', interp)
        for wrapper in ('"at"', '"force"', '"order"'):
            self.assertIn(wrapper, interp[interp.index("static int line_privacy("):])
        playlog = source("playlog.c")
        self.assertIn('secret ? "(withheld)" : reply', playlog)
        self.assertIn("room_hides_from_log( ch->in_room )", playlog)

    def test_every_command_taking_a_password_hides_it(self) -> None:
        """Review, 2026-11-30: PKILL is confirmed with the password and was
        not on the secret list, so a watched player's PKILL line reached the
        published logs. Every command whose handler checks a typed password
        against the character's must be on all three lists: the secret one
        (logs), the typed line kept whole (no split at ';') and the one no
        abbreviation is leaned onto."""
        import re as _re
        interp = source("interp.c")
        pairs = _re.findall(r'\{\s*"([a-z]+)",\s*(do_[a-z_]+),', interp)
        sources = "".join(source(f.name) for f in sorted((ROOT / "src").glob("*.c")))
        taking = set()
        for fn in {fn for _, fn in pairs}:
            m = _re.search(r"\nvoid " + fn + r"\s*\([^)]*\)\s*\{", sources)
            if m is None:
                continue
            body = sources[m.end():sources.index("\n}\n", m.end())]
            if _re.search(r"password_matches\(\s*(arg\w*|argument)\s*,\s*ch->pcdata->pwd", body):
                taking.add(fn)
        takers = {name for name, fn in pairs if fn in taking}
        self.assertTrue({"password", "delete", "remort", "pkill"} <= takers, takers)
        secret = interp[interp.index("static bool command_hides_arguments("):]
        secret = secret[:secret.index("NULL };")]
        lean = interp[interp.index("static bool command_lean_refused("):]
        lean = lean[:lean.index("NULL")]
        comm = source("comm.c")
        whole = comm[comm.index("static bool typed_line_whole("):]
        whole = whole[:whole.index("NULL")]
        for name in sorted(takers):
            self.assertIn('"%s"' % name, secret, name + " logs its password")
            self.assertIn('"%s"' % name, lean, name + " can be reached by leaning")
        for name in sorted(takers - {"delet"}):
            self.assertIn('"%s"' % name, whole, name + " is split at ';'")

    def test_wizinvis_staff_are_never_written(self) -> None:
        code = source("playlog.c")
        # journal_write is journal_write_at with the actor's room
        # (2026-11-13): the test is in the one writer both go through.
        write = code[code.index("static void journal_write_at( const char *kind, CHAR_DATA *ch, const char *fields,\n                              bool unplaced )\n{"):]
        write = write[:write.index("\n}\n")]
        self.assertIn("play_hidden( ch )", write)
        self.assertNotIn("PLR_WIZINVIS ) ? NULL", code, "no anonymous rows: none at all")
        # Every progress row goes through progress_write_raw (2026-11-10).
        prog = code[code.index("static void progress_write_raw("):]
        prog = prog[:prog.index("\n}\n")]
        self.assertIn("play_hidden( ch )", prog)
        ctx = code[code.index("void playlog_bug_context("):]
        ctx = ctx[:ctx.index("\n}\n")]
        self.assertIn("current_hidden", ctx)

    def test_bug_lines_say_what_was_running(self) -> None:
        db = source("db.c")
        bug = db[db.index("void bug( const char *str, int param )"):]
        bug = bug[:bug.index("\n}\n")]
        self.assertIn("playlog_bug_context( context, sizeof(context) );", bug)
        self.assertIn("playlog_bug(", bug)

    def test_the_crash_handler_is_signal_safe_and_spares_sanitizers(self) -> None:
        playlog = source("playlog.c")
        handler = playlog[playlog.index("static void crash_handler( int sig )"):]
        handler = handler[:handler.index("\n}\n")]
        for unsafe in ("printf", "fopen", "malloc", "log_string"):
            self.assertNotIn(unsafe, handler)
        self.assertIn("__SANITIZE_ADDRESS__", playlog)
        self.assertIn("playlog_boot( );", source("comm.c"))

    def test_the_hooks_are_wired(self) -> None:
        self.assertIn("playlog_tick( ch );", source("update.c"))
        self.assertIn('playlog_session( ch, "quit" );', source("act_comm.c"))
        self.assertIn("playlog_session( ch, shutting_down", source("comm.c"))
        for kind in ("bug", "typo", "idea"):
            # One door for all three since 2026-11-27 (report_command): the
            # journal copy only once the report is stored.
            self.assertIn('report_command( ch, argument, %s_FILE, "%s",' % (kind.upper(), kind),
                          source("act_comm.c"))
        self.assertIn("playlog_report( ch, kind, argument );", source("act_comm.c"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class PlaylogLiveTests(unittest.TestCase):
    def test_a_session_in_the_journal(self) -> None:
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zplayer", PASSWORD)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            patch_player_file(mud, "Zplayer", Levl=10, Room=TEMPLE)

            with mud.connect(timeout=120) as client:
                login(client, "Zplayer", PASSWORD)
                client.drain(1.0)
                for line in ("look", "frobnicate foo bar", "tell zplayer opensesame",
                             "alias zpriv tell zplayer aliasmarker",
                             "alias zpriv", "zpriv",
                             "score", "bug the fountain will not fill my skin"):
                    client.send(line)
                    client.drain(1.2)
                client.send("quit")
                self.assertTrue(client.wait_closed())

            journal = rows(mud)
            text = (mud.root / "log" / "play.tsv").read_text(encoding="latin-1")
            mine = [r for r in journal if len(r) > 2 and r[2] == "Zplayer"]
            by_cmd = {r[10]: r for r in mine if r[1] in ("cmd", "refused") and len(r) > 12}

            look = by_cmd["look"]
            self.assertEqual(look[4], str(TEMPLE))
            self.assertTrue(look[12], "what the game answered is recorded")
            self.assertTrue(look[8].isdigit(), "milliseconds")

            unknown = by_cmd["(unknown)"]
            self.assertEqual(unknown[1], "refused")
            self.assertNotIn("foo bar", text, "an unknown word is written alone")

            self.assertEqual(by_cmd["tell"][12], "(withheld)")
            self.assertNotIn("opensesame", text, "a tell's words never reach the journal")
            # Audit 2026-10-21: an alias's body -- defined, shown or run --
            # reached the journal and the watch log.
            self.assertEqual(by_cmd["alias"][12], "(withheld)")
            for sink in (text,
                         (mud.root / "log" / "toc.log").read_text(encoding="latin-1"),
                         mud.server_output()):
                self.assertNotIn("aliasmarker", sink)

            report = [r for r in mine if r[1] == "report"]
            self.assertEqual(report[0][6], "bug")
            self.assertIn("fountain", report[0][7])
            self.assertIn("score", report[0][9], "the last commands ride with the report")

            session = [r for r in mine if r[1] == "session"]
            # The last one: the first is the session that made the character.
            self.assertEqual(session[-1][6], "quit")
            commands = int(next(f for f in session[-1] if f.endswith(" commands")).split()[0])
            self.assertGreaterEqual(commands, 9, "eight typed, and the QUIT itself")
            self.assertIn("1 refused", "\t".join(session[-1]))

    def test_replies_coin_sources_and_quests(self) -> None:
        """What the 2026-10-22 review could not see from the logs: SCORE's
        answer past its first line, where a session's coin came from, and
        which quest the quest master handed out."""
        with LiveMud() as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zcoiner", PASSWORD)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            patch_player_file(mud, "Zcoiner", Levl=10, Room=QUESTMASTER, NewGold=20)

            with mud.connect(timeout=120) as client:
                login(client, "Zcoiner", PASSWORD)
                client.drain(1.0)
                for line in ("score", "drop 5 gold", "get gold", "aquest request"):
                    client.send(line)
                    client.drain(1.5)
                client.send("quit")
                self.assertTrue(client.wait_closed())

            mine = [r for r in rows(mud) if len(r) > 2 and r[2] == "Zcoiner"]
            score = next(r for r in mine if r[1] == "cmd" and r[10] == "score")
            self.assertEqual(score[12].count(" // "), 2, "SCORE's first three lines")
            self.assertNotIn("----", score[12], "a rule says nothing and is skipped")
            # 2026-11-03: two columns after the reply. SCORE says far more
            # than three lines, so its reply is marked as only the start;
            # no handler said how it came out, so the outcome is "-". And
            # the sheet itself is a state row of numbers.
            self.assertEqual(len(score), 15, score)
            self.assertEqual((score[13], score[14]), ("-", "+"))
            state = [r for r in mine if r[1] == "state"]
            self.assertTrue(state, "SCORE writes the state behind the sheet")
            self.assertRegex(state[0][6], r"^lvl=10 hp=\d+/\d+ mana=\d+/\d+ mv=\d+/\d+ "
                                          r"align=-?\d+ exp=\d+ coin=\d+ bank=\d+ qp=\d+ "
                                          r"prac=\d+ train=\d+ stash=\d+/\d+ remorts=\d+$")
            drop = next(r for r in mine if r[1] == "cmd" and r[10] == "drop")
            self.assertEqual((drop[13], drop[14]), ("-", "-"), "one line, all of it kept")

            session = [r for r in mine if r[1] == "session"][-1]
            coin = next(f for f in session if f.startswith("coin: "))
            self.assertIn("loot 5g", coin, "coin picked up is loot")
            self.assertIn("spent 5g", coin, "coin dropped is spent")
            # And what it was spent on, by command (2026-11-05); nothing
            # earned or lost any experience.
            self.assertEqual(session[session.index(coin) + 1], "spent on: drop 5g", session)
            self.assertEqual(session[session.index(coin) + 2], "exp: none", session)

            watch = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
            self.assertRegex(watch, r"Log Zcoiner \[\d+\]: quest assigned: (kill|recover) .+ "
                                    r"in \S+\.are, \d+ minutes?, (ordinary|rush|emergency)")

    def test_reading_tells_back_publishes_nothing(self) -> None:
        """Audit 2026-10-22: HISTORY and REPLAY were public commands, and
        the journal keeps three lines of an answer, so the text of a tell
        another player sent reached log/play.tsv -- published every five
        minutes -- the moment its receiver read it back."""
        with LiveMud() as mud:
            for name in ("Zteller", "Zhearer"):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PASSWORD)
                    client.drain(1.0)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=10, Room=TEMPLE)

            with mud.connect(timeout=120) as hearer, mud.connect(timeout=120) as teller:
                login(hearer, "Zhearer", PASSWORD)
                login(teller, "Zteller", PASSWORD)
                hearer.drain(1.0)
                teller.send("tell zhearer zebrasecretword")
                teller.drain(1.5)
                for line in ("history tell", "history", "replay"):
                    hearer.send(line)
                    hearer.drain(1.5)
                self.assertIn("zebrasecretword", hearer.transcript, "the tell did arrive")
                for client in (hearer, teller):
                    client.send("quit")
                    self.assertTrue(client.wait_closed())

            journal = (mud.root / "log" / "play.tsv").read_text(encoding="latin-1")
            self.assertNotIn("zebrasecretword", journal)
            self.assertNotIn("zebrasecretword",
                             (mud.root / "log" / "toc.log").read_text(encoding="latin-1"))
            read_back = [r for r in rows(mud) if len(r) > 12 and r[2] == "Zhearer"
                         and r[10] in ("history", "replay")]
            self.assertEqual(len(read_back), 3, read_back)
            for row in read_back:
                self.assertEqual(row[12], "(withheld)", row)

    def test_a_note_to_one_person_stays_private(self) -> None:
        """Audit lead 2026-10-22: NOTE was public, so a note's subject and
        every line of its body reached toc.log and the journal as they
        were typed, and NOTE LIST put the subject in the reader's row --
        mail to one person, published every five minutes."""
        with LiveMud() as mud:
            for name in ("Zwriter", "Zreader"):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PASSWORD)
                    client.drain(1.0)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as writer:
                login(writer, "Zwriter", PASSWORD)
                for line in ("note to zreader", "note subject zsecretsubject",
                             "note + zebrabodytext", "note send"):
                    writer.send(line)
                    writer.drain(1.2)
                writer.send("quit")
                self.assertTrue(writer.wait_closed())
            with mud.connect(timeout=120) as reader:
                login(reader, "Zreader", PASSWORD)
                for line in ("note list", "note read 1"):
                    reader.send(line)
                    reader.drain(1.5)
                self.assertIn("zebrabodytext", reader.transcript, "the note arrived")
                reader.send("quit")
                self.assertTrue(reader.wait_closed())
            for sink in ((mud.root / "log" / "play.tsv").read_text(encoding="latin-1"),
                         (mud.root / "log" / "toc.log").read_text(encoding="latin-1")):
                for word in ("zsecretsubject", "zebrabodytext"):
                    self.assertNotIn(word, sink)

    def test_a_note_under_log_name_is_watched_but_never_journalled(self) -> None:
        """NOTE is private like TELL, and like TELL it is recorded in full
        for a character staff have flagged with LOG <name> -- that is the
        watch's purpose. The journal and the plain log line still never
        hold it, flagged or not."""
        with LiveMud() as mud:
            for name, level in (("Killuminati", 70), ("Zflagged", 10)):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PASSWORD)
                    client.drain(1.0)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=level, Room=TEMPLE)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as writer:
                login(writer, "Zflagged", PASSWORD)
                login(staff, "Killuminati", PASSWORD)
                staff.send("log zflagged")
                staff.drain(1.2)
                for line in ("note to killuminati", "note subject zflaggedsubject",
                             "note + zflaggedbody", "note send"):
                    writer.send(line)
                    writer.drain(1.2)
                for client in (writer, staff):
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
            journal = (mud.root / "log" / "play.tsv").read_text(encoding="latin-1")
            toc = (mud.root / "log" / "toc.log").read_text(encoding="latin-1")
        watched = [line for line in toc.splitlines() if "Log Zflagged [" in line]
        self.assertTrue(any("zflaggedbody" in line for line in watched), watched)
        self.assertNotIn("zflaggedsubject", journal)
        self.assertNotIn("zflaggedbody", journal)
        self.assertNotIn("posted a note to killuminati: zflaggedsubject", toc)

    def test_wizinvis_staff_leave_no_row(self) -> None:
        """Owner, 2026-11-09: wizinvis staff do not appear in the journal.
        A wizinvis immortal's commands, SCORE's state row, an outcome and
        their session leave no row, named or not, and no progress line; a
        visible immortal doing the same is journalled as before."""
        with LiveMud() as mud:
            for name in ("Zwizard", "Zseenstaff"):
                with mud.connect(timeout=120) as client:
                    create_character(client, name, PASSWORD)
                    client.drain(1.0)
                    client.send("quit")
                    self.assertTrue(client.wait_closed())
                patch_player_file(mud, name, Levl=70, Room=TEMPLE)
            with mud.connect(timeout=120) as hidden, mud.connect(timeout=120) as seen:
                login(hidden, "Zwizard", PASSWORD)
                login(seen, "Zseenstaff", PASSWORD)
                hidden.must("wizinvis 70", "vanish into thin air")
                marker_rows = len(rows(mud))
                for client in (hidden, seen):
                    client.sync("look")
                    client.sync("score")
                    client.sync("frobnicate zmarkerword")
                    client.sync("repair quote")
                hidden.send("quit")
                self.assertTrue(hidden.wait_closed())
                seen.send("quit")
                self.assertTrue(seen.wait_closed())
            journal = rows(mud)
            after = journal[marker_rows:]
            self.assertFalse([r for r in after if len(r) > 2 and r[2] == "Zwizard"], after)
            seen_rows = [r for r in after if len(r) > 2 and r[2] == "Zseenstaff"]
            kinds = {r[1] for r in seen_rows}
            self.assertTrue({"cmd", "refused", "state", "session"} <= kinds, kinds)
            # Nothing anonymous stands in for the hidden one either: every
            # state, refused and session row after going wizinvis is the
            # visible immortal's.
            for kind in ("state", "refused", "session"):
                anyone = [r for r in after if r[1] == kind]
                self.assertTrue(anyone)
                self.assertTrue(all(r[2] == "Zseenstaff" for r in anyone), anyone)
            progress = mud.root / "log" / "progress.tsv"
            self.assertNotIn("Zwizard", progress.read_text(encoding="latin-1")
                             if progress.exists() else "")

    @unittest.skipIf(os.environ.get("TOC_SERVER_BINARY"),
                     "a sanitizer build reports crashes itself")
    def test_hidden_commands_are_kept_nowhere_published_later(self) -> None:
        """Review, 2026-11-09: a wizinvis command's words were kept in the
        crash ring (with a blank name) and in the recent commands a
        report carries, so a LOOK typed hidden reached crash.log, and the
        BUG report made after going visible again. Neither keeps it now;
        visible commands are kept as before."""
        with LiveMud(expect_crash=True) as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zhistory", PASSWORD)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            patch_player_file(mud, "Zhistory", Levl=70, Room=TEMPLE)
            with mud.connect(timeout=120) as client:
                login(client, "Zhistory", PASSWORD)
                client.must("wizinvis 70", "vanish into thin air")
                # Plain sends, no barriers: the report keeps only the last
                # few commands, and the hidden LOOK must be among them.
                for line in ("look zhiddenmarker", "wizinvis", "look zvisiblemarker",
                             "bug zreviewreport"):
                    client.send(line)
                    client.drain(1.0)
                self.assertIn("slowly fade back", client.transcript)
                mud.proc.send_signal(signal.SIGSEGV)
                deadline = time.time() + 15
                while mud.proc.poll() is None and time.time() < deadline:
                    time.sleep(0.2)
            crash = (mud.root / "log" / "crash.log").read_text(encoding="latin-1")
            journal = rows(mud)
        report = [r for r in journal if r[1] == "report" and "zreviewreport" in "\t".join(r)]
        self.assertEqual(len(report), 1, journal[-10:])
        self.assertIn("zvisiblemarker", "\t".join(report[0]))
        self.assertNotIn("zhiddenmarker", "\t".join(report[0]))
        self.assertIn("look zvisiblemarker", crash)
        self.assertNotIn("zhiddenmarker", crash)
        self.assertNotIn("zhiddenmarker", "\n".join("\t".join(r) for r in journal))

    @unittest.skipIf(os.environ.get("TOC_SERVER_BINARY"),
                     "a sanitizer build reports crashes itself")
    def test_a_crash_leaves_the_last_commands(self) -> None:
        # The crash is the point: no sanitizer-report failure for it.
        with LiveMud(expect_crash=True) as mud:
            with mud.connect(timeout=120) as client:
                create_character(client, "Zcrash", PASSWORD)
                client.drain(1.0)
                client.send("quit")
                self.assertTrue(client.wait_closed())
            patch_player_file(mud, "Zcrash", Room=TEMPLE)
            with mud.connect(timeout=120) as client:
                login(client, "Zcrash", PASSWORD)
                client.drain(1.0)
                client.send("look")
                client.drain(1.0)
                mud.proc.send_signal(signal.SIGSEGV)
                deadline = time.time() + 15
                while mud.proc.poll() is None and time.time() < deadline:
                    time.sleep(0.2)
            crash = (mud.root / "log" / "crash.log").read_text(encoding="latin-1")
        self.assertIn("=== crash: signal %d" % signal.SIGSEGV, crash)
        self.assertIn("Zcrash [%d] look" % TEMPLE, crash)
        self.assertIn("=== end ===", crash)


if __name__ == "__main__":
    unittest.main()
