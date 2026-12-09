# Times of Chaos Documentation

Welcome to the maintained documentation for Times of Chaos. Recounted on
2026-11-30, the world inventory is 102 listed area entries, 7,766 rooms, 2,509
mobiles, and 3,767 objects; `../merc --check-area` and `scripts/area_lint.py`
give the current figures. The live game runs on Oracle Cloud (`timesofchaos.com`); see
[Disaster Recovery](disaster-recovery.md) for deploys and recovery.

## Players

- [Player Guide](player-guide.md) - connection, creation, classes, races,
  movement, combat, leveling, guilds, remorts, equipment, economy, groups,
  quests, Hyrule, saving, and troubleshooting
- [Game Client Guide](game-client-guide.md) - browser play, ANSI terminal,
  aliases, transcripts, mobile controls, and embedded administration
- [Website Accounts & Player Portal](website-accounts.md) - website accounts,
  character linking, Armory, password-free Play, Create Character wizard,
  Prompt Builder, and game password reset
- [Player Command Reference](player-command-reference.md) - commands grouped by
  purpose with important syntax and restrictions
- [Psionics Guide](psionics.md) - all 17 powers, costs, defenses, travel
  restrictions, and remort granting rules
- [Achievement System](achievements.md) - the full catalog of accomplishments (408 on 2026-11-30) covering points,
  levels, bosses, relics, crafting, economy, unusual deaths, and Hyrule completion
- [Advanced Gear Comparison](gear-comparison.md) - `compare` focuses,
  percentages, profile inference, modeled stats, and limitations
- [Gear Guide](gear-guide.md) - what hitroll, damroll, armour class, saves,
  pools, weapon flags and worn spells do in numbers, and what each class
  should look for on gear
- [Hyrule: First Quest](hyrule-area.md) - entry/exit, level bands, overworld,
  dungeons, maps, compasses, secrets, bosses, and generated content

## Hosts And Staff

- [Disaster Recovery](disaster-recovery.md) - the current Oracle Cloud host:
  deploys, backups, self-restart, and rebuilding on a fresh machine
- [New Machine Setup](new-machine-setup.md) - full control from any other
  machine: ship by push, set up the SSH key, and recover if the key is lost
- [Mudlet Listing Handoff](../mudlet/listing-submission.md) - readiness checks,
  clean-profile verification, and default-game review
- [Web Admin Guide](web-admin-guide.md) - dashboard authentication, world and
  player inspection, maps, logs, game console, operations, API use, and fixes
- [Install Guide](install-guide.md) - one-command installs on Windows, macOS and
  Linux (Docker or native), updates, backups, promoting your administrator.
- [Hosting Guide](hosting-guide.md) - Docker/native setup, configuration,
  persistence, web API, firewalling, service management, upgrades, backups, and
  troubleshooting
- [Operator Guide](operator-guide.md) - daily checks, diagnostics, planned
  reboot, player restore, moderation, incidents, and maintenance records
- [Security Policy](../.github/SECURITY.md) - Telnet and legacy DES-hash limitations, dashboard exposure,
  token handling, hardening, reporting, and incident response

## Developers

- [Developer Guide](developer-guide.md) - architecture, modules, builds, tests,
  extension points, persistence, generated content, debugging, and release
  checklist
- [Contributing](../.github/CONTRIBUTING.md) - focused contribution and review rules
- [Validation And Area Health](validation-and-area-health.md) - full validation,
  linter issue codes, CI, current warning review, and troubleshooting
- [Code Review Status](code-review.md) - recorded review findings and their
  status
- Design notes in [`notes/`](notes/) - older design records and audits, context
  rather than current behavior
- [Changelog](../CHANGELOG.md) - notable repository changes
- [Agent Instructions](../AGENTS.md) - repository rules for coding agents

## Area Builders

- [In-Game Building Guide](building-guide.md) - building areas, rooms,
  mobiles, objects and resets from inside the game, and the guided BUILD
- [Area Building Guide](area-building-guide.md) - authoritative modern `.are`
  reference, all sections/flags/values, complete template, and validation
- [Hyrule: First Quest](hyrule-area.md) - manifest/generator contract and
  campaign-specific validation
- [Validation And Area Health](validation-and-area-health.md) - parser/reference
  checks and topology/source findings

## Historical Area References

These pages preserve older builder documentation and examples. The modern
[Area Building Guide](area-building-guide.md) is authoritative wherever the
pages disagree.

- [AREAS](AREAS.md)
- [MOBS](MOBS.md)
- [MOB HP And Damage](MOBS-HP-&-DAMAGE.md)
- [OBJECTS](OBJECTS.md)
- [ROOMS](ROOMS.md)
- [RESETS](RESETS.md)
- [SHOPS](SHOPS.md)
- [SPECIALS](SPECIALS.md)
- [HELPS](HELPS.md)
- [Spell Slots](SPELLSLOT.md)
- [Old And New Values](OLD---NEW-VALUES.md)

## Getting Help

Players should use in-game `help`, `commands`, `bug`, `typo`, and `idea` first.
For repository problems, open a GitHub issue with the revision, platform,
reproduction, expected/actual result, and sanitized logs. Report security issues
privately as described in [SECURITY.md](../.github/SECURITY.md); never post passwords,
hashes, tokens, player files, or private logs.
