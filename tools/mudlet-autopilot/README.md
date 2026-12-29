# Times of Chaos — Mudlet Dungeon Autopilot

An automated dungeon runner and leveling companion for **Times of Chaos** in [Mudlet](https://www.mudlet.org/). It walks your character to Hollis Vane's hall, runs random dungeons (Normal, Hard, and Nightmare tiers), manages gear, gems, repairs, and supplies, trains and practices skills/spells/psionics, buys Hero at 50, and can optionally follow a multi-remort class plan all the way to level 59.

---

## Requirements

- **Mudlet** with **GMCP enabled** (*Settings → General → Enable GMCP*, on by default).
- A character who is at least **level 5** (or **level 3+** after a remort) **and already joined to a guild** before starting.
- **Recommended:** **Wear/hold your Mud School Diploma** before starting — the autopilot will automatically protect it and keep it held below level 59 so you get `+10 INT/WIS/CON` on every level-up.

---

## Install in Mudlet

Connect to Times of Chaos in Mudlet (`timesofchaos.com:9443` with Secure/TLS checked, or port `9000`), then paste into Mudlet's command bar:

### Install directly from GitHub (recommended — no git needed)

```lua
lua installPackage("https://raw.githubusercontent.com/jeremydbean/toc2026/main/tools/mudlet-autopilot/ToCAutopilot.xml")
```

Then save the GitHub URL once so future updates are a single command:

```
ap update https://raw.githubusercontent.com/jeremydbean/toc2026/main/tools/mudlet-autopilot/ToCAutopilot.xml
```

After that, anytime a new version is published, just type:

```
ap update
```

### Install from a local checkout

```lua
lua installPackage("/full/path/to/toc2026/tools/mudlet-autopilot/ToCAutopilot.xml")
```

*(You can also install via **Toolbox → Package Manager → Install** and select `ToCAutopilot.xml`.)*

---

## Quick Start

1. **Start running dungeons:**
   ```
   ap start
   ```
2. **Stop at any time:**
   ```
   ap stop
   ```
3. **Check live status or session stats:**
   ```
   ap status
   ap stats
   ```

### Optional: Full Unattended Multi-Remort Setup

If you want the character to auto-reconnect after disconnects/reboots and progress through a specific remort build order:

```
ap relogin <your_password>
ap remort plan t/t w/m necro monk w/c
ap start
```

- `ap relogin <password>` stores the password locally in your Mudlet profile folder (never echoed to the MUD) for auto-reconnect and auto-remort.
- `ap remort plan ...` queues your exact remort order (supports shorthand like `w/w`, `w/c`, `w/m`, `t/t`, `t/w`, `c/c`, `m/m`, `necro`, `monk`, or full `class/guild/race`). Once the final planned life begins, auto-remort turns off automatically so you finish leveling to 59.
- If you do **not** want automatic remorting at level cap, turn it off with `ap remort off`.

---

## What It Does Automatically

- **Dungeon navigation & combat:**
  - Walks to Hollis Vane's hall (`39800`), waits out cooldowns, takes the warding shrine on Normal floors, explores every room breadth-first, kills every `FOE`, kills the boss, and leaves cleanly.
  - Climbs difficulty automatically (`Normal → Hard → Nightmare 1..10`) when `climb` is on, stepping back down if a tier causes too many deaths.
  - Splits crowded rooms (`lure`, bow `shoot`, or `shove`) when `split` is enabled.
  - Uses class openers (`backstab` for thieves, best attack spell for casters), class combat skills (Warrior/Thief/Monk/Psionics), buffs, and in-combat heals (`heal`, `cure critical/serious/light`, healing/mana draughts, potions).
  - Detects weapon-immune foes and swaps to a carried backup weapon.
  - Handles blindness, poison, plague, and curse (casts cures, quaffs potions, or visits the Temple healer).
  - Recovers from death via `DUNGEON RETURN` (or `telekinesis` for psionic characters), loots the corpse, and re-wears gear.
- **Gear, gems, diploma & salvage:**
  - Identifies hidden-affix dungeon drops (`recite sight` or `cast identify`), compares carried drops, and equips upgrades.
  - **2-slot gear aware:** For rings (left/right finger), neck (1/2), and wrists (left/right wrist), removes the weaker slot-2 item before wearing an upgrade so slot 1 is never overwritten by mistake.
  - **Mud School Diploma protection:** Keeps the Mud School Diploma held while below level 59 so every level-up gets `+10 INT/WIS/CON`, and never sells or overwrites it with a `Held` drop.
  - Combines and sockets gems into open sockets, repairs damaged gear at the Weapons Shop, and salvages unworn dungeon gear in the hall (default up to `magic`, plus `rare` if bags fill up).
- **Training, skills, spells & Hero:**
  - Visits your class's stationary trainer (`Kalak`, `Tia`, `David`, `Gioli`), guildmasters, `Freddy` (at Hero 51+), and `Salir` (for psionics) to gain and practice skills/spells.
  - **Skills first:** Saves trains for gaining new class skills, spell groups, and Hero abilities (maximizing your Legacy options at remort) before dumping leftover trains into stats/HP at Dawn once Hero gains are complete.
  - At level 50 with enough QP (`7,000` on life 0, `5,000` on remorts), walks to the Questmaster and buys Hero automatically.

---

## Command Reference

| Command | What it does |
| --- | --- |
| `ap start` / `ap on` | Start running dungeons (auto-climb or Normal) |
| `ap start hard` / `ap start nightmare <N>` | Start in a specific difficulty (`hard`, `nightmare 1`..`10`) |
| `ap stop` / `ap off` | Stop immediately |
| `ap status` / `ap` | Show current state, floor, vitals, runs, and settings |
| `ap stats` | Show session stats (runs, clears, deaths, XP/levels, elapsed time) |
| `ap update [url_or_path]` | Reload/update the package (remembers URL/path after first use) |
| `ap climb on\|off` | Toggle automatic Normal → Hard → Nightmare difficulty climbing |
| `ap split on\|off` | Toggle splitting crowded rooms with lure/bow/shove |
| `ap cast on\|off` | Toggle spellcasting (`ap spells` re-reads `SPELLS` after practicing) |
| `ap opener <cmd>\|none` | Override combat opener (e.g. `ap opener bs`, `ap opener none`, or `ap opener` for class default) |
| `ap combat <skill>` | Send a specific combat skill every 3s (`ap combat` alone restores class auto-skills) |
| `ap gear` | Run an immediate identify / compare / socket / salvage pass |
| `ap salvage off\|junk\|common\|magic\|rare\|epic` | Set highest unworn dungeon quality to auto-salvage in the hall (default `magic`) |
| `ap diploma on\|off` | Keep Mud School Diploma held below level 59 (default `on`) |
| `ap errands on\|off` | Toggle town errands (training, practicing, repairs, supplies, selling) |
| `ap relogin <pw>\|off` | Save password for auto-reconnect and auto-remort (stored locally in Mudlet profile) |
| `ap remort on\|off\|<pw>` | Toggle auto-remort at level cap, or arm with password |
| `ap remort <pw> <class> <guild> <race>` | One-time explicit override for the next remort |
| `ap remort plan <c1> <c2> ...` | Set a persistent ordered remort plan (e.g. `ap remort plan t/t w/m necro monk w/c`) |
| `ap remort plan clear` | Clear custom remort plan and return to default class ladder |
| `ap rest <pct>` / `ap flee <pct>` | Set HP% thresholds for resting (default `60`) and fleeing (default `25`) |
| `ap step <seconds>` | Set delay between movement steps (default `1`) |
| `ap hyrule [combo] [1-9]` | *(Staff/testing only)* Automated Hyrule balance sweep (requires trust 70) |

---

## Architecture & Development

- `autopilot.lua` — Pure Lua 5.1 brain with no Mudlet dependencies. Consumes GMCP (`Room.Info`, `Room.Chars`, `Char.Status`, `Char.Affects`, `Char.Vitals`, `Char.Target`, `Char.Items`, `Dungeon.Map`/`Room`/`End`), text lines, and clock ticks.
- `mudlet_glue.lua` — Wires `autopilot.lua` to Mudlet events, trigger, 0.25s timer, local profile persistence (relogin password, package path, remort plan), and the `ap` alias.
- `hall_paths.lua` / `gen_paths.py` — Precomputed shortest steps back to Hollis Vane's hall (`39800`) from Dresden area files.
- `hyrule_data.lua` / `gen_hyrule.py` — Precomputed Hyrule room graph and progression data for staff testing.
- `build.py` — Bundles `hall_paths.lua`, `hyrule_data.lua`, `autopilot.lua`, and `mudlet_glue.lua` into `ToCAutopilot.xml`. Run after any source edit (`build.py --check` is enforced by CI).
- `tests/autopilot_spec.lua` & `tests/test_mudlet_autopilot.py` — 91 Lua unit specs + package build verification (and optional live dungeon smoke test with `TOC_AUTOPILOT_LIVE=1`).
