# Barnabots: how to work in this repository

Offline bots for Max Payne 3 multiplayer. Every session that works here reads this file. Where a skill or an older
plan says otherwise, this file wins; say so in your report, so the skill can be updated.

## The goal and who judges it

The bots are good when the owner enjoys playing against them in their own LAN matches and they fight the way Max
Payne 3 players do. The owner's own match is the judge. Nothing else is.

- A change is not done while it runs only with lab words. Say "lab only" in the first line of the report.
- After each real change, put it in the owner's own game (with a setting to go back) and ask for one 10-minute match.
  Read their `MP3Kex.log` before asking what they saw.
- A film or a blind review finds oddities to look into. It is never a score to reach and never a reason to keep a change.
- A picture proves that a thing happens. It does not prove that the bots play better.

## The number between the owner's matches

`won` in `tools/scorecard.py`: the share of its fights to the death that a bot won, from the game's own scoreboard.

- Judge a change with split matches and `tools/ab.py <ledger> --word <word> --about won`. Add `--adds` when the word
  switches the new way on (the tool's default is a word that brings the old way back).
- Run both sides: as many matches with `<word>-a` as with `<word>-b`. A bot's skill and style go with its slot (with
  nothing split, slot 3 wins 62% of its fights and slot 2 wins 40%), so one side alone proves nothing and the tool
  answers MORE RUNS.
- No KEEP or DROP before about 15 matches in all. Fewer is "not known yet", and the report says so.
- Report the difference with its range, never a K/D from two matches.
- One lab at a time on the PC while these matches run.
- A change that wins nothing and makes `wedged`, `stoods` or `stops4` worse is dropped.

## Experiments leave nothing behind

- An experiment lives on its own branch (`try/<word>`) with one lab word to split the arms. `staging` holds only what
  was kept.
- KEEP: merge it with the lab word and the old way removed. DROP: delete the branch. Nothing is kept "for later".
- A bug fix gets no old-way switch.
- The count of lab words goes down, not up. It was 311 on 2026-12-19
  (`grep -ohE 'LabOption\("[a-z0-9-]+"\)' *.cpp *.inc *.h | sort -u | wc -l`). Give the count in each report.

## One brain

Five generations of bot logic are compiled in: classic, the 2.0 mind, four styles, four architectures and hard cover.
No sixth is added beside them. Once the owner has played the recommended setup and chosen, the others are removed,
together with the checks that pin them.

## Work from the ground up

Body and walking, then aim, then movement in a fight, then decisions, then extras (cover poses, dives, Bursts).
Don't build on a layer that still fails: while bots freeze or get wedged several times a match, that is the work.

## Tests

- Behaviour is tested by playing it: a scenario in the stand-in game (`sim/`) or a numeric test like `test/aim_test.cpp`.
- No new check that reads the code's text for a behaviour (`test/*_rules_test.py`). The ones there are deleted
  together with the code they pin. The safety checks stay: `lab_gate_test` and `quit_rules_test`.
- `bash test/run.sh` passes before any deploy.

## Size

The bot logic is one unit of about 18,000 lines (`squad.cpp` and the `.inc` files it takes in). A change that adds
lines says which lines it removes. Simplifying means deleting a way of doing things, not tidying a function.

## One outcome per thread

Stop and show the owner the plan before building, and again at the first change they can play. When a message asks
for several things at once, say which one comes first and why, and leave the rest for its own thread.

## What stays as it was

Tests are headless, the game stays offline, nothing is deployed while the owner plays, and no game files or personal
data go into this public repository. The lab procedures are in the skills `mp3-lab-ready`, `mp3-lab-run` and
`mp3-build-deploy`.
