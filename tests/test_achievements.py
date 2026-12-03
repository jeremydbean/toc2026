from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

from scripts.build_hyrule_area import BOSS_MOBS
from webadmin.area_parser import AreaParser


ROOT = Path(__file__).resolve().parents[1]
ENTRY_RE = re.compile(
    r'^\s*\{\s*"(?P<key>[^"]+)",\s*'
    r'"(?P<title>[^"]+)",\s*'
    r'"(?P<description>[^"]+)",\s*'
    r'(?P<category>ACH_CAT_[A-Z_]+),\s*'
    r'(?P<points>\d+),\s*'
    r'(?P<hidden>true|false),\s*'
    r'(?P<requirement>ACH_REQ_[A-Z_]+),\s*'
    r'(?P<target>\d+L?|ACHIEVEMENT_EVENT_[A-Z_]+(?: \+ \d+)?),\s*'
    r'(?P<auxiliary>-?\d+|ACH_[A-Z0-9_]+)\s*\},?\s*$',
    re.MULTILINE,
)


class AchievementSystemTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.source = (ROOT / "src" / "achievements.c").read_text(encoding="utf-8")
        cls.merc = (ROOT / "src" / "merc.h").read_text(encoding="utf-8")
        cls.save = (ROOT / "src" / "save.c").read_text(encoding="utf-8")
        cls.comm = (ROOT / "src" / "comm.c").read_text(encoding="utf-8")
        cls.entries = [match.groupdict() for match in ENTRY_RE.finditer(cls.source)]
        cls.area_parser = AreaParser(ROOT / "area")
        cls.area_parser.parse_all()
        cls.manifest = json.loads(
            (ROOT / "data" / "hyrule_first_quest.json").read_text(encoding="utf-8")
        )

    def test_catalog_has_stable_unique_keys_and_fits_reserved_capacity(self) -> None:
        # The hand-written rows live in achievement_base_table; the
        # bestiary's rows are added to a runtime copy at boot.
        table = self.source[self.source.index("achievement_base_table[] ="):]
        table = table[:table.index("\n};\n")]
        self.assertIn("memcpy(achievement_table, achievement_base_table", self.source)
        catalog_lines = re.findall(r'^[ \t]*\{[ \t]*"', table, re.MULTILINE)
        self.assertEqual(len(self.entries), len(catalog_lines))
        # A tripwire, not a limit: it should move only when somebody
        # meant to move it. 127 until 2026-09-28, when exploration went
        # from 3 to 22 and combat from 9 to 15; 196 from 2026-10-01 with
        # Top of the Board, for the training yard's benchmark record;
        # 203 from 2026-10-20 with six daily-quest feats and Well Rested;
        # 378 from 2026-10-25 with the expansion's 175
        # (tests/test_achievement_expansion.py holds those); 386 from
        # 2026-11-01 with the close calls and comedy rows
        # (tests/test_achievement_close_calls.py); 389 from 2026-11-02
        # with the holiday fairs' three (tests/test_holidays.py); 399
        # from 2026-11-12 with the exploration maps' ten
        # (tests/test_exploration_maps.py); 406 from 2026-11-13 with seven
        # more for the maps and the cartographer; 408 the same day with
        # Seeker of Answers and Schooled (tests/test_tutorial.py); 428
        # from 2026-12-02 with the dungeons' twenty (tests/test_dungeon_core.py);
        # 442 the same day with their loot, gems and jeweler's fourteen
        # (tests/test_dungeon_phase2b.py); 451 with dungeons phase 2a's
        # nine (tests/test_dungeon_phase2a.py); 456 with five more themes'
        # five (tests/test_dungeon_themes_more.py); 460 with the dungeons'
        # bounties, REFORGE and Dungeon Marks (tests/test_dungeon_renown.py);
        # 464 with Nightmare tiers and the leaderboards' four
        # (tests/test_dungeon_tiers.py); 468 with the dungeon
        # events' four (tests/test_dungeon_events.py); 470 with the item sets'
        # and mastery's two (tests/test_dungeon_sets_mastery.py).
        self.assertEqual(len(self.entries), 470)

        keys = [entry["key"] for entry in self.entries]
        self.assertEqual(len(keys), len(set(keys)))
        self.assertTrue(all(re.fullmatch(r"[a-z0-9-]+", key) for key in keys))

        capacity = int(re.search(r"#define MAX_ACHIEVEMENTS\s+(\d+)", self.merc).group(1))
        self.assertLessEqual(len(self.entries), capacity)

    def test_catalog_supports_all_categories_progress_and_hidden_unlocks(self) -> None:
        self.assertEqual(
            {entry["category"] for entry in self.entries},
            {
                "ACH_CAT_CHARACTER",
                "ACH_CAT_COMBAT",
                "ACH_CAT_ENCOUNTERS",
                "ACH_CAT_QUESTS",
                "ACH_CAT_EXPLORATION",
                "ACH_CAT_COLLECTION",
                "ACH_CAT_CRAFTING",
                "ACH_CAT_MISADVENTURE",
                "ACH_CAT_ECONOMY",
                "ACH_CAT_HYRULE",
                "ACH_CAT_DUNGEON",
            },
        )
        self.assertGreaterEqual(
            sum(entry["hidden"] == "true" for entry in self.entries), 2
        )
        self.assertTrue(all(int(entry["points"]) > 0 for entry in self.entries))
        self.assertIn("achievement_progress", self.source)
        self.assertIn("achievement_format_date", self.source)
        # Another tripwire. 16 until 2026-09-29, when the bank, purse
        # and casino ladders each gained rungs above their old top; 37
        # from 2026-10-25 with Vesh, the stash and repairs.
        self.assertEqual(
            sum(entry["category"] == "ACH_CAT_ECONOMY" for entry in self.entries),
            37,
        )

    def test_summary_is_compact_and_paged_colors_are_converted(self) -> None:
        pager = self.comm.split("void page_to_char", 1)[1].split(
            "void show_string", 1
        )[0]

        self.assertIn("color_convert( txt, ch, color_is_enabled( ch ), &colorized )", pager)
        self.assertIn("page_text = dstring_cstr( &colorized )", pager)
        self.assertIn("safe_strcat(ptr, total_len, page_text)", pager)
        self.assertIn("category += 2", self.source)
        self.assertIn("Progress by category (earned/total, points)", self.source)
        self.assertNotIn("Categories: Character", self.source)

    def test_hyrule_boss_achievements_match_generated_dungeon_contract(self) -> None:
        actual = {
            int(entry["auxiliary"]): int(entry["target"])
            for entry in self.entries
            if entry["requirement"] == "ACH_REQ_BOSS"
            and entry["category"] == "ACH_CAT_HYRULE"
        }
        expected = {
            dungeon["boss_vnum"]: BOSS_MOBS[dungeon["level"]]
            for dungeon in self.manifest["dungeons"]
        }
        self.assertEqual(actual, expected)
        self.assertIn("is_same_group(member, credit)", self.source)

    def test_world_bosses_exist_at_their_catalog_rooms(self) -> None:
        entries = [
            entry
            for entry in self.entries
            if entry["requirement"] == "ACH_REQ_BOSS"
            and entry["category"] == "ACH_CAT_ENCOUNTERS"
        ]
        # 17 until 2026-10-25, when five reset bosses and the two holiday
        # bosses joined. The holiday bosses have no reset: season.c sets
        # them down in the Oak Tree Square (EVENT_BOSS_SPAWN_ROOM).
        self.assertEqual(len(entries), 24)
        seasonal = {29910, 29911}

        for entry in entries:
            with self.subTest(key=entry["key"]):
                mob = self.area_parser.mobiles[int(entry["target"])]
                room = int(entry["auxiliary"])
                if mob.vnum in seasonal:
                    self.assertEqual(room, 2401)
                    continue
                # A negative room is "anywhere in this room's area": the
                # Prince is WIMPY and may die where he fled to.
                self.assertIn(abs(room), mob.spawn_rooms)
                self.assertGreaterEqual(mob.level, 57)

    def test_rare_collection_items_exist(self) -> None:
        entries = [
            entry
            for entry in self.entries
            if entry["requirement"] == "ACH_REQ_OBJECT"
            and entry["category"] == "ACH_CAT_COLLECTION"
        ]
        # 17 until 2026-10-25; the old metas still count those 17 alone.
        self.assertEqual(len(entries), 33)
        for entry in entries:
            with self.subTest(key=entry["key"]):
                self.assertIn(int(entry["target"]), self.area_parser.objects)

    def test_save_format_uses_stable_keys_and_persistent_progress_fields(self) -> None:
        for keyword in (
            "Achv",
            "AchKills",
            "AchQuests",
            "AchDeaths",
            "AchExplore",
            "AchMaps",
            "AchCompass",
            "AchTriforce",
        ):
            with self.subTest(keyword=keyword):
                self.assertIn(keyword, self.source + self.save)

        self.assertIn("achievement_table[index].key", self.source)
        self.assertIn("achievement_index_by_key", self.source)
        self.assertIn("achievement_write_char( ch, fp )", self.save)
        self.assertIn("achievement_load_earned( ch, achievement_key, earned )", self.save)

    def test_all_primary_player_events_are_wired(self) -> None:
        fight = (ROOT / "src" / "fight.c").read_text(encoding="utf-8")
        quest = (ROOT / "src" / "quest.c").read_text(encoding="utf-8")
        handler = (ROOT / "src" / "handler.c").read_text(encoding="utf-8")
        act_obj = (ROOT / "src" / "act_obj.c").read_text(encoding="utf-8")
        magic2 = (ROOT / "src" / "magic2.c").read_text(encoding="utf-8")
        update = (ROOT / "src" / "update.c").read_text(encoding="utf-8")
        comm = (ROOT / "src" / "comm.c").read_text(encoding="utf-8")
        interp = (ROOT / "src" / "interp.c").read_text(encoding="utf-8")
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")

        self.assertIn("achievement_record_kill(ch, victim)", fight)
        self.assertIn("achievement_record_death( victim )", fight)
        # Both ways a player kills a player (damage and fatality) keep one
        # book, record_player_kill, which checks the killer's achievements.
        book = fight[fight.index("void record_player_kill("):]
        book = book[:book.index("\n}\n")]
        self.assertIn("achievement_check_state(ch, true)", book)
        self.assertEqual(fight.count("record_player_kill( ch, victim );"), 2)
        # One call in each of the two ways a quest is completed: an
        # ordinary quest and a daily (2026-10-20), never two in one.
        self.assertEqual(quest.count("achievement_record_quest(ch)"), 2)
        # The ordinary quest's work is in its _body; the wrapper only adds
        # the after-quest snapshot (2026-10-23).
        for completion in ("static void complete_automatic_quest_body(", "static void complete_daily_quest("):
            fn = quest[quest.index(completion):]
            fn = fn[:fn.index("\n}\n")]
            self.assertEqual(fn.count("achievement_record_quest(ch)"), 1, completion)
        for event in ("ACHIEVEMENT_EVENT_DAILY_QUEST", "ACHIEVEMENT_EVENT_DAILY_SET",
                      "ACHIEVEMENT_EVENT_DAILY_STREAK_WEEK", "ACHIEVEMENT_EVENT_DAILY_STREAK_MONTH",
                      "ACHIEVEMENT_EVENT_DAILY_STREAK_HUNDRED", "ACHIEVEMENT_EVENT_DAILY_TRAIN"):
            self.assertIn(event, quest)
        self.assertIn("ACHIEVEMENT_EVENT_WELL_RESTED",
                      (ROOT / "src" / "rested.c").read_text(encoding="latin-1"))
        for event in (
            "ACHIEVEMENT_EVENT_QUEST_RUSH",
            "ACHIEVEMENT_EVENT_QUEST_LAST_MINUTE",
            "ACHIEVEMENT_EVENT_QUEST_GAMBLE_WIN",
        ):
            with self.subTest(event=event):
                self.assertIn(event, quest)
        for event in (
            "ACHIEVEMENT_EVENT_BANK_DEPOSIT",
            "ACHIEVEMENT_EVENT_SLOTS_JACKPOT",
            "ACHIEVEMENT_EVENT_ROULETTE_STRAIGHT",
            "ACHIEVEMENT_EVENT_POKER_ROYAL_FLUSH",
        ):
            with self.subTest(event=event):
                self.assertIn(event, act_obj)
        for event in (
            "ACHIEVEMENT_EVENT_BANK_INTEREST",
            "ACHIEVEMENT_EVENT_BANK_WEEK_INTEREST",
        ):
            with self.subTest(event=event):
                self.assertIn(event, update)
        self.assertIn("achievement_check_economy", self.source)
        self.assertIn("achievement_record_room(ch, pRoomIndex->vnum", handler)
        self.assertIn("achievement_record_object(ch, obj->pIndexData->vnum", handler)
        self.assertIn("ACHIEVEMENT_EVENT_DEATH_ITEM", handler)
        self.assertIn("ACHIEVEMENT_EVENT_PUZZLE_TRAP", act_obj)
        for event in (
            "ACHIEVEMENT_EVENT_BREW",
            "ACHIEVEMENT_EVENT_CONCOCT",
            "ACHIEVEMENT_EVENT_SCRIBE",
            "ACHIEVEMENT_EVENT_FARSLAY_SCROLL",
            "ACHIEVEMENT_EVENT_FARSLAYED",
            "ACHIEVEMENT_EVENT_FARSLAY_BACKFIRE",
            "ACHIEVEMENT_EVENT_FARSLAY_KILL",
            "ACHIEVEMENT_EVENT_DEATH_RAY",
        ):
            with self.subTest(event=event):
                self.assertIn(event, magic2)
        self.assertIn('{ "vengence", NULL, NULL }, "deadly black"', magic2)
        self.assertNotIn('skill_lookup("csst")', magic2)
        self.assertIn("achievement_check_state(ch, true)", update)
        self.assertIn("ACHIEVEMENT_EVENT_DEATH_TRAP", update)
        self.assertIn("achievement_check_state(ch, false)", comm)
        self.assertRegex(interp, r'"achievements"\s*,\s*do_achievements')
        self.assertIn("src/achievements.c", cmake)

    def test_every_exploration_room_is_somewhere_a_player_can_walk(self) -> None:
        """An achievement for a room nobody can reach is not content.

        Each one is the destination of a published route, so the route
        walker has already proved there is a way there from the Oak Tree
        Square. Hyrule is the exception: it is entered by the arcade
        cabinet rather than on foot.
        """
        import json

        source = (ROOT / "src" / "achievements.c").read_text(encoding="utf-8")
        rooms = set()
        for line in source.splitlines():
            if "ACH_REQ_ROOM" not in line or not line.strip().startswith("{"):
                continue
            tail = line.split("ACH_REQ_ROOM", 1)[1]
            rooms.add(int(tail.split(",")[1]))

        published = json.loads(
            (ROOT / "webadmin" / "directions.json").read_text("utf-8"))
        reachable = {r["vnum"] for r in published["routes"]}
        reachable |= {r["vnum"] for r in published.get("legacy", [])}
        # Hyrule is reached through the arcade cabinet, not on foot.
        hyrule = {v for v in rooms if 30000 <= v < 31000}

        self.assertGreater(len(rooms), 15, "exploration went missing")
        self.assertEqual(set(), (rooms - hyrule) - reachable)

    def test_player_help_and_documentation_are_present(self) -> None:
        command_help = (ROOT / "area" / "commands.are").read_text(encoding="latin-1")
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        guide = (ROOT / "wiki" / "achievements.md").read_text(encoding="utf-8")

        self.assertIn("0 ACHIEVEMENT ACHIEVEMENTS~", command_help)
        self.assertIn("MISADVENTURE, ECONOMY, HYRULE, BESTIARY and\nDUNGEONS", command_help)
        self.assertIn("wiki/achievements.md", readme)
        # The README's count follows the catalog, so the two cannot drift.
        self.assertIn(f"{len(self.entries)}-achievement", readme)
        self.assertIn("Existing Characters", guide)
        self.assertIn("lifetime mobile-kill", guide)


if __name__ == "__main__":
    unittest.main()
