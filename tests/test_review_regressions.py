"""Regressions from the 2026-12-01 code review fixes (review, 2026-12-01).

1. Shout bans saved in COMM_NOSHOUT before COMM_SHOUTBAN. The login fix
   20261201-shout-ban moves the bit to the ban only where the file shows
   staff set it (MUTE, NOTELL, NOEMOTE, a NOCHANNELS no sentence imposed)
   and keeps a plain one as the player's setting, logged once for staff.
2. MUTE set and UNMUTE cleared NOCHANNELS, NOTELL, the shout ban and
   NOEMOTE, so NOSHOUT, MUTE, UNMUTE lifted the shout ban. MUTE is
   COMM_MUTE alone now and every check those bits guard refuses under it.
3. victim_outranks compared with `>`, so equal-rank staff could
   DISCONNECT, TRANSFER, DRAG... each other. It asks rank_protects now.
4. SLOW took OFF_FAST from a mobile before is_safe_spell refused the spell.
5. EARTH TRAVEL (and GATE, and ASTRAL WALK) moved a fighting pet without
   ending its fight.

Synthetic Z characters in disposable worlds; the founder is the synthetic
fixture other rank tests use (test_creator_rank.py).
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

from live_mud import (SPARRING_GUARD, LiveMud, create_character, login,
                      patch_player_file, skip_reason)

ROOT = Path(__file__).resolve().parents[1]
SKIP = skip_reason()
PW = "Zregress12"
TEMPLE = 4207           # ROOM_VNUM_TEMPLE: is_safe_spell refuses there
FIELD = 4202            # east of the Temple: not safe
BAT = 2001              # catacomb.are: a bat, OFF_FAST from its race
PONY = 2436             # dresden.are: the pet shop's pony
FIX = "20261201-shout-ban"

# COMM bits (merc.h).
NOEMOTE, NOSHOUT, NOTELL, NOCHANNELS = 1 << 19, 1 << 20, 1 << 21, 1 << 22
MUTE, SHOUTBAN = 1 << 28, 1 << 30


def make(mud: LiveMud, name: str, **fields) -> None:
    with mud.connect(timeout=120) as c:
        create_character(c, name, PW)
        c.send("quit")
        assert c.wait_closed(), name
    patch_player_file(mud, name, **fields)


def saved(mud: LiveMud, name: str) -> str:
    return (mud.player_dir / name).read_text(encoding="latin-1")


def saved_comm(mud: LiveMud, name: str) -> int:
    return int(re.search(r"(?m)^Comm (-?\d+)$", saved(mud, name)).group(1))


def plant_old_comm(mud: LiveMud, name: str, bits: int) -> None:
    """A file from before the fix: these bits on, and no Fixes line (a
    fixture is a new character and would otherwise skip every fix)."""
    path = mud.player_dir / name
    text = path.read_text(encoding="latin-1")
    comm = int(re.search(r"(?m)^Comm (-?\d+)$", text).group(1))
    text = re.sub(r"(?m)^Comm -?\d+$", "Comm %d" % (comm | bits), text, count=1)
    text = re.sub(r"(?m)^Fixes .*\n", "", text)
    path.write_text(text, encoding="latin-1", newline="")


def give_skills(mud: LiveMud, name: str, *skills: str) -> None:
    path = mud.player_dir / name
    lines = path.read_text(encoding="latin-1").split("\n")
    at = next(i for i, line in enumerate(lines) if line.startswith("Sk "))
    for skill in skills:
        lines.insert(at, "Sk 100 '%s'" % skill)
    path.write_text("\n".join(lines), encoding="latin-1", newline="")


def plant_pet(mud: LiveMud, owner: str, keyword: str) -> None:
    """The pet shop's pony, sturdy enough to outlast a fight."""
    path = mud.player_dir / owner
    text = path.read_text(encoding="latin-1")
    pet = ("#PET\nVnum %d\nName %s pony~\nSex  0\nLevl 1\n"
           "HMV  5000 5000 100 100 100 100\nEnd\n\n" % (PONY, keyword))
    path.write_text(text.replace("#END", pet + "#END", 1), encoding="latin-1",
                    newline="")


def server_log(mud: LiveMud) -> str:
    path = mud._output_path
    return path.read_bytes().decode("latin-1", "replace") if path else ""


def relog(mud: LiveMud, client, name: str):
    client.send("quit")
    assert client.wait_closed(), name
    fresh = mud.connect(timeout=120)
    login(fresh, name, PW)
    fresh.sync("scroll 0")
    return fresh


def function_body(source: str, signature: str) -> str:
    start = source.index(signature)
    return source[start:source.index("\n}\n", start)]


class SourceTests(unittest.TestCase):
    def test_mute_sets_and_clears_only_its_own_bit(self) -> None:
        wiz = (ROOT / "src" / "act_wiz.c").read_text(encoding="latin-1")
        mute = function_body(wiz, "void do_mute(")
        for bit in ("COMM_NOCHANNELS", "COMM_NOTELL", "COMM_SHOUTBAN", "COMM_NOEMOTE",
                    "COMM_NOSHOUT"):
            self.assertNotIn("SET_BIT( victim->comm, %s )" % bit, mute)
            self.assertNotIn("REMOVE_BIT( victim->comm, %s )" % bit, mute)

    def test_every_restriction_check_also_asks_mute(self) -> None:
        for name in ("act_comm.c", "interp.c"):
            source = (ROOT / "src" / name).read_text(encoding="latin-1")
            for match in re.finditer(r"if *\(([^\n]*COMM_(NOCHANNELS|NOTELL|NOEMOTE|SHOUTBAN)[^\n]*)", source):
                line = match.group(1)
                if "victim->comm" in line or "send_to_char" in source[match.end():match.end() + 60] \
                        and "cannot" in source[match.end():match.end() + 60]:
                    continue    # a staff toggle, or CHANNELS listing the bits
                self.assertIn("COMM_BARRED", line, "%s: %s" % (name, line))

    def test_victim_outranks_is_rank_protects(self) -> None:
        wiz = (ROOT / "src" / "act_wiz.c").read_text(encoding="latin-1")
        body = function_body(wiz, "static bool victim_outranks(")
        self.assertIn("return rank_protects( ch, who );", body)
        self.assertNotIn(">", body.replace("->", ""))

    def test_slow_takes_speed_only_past_the_safety_check(self) -> None:
        magic = (ROOT / "src" / "magic.c").read_text(encoding="latin-1")
        body = function_body(magic, "void spell_slow(")
        self.assertLess(body.index("is_safe_spell(ch,victim,false)"),
                        body.index("REMOVE_BIT(victim->off_flags,OFF_FAST)"))

    def test_travel_spells_end_the_pets_fight_before_moving_it(self) -> None:
        for name, signature in (("magic2.c", "void spell_earth_travel("),
                                ("magic.c", "void spell_gate("),
                                ("magic2.c", "void do_astral_walk(")):
            source = (ROOT / "src" / name).read_text(encoding="latin-1")
            body = function_body(source, signature)
            self.assertLess(body.index("stop_fighting( ch->pet, true );"),
                            body.index("char_from_room(ch->pet);"), signature)


@unittest.skipIf(SKIP is not None, SKIP or "")
class ShoutBanMigrationTests(unittest.TestCase):
    def test_old_noshout_moves_to_the_ban_only_with_evidence(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zsbstaff", Levl=69, Room=TEMPLE)
            cases = {
                "Zsbplain": NOSHOUT,                                   # alone: preference
                "Zsbtell": NOSHOUT | NOTELL,                          # NOTELL beside it
                "Zsbchan": NOSHOUT | NOCHANNELS,                      # NOCHANNELS beside it
                "Zsbmute": NOSHOUT | MUTE | NOCHANNELS | NOTELL | NOEMOTE,  # an old MUTE
                "Zsbnone": 0,                                         # nothing to do
            }
            for name, bits in cases.items():
                make(mud, name, Levl=10, Room=TEMPLE)
                plant_old_comm(mud, name, bits)

            with mud.connect(timeout=120) as staff:
                login(staff, "Zsbstaff", PW)
                staff.sync("scroll 0")
                for name in cases:
                    with mud.connect(timeout=120) as pc:
                        login(pc, name, PW)
                        pc.sync("scroll 0")
                        if name == "Zsbplain":
                            # Kept as their own setting: SHOUT alone turns it off.
                            self.assertIn("hear shouts again", pc.sync("shout"))
                            self.assertIn("You shout 'free'", pc.sync("shout free"))
                        elif name == "Zsbnone":
                            self.assertIn("You shout 'free'", pc.sync("shout free"))
                        else:
                            # The ban: SHOUT alone toggles hearing and nothing else.
                            self.assertIn("no longer hear shouts", pc.sync("shout"))
                            self.assertIn("hear shouts again", pc.sync("shout"))
                            self.assertIn("You can't shout.", pc.sync("shout banned"))
                        pc.send("quit")
                        self.assertTrue(pc.wait_closed())
                for name in cases:
                    self.assertIn(FIX, saved(mud, name))

                comm = {name: saved_comm(mud, name) for name in cases}
                for name in ("Zsbtell", "Zsbchan", "Zsbmute"):
                    self.assertTrue(comm[name] & SHOUTBAN, name)
                    self.assertFalse(comm[name] & NOSHOUT, name)
                self.assertFalse(comm["Zsbplain"] & SHOUTBAN)
                self.assertFalse(comm["Zsbnone"] & (SHOUTBAN | NOSHOUT))

                log = server_log(mud)
                self.assertIn("Shout ban: Zsbtell's saved NOSHOUT stood with notell", log)
                self.assertIn("Shout ban: Zsbchan's saved NOSHOUT stood with nochannels", log)
                self.assertIn("Shout ban: Zsbmute's saved NOSHOUT stood with mute notell "
                              "noemote nochannels", log)
                self.assertIn("Shout ban check: Zsbplain has shouts off", log)
                self.assertNotIn("Zsbnone", " ".join(re.findall(r"Shout ban[^\n]*", log)))

                # Once only: the plain one, shouts off again, logs nothing more.
                with mud.connect(timeout=120) as pc:
                    login(pc, "Zsbplain", PW)
                    pc.sync("scroll 0")
                    self.assertIn("no longer hear shouts", pc.sync("shout"))
                    pc.send("quit")
                    self.assertTrue(pc.wait_closed())
                with mud.connect(timeout=120) as pc:
                    login(pc, "Zsbplain", PW)
                    pc.sync("scroll 0")
                self.assertEqual(1, server_log(mud).count("Shout ban check: Zsbplain"))

                # The old MUTE: UNMUTE leaves the bits it carried, and says so.
                with mud.connect(timeout=120) as pc:
                    login(pc, "Zsbmute", PW)
                    pc.sync("scroll 0")
                    said = staff.must("mute zsbmute", "Mute removed from Zsbmute")
                    self.assertIn("Still set on Zsbmute, each lifted by its own command: "
                                  "nochannels notell noshout noemote.", said)
                    self.assertIn("You say 'hello'", pc.sync("say hello"))
                    self.assertIn("You can't shout.", pc.sync("shout hello"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class IndependentRestrictionTests(unittest.TestCase):
    def test_mute_and_the_separate_restrictions_do_not_undo_each_other(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zirstaff", Levl=69, Room=TEMPLE)
            make(mud, "Zirloud", Levl=10, Room=TEMPLE)
            make(mud, "Zirfriend", Levl=10, Room=TEMPLE)
            with mud.connect(timeout=120) as staff, mud.connect(timeout=120) as friend:
                login(staff, "Zirstaff", PW)
                login(friend, "Zirfriend", PW)
                staff.sync("scroll 0")
                friend.sync("scroll 0")
                pc = mud.connect(timeout=120)
                login(pc, "Zirloud", PW)
                pc.sync("scroll 0")

                # NOSHOUT, MUTE, save and reload, UNMUTE: the shout ban stays.
                staff.must("noshout zirloud", "NO_SHOUT flag set on Zirloud")
                staff.must("mute zirloud", "Zirloud has been muted")
                # Everything those bits guard refuses under MUTE alone.
                self.assertIn("silenced you", pc.sync("say quiet"))
                self.assertIn("didn't get through", pc.sync("tell zirfriend hi"))
                self.assertIn("revoked your channel", pc.sync("gossip hi"))
                self.assertIn("can't show your emotions", pc.sync("emote waves"))
                self.assertIn("anti-social", pc.sync("smile"))
                self.assertIn("You can't yell.", pc.sync("yell hi"))
                pc = relog(mud, pc, "Zirloud")
                self.assertIn("silenced you", pc.sync("say still"))
                said = staff.must("mute zirloud", "Mute removed from Zirloud")
                self.assertIn("each lifted by its own command: noshout.", said)
                self.assertIn("You say 'free'", pc.sync("say free"))
                self.assertIn("You tell", pc.sync("tell zirfriend free"))
                self.assertIn("You can't shout.", pc.sync("shout free"))
                pc = relog(mud, pc, "Zirloud")
                self.assertIn("You can't shout.", pc.sync("shout still"))
                staff.must("noshout zirloud", "NO_SHOUT flag removed from Zirloud")
                self.assertIn("You shout 'free'", pc.sync("shout free"))

                # MUTE, NOTELL, save and reload, UNMUTE: NOTELL stays.
                staff.must("mute zirloud", "Zirloud has been muted")
                staff.must("notell zirloud", "can no longer send tells")
                pc = relog(mud, pc, "Zirloud")
                self.assertIn("You are muted", pc.sync("channels"))
                comm = saved_comm(mud, "Zirloud")
                self.assertTrue(comm & MUTE and comm & NOTELL)
                self.assertFalse(comm & (NOCHANNELS | NOEMOTE))
                staff.must("mute zirloud", "Mute removed from Zirloud")
                self.assertIn("You say 'free'", pc.sync("say free"))
                self.assertIn("didn't get through", pc.sync("tell zirfriend hi"))
                self.assertIn("You shout 'loud'", pc.sync("shout loud"))
                pc = relog(mud, pc, "Zirloud")
                self.assertIn("didn't get through", pc.sync("tell zirfriend hi"))
                staff.must("notell zirloud", "may send tells again")
                self.assertIn("You tell", pc.sync("tell zirfriend hi"))
                pc.close()


@unittest.skipIf(SKIP is not None, SKIP or "")
class RankRuleTests(unittest.TestCase):
    # Every one of them is open to trust 68, so the pair is two 68s.
    GUARDED = ("transfer zrksame", "drag zrksame", "itrans zrksame",
               "fling zrksame", "string char zrksame short a fool",
               "gather sword zrksame", "empower zrksame", "titanic zrksame",
               "duel zrksame zrkmort", "dump zrksame")

    def test_equal_rank_is_protected_below_implementor(self) -> None:
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zrkfirst", Levl=68, Room=TEMPLE)
            make(mud, "Zrksame", Levl=68, Room=FIELD)
            make(mud, "Zrkhigh", Levl=69, Room=FIELD)
            make(mud, "Zrkmort", Levl=20, Room=FIELD)
            make(mud, "Zrkimpa", Levl=70, Room=TEMPLE)
            make(mud, "Zrkimpb", Levl=70, Room=FIELD)
            names = ("Zrkfirst", "Zrksame", "Zrkhigh", "Zrkmort", "Zrkimpa", "Zrkimpb")
            clients = {name: mud.connect(timeout=120) for name in names}
            try:
                for name, client in clients.items():
                    login(client, name, PW)
                    client.sync("scroll 0")
                first, same, high = clients["Zrkfirst"], clients["Zrksame"], clients["Zrkhigh"]

                for command in self.GUARDED:
                    self.assertIn("You failed.", first.sync(command), command)
                self.assertNotIn("a fool", same.sync("score"))
                self.assertIn("Zrksame", same.sync("who"), "still connected")
                self.assertIn("Zrksame", first.sync("where zrksame"))
                self.assertNotIn("Temple", " ".join(
                    line for line in first.sync("where zrksame").split("\n") if "Zrksame" in line))

                # The higher rank acts on the lower; implementors on each other.
                self.assertIn("Ok.", high.sync("transfer zrksame"))
                self.assertIn("Ok.", clients["Zrkimpa"].sync("transfer zrkimpb"))

                # A staff member switched into a mobile answers by their own rank.
                same.must("load mob %d" % SPARRING_GUARD, "You create a sparring guard")
                same.must("switch sparring", "Possessed")
                self.assertIn("You failed.", first.sync("transfer sparring"))
                self.assertIn("You failed.", first.sync("dump sparring"))
                self.assertIn("Ok.", high.sync("transfer sparring"))
            finally:
                for client in clients.values():
                    client.close()

    def test_nobody_but_the_founder_moves_the_founder(self) -> None:
        with LiveMud() as mud:
            make(mud, "Killuminati", Levl=70, Room=TEMPLE)
            make(mud, "Zrkcreator", Levl=70, Room=FIELD, Creator=1)
            with mud.connect(timeout=120) as founder, mud.connect(timeout=120) as creator:
                login(founder, "Killuminati", PW)
                login(creator, "Zrkcreator", PW)
                founder.sync("scroll 0")
                creator.sync("scroll 0")
                for command in ("transfer killuminati", "drag killuminati",
                                "string char killuminati short a fool"):
                    self.assertIn("You failed.", creator.sync(command), command)
                self.assertIn("Ok.", founder.sync("transfer zrkcreator"))


@unittest.skipIf(SKIP is not None, SKIP or "")
class SlowOrderTests(unittest.TestCase):
    def test_a_protected_fast_mobile_keeps_its_speed(self) -> None:
        with LiveMud() as mud:
            make(mud, "Zslcaster", Levl=69, Room=TEMPLE,
                 HMV="2000 2000 2000 2000 500 500", HMVP="2000 2000 500")
            give_skills(mud, "Zslcaster", "slow")
            with mud.connect(timeout=120) as staff:
                login(staff, "Zslcaster", PW)
                staff.sync("scroll 0")
                staff.must("load mob %d" % BAT, "You create")
                self.assertRegex(staff.sync("stat mob bat"), r"Offense:[^\n]*\bfast\b")
                # The Temple refuses the spell: the bat keeps its speed.
                self.assertIn("You are unable to affect your victim.", staff.sync("cast slow bat"))
                self.assertRegex(staff.sync("stat mob bat"), r"Offense:[^\n]*\bfast\b")

                # Where the spell is let through, the speed goes as before.
                staff.must("goto %d" % FIELD, "")
                staff.must("load mob %d" % BAT, "You create")
                self.assertIn("slows down", staff.sync("cast slow bat"))
                self.assertNotRegex(staff.sync("stat mob bat"), r"Offense:[^\n]*\bfast\b")


@unittest.skipIf(SKIP is not None, SKIP or "")
class TravelPetFightTests(unittest.TestCase):
    def travel(self, spell: str) -> None:
        # The fixture's sparring guard: a sentinel that starts no fight of
        # its own and never flees, so it is fighting the pony when asked.
        with LiveMud(fixtures=True) as mud:
            make(mud, "Zetcaster", Levl=69, Room=FIELD,
                 HMV="2000 2000 2000 2000 500 500", HMVP="2000 2000 500")
            give_skills(mud, "Zetcaster", spell)
            plant_pet(mud, "Zetcaster", "zetpony")
            make(mud, "Zettarget", Levl=20, Room=TEMPLE)
            with mud.connect(timeout=120) as caster, mud.connect(timeout=120) as target:
                login(caster, "Zetcaster", PW)
                login(target, "Zettarget", PW)
                caster.sync("scroll 0")
                target.sync("scroll 0")
                if "no longer immune" not in target.sync("nosummon").lower():
                    target.sync("nosummon")
                if "will now assist" in caster.sync("autoassist").lower():
                    caster.sync("autoassist")
                self.assertIn("pony", caster.sync("look").lower())
                caster.must("load mob %d" % SPARRING_GUARD, "You create a sparring guard")
                # A mobile fighting a charmed pet now and then turns on its
                # master (damage(), one blow in eight), and a caster in a
                # fight cannot cast: start the fight again until the spell
                # goes out with only the pet fighting. Asked at once after,
                # before a combat round could tidy it up.
                left = {"earth travel": "You sink into the earth.",
                        "gate": "You step through a gate and vanish."}[spell]
                for _ in range(8):
                    caster.sync("peace")
                    caster.sync("force sparring kill zetpony")
                    self.assertRegex(caster.sync("stat mob zetpony"),
                                     r"Fighting: (?!\(none\))")
                    cast = caster.sync("cast '%s' zettarget" % spell)
                    if left in cast:
                        break
                else:
                    self.fail("the spell never went out: " + cast)
                pony = caster.sync("stat mob zetpony")
                self.assertRegex(pony, r"Room: %d\b" % TEMPLE, cast)
                self.assertIn("Fighting: (none)", pony)
                self.assertIn("Fighting: (none)", caster.sync("stat mob sparring"))

    def test_earth_travel_ends_the_pets_fight(self) -> None:
        self.travel("earth travel")

    def test_gate_ends_the_pets_fight(self) -> None:
        self.travel("gate")


if __name__ == "__main__":
    unittest.main()
