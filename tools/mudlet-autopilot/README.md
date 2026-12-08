# Dungeon autopilot for Mudlet

The owner's request (Dec 6, 2026) was a way to watch a real dungeon playthrough in real time without playing it. This Mudlet package plays the logged-in character through the random dungeons on its own:
1. Walks to Hollis Vane's hall from any room within 20 steps, including the death room. From farther away it sends RECALL first.
2. Asks DUNGEON, and sleeps out the 20-minute cooldown if there is one.
3. DUNGEON START.
4. On every floor:
   - takes the warding shrine first, before moving (Normal only: Hard floors have none);
   - walks every room, breadth-first;
   - kills everything that answers to FOE, opening with a backstab for a thief;
   - casts for a caster (a mage, a cleric): it reads SPELLS, opens and fights with the
     strongest attack spell it can pay for, casts a cure below half hp, puts armor,
     shield and other buffs back up between fights, and melees when out of mana;
   - flees and rests when two or more foes are on it below 60% hp;
   - rests in the floor's Healing Room, and eats and drinks there; hurt before it has found it (35% hp or more), it looks in the unentered rooms nearest the entry first, where the game puts it, and only sleeps where it stands when nothing within 4 steps of the entry is left to look in or it is too hurt to walk;
   - wears any dungeon piece the game calls an "Upgrade:";
   - goes straight down the stair once DUNGEON says the floor is cleared.
5. Kills the boss, DUNGEON LEAVE, and starts again.
6. After a death it stands, uses DUNGEON RETURN (from the hall if the game says it's too far), walks back to the corpse, and sends `get all corpse` and `wear all`.

## Install

In Mudlet, connected as the character:

    lua installPackage("/full/path/to/ToCAutopilot.xml")

Or use Package Manager, then Install. Mudlet keeps its own copy. To update it, uninstall `ToCAutopilot` and install it again.

## Commands

| Command | What it does |
| --- | --- |
| `ap start` / `ap start hard` | Run Normal or Hard dungeons |
| `ap stop` | Stop at once |
| `ap status` | Where it is: floor, rooms walked, hp, runs done |
| `ap cast off` | Stop casting (`ap cast on` turns it back on); `ap spells` re-reads SPELLS after practising |
| `ap opener bs` | Open each fight with `bs foe` instead of `kill foe`; falls back to `kill foe` if refused. Thieves get `backstab` without asking; `ap opener none` turns it off, `ap opener` alone goes back to the class default |
| `ap combat bash` | Send a skill every 3 seconds in fights (`ap combat` alone clears it) |
| `ap step 0.5` | Seconds between moves (default 1) |
| `ap rest 60` / `ap flee 25` | HP % thresholds for resting and fleeing |

At start it sends AUTOLIST and turns AUTOLOOT or AUTOGOLD on only if they are off.

It writes one `[autopilot]` line at each change (floor, rest, death, run done) and never starts by itself.

## How it works

- `autopilot.lua` is the brain. It is plain Lua with no Mudlet calls.
- Its inputs:
  - GMCP: `Room.Info` (exits, doors), `Room.Chars`, `Char.Status` (class), `Char.Affects` (buffs up), `Char.Vitals`, `Char.Target`, and `Dungeon.Map`/`Room`/`End` (room kinds: entry, healing, stairs).
  - Text cues: DUNGEON's status lines, the death line, and movement failures.
- `mudlet_glue.lua` wires it to Mudlet's events, a line trigger, a 0.25 s timer and the `ap` alias.
- `gen_paths.py` writes `hall_paths.lua`: each room's first step toward the hall, from the area files (seasonal copies and keyed doors left out). Rerun it when the area around Dresden changes.
- `build.py` joins `hall_paths.lua`, the brain and the glue into `ToCAutopilot.xml`. Run it after editing any of them; `build.py --check` is tested.
- `harness.lua` drives the same brain over stdin/stdout.
- `tests/test_mudlet_autopilot.py`:
  - Always runs `tests/autopilot_spec.lua` and the build check.
  - With `TOC_AUTOPILOT_LIVE=1`, it plays a synthetic level-15 mortal in a disposable local world through floor 1 and down the stair.
  - Set `TOC_AUTOPILOT_FLOORS=99` for a whole run, and `TOC_AUTOPILOT_MINUTES` for the time limit.

## Limits

- The game's own rules apply: levels 5–59, one run every 20 minutes, and no run while an AQUEST contract is out.
- From a room outside the table, if RECALL doesn't land inside it either, the bot says so and stops.
- Locked vault doors are skipped. Secret rooms aren't searched for.
- If the stair's guardian still stands after the floor is walked (10 s), or nothing happens for 2 minutes, it walks the floor again with its map kept, up to three times, then stops and says why.
- It only sees the room it is in, so it can't rest before walking into a pack.
