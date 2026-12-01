# Max Payne 3 KEX

Offline bots for Max Payne 3 multiplayer. Host a LAN match alone and the empty slots fill with bots that fight, chat and score like players. The game itself never goes on the internet.

**Status: in development.** The features below have run in test matches, except those marked *(new)*: those are written and build, and are being tested now. "Not done yet" lists what is still missing.

## Features

### Matches and modes

- **Bots in LAN matches.** Up to 15 bots join the match you host from MULTIPLAYER > LAN. They take real player slots, so the game's own rules, spawn points, scoreboard and HUD handle them.
- **Game modes.** Deathmatch with its variants (Payne Killer, Marked Man, Run and Stun, Time Attack), Team Deathmatch and Gang Wars.
  - In Payne Killer a bot can become Max or Passos and gets their weapons, *(new)* and their look.
  - In Run and Stun a bot can be the stunner, *(new)* with the stunner's look.
  - In Gang Wars bots fetch and carry the bags, go for the checkpoints, plant, guard and defuse the bombs, and go for the hidden target. *(new)* In turf and total turf rounds they spread over the territories. In delivery rounds one carrier per team takes the bag to the drop-off. In last man standing rounds they stay with a team mate and the last one holds a strong spot.
- **Dead Men Walking.** The co-op mode is in the LAN list (Soft Lock and Free Aim), with its own card and both maps, Hoboken Alleys and Tietê River Docks. The game leaves it out of LAN; the plugin adds it from the game's own data and texts. One bot joins you as your partner.
  - It keeps beside you, aims where you look, and fights the mode's own enemies near you. It holds its ground within a few metres of you rather than charging, and takes cover or falls back to you when hurt.
  - When you are captured it comes to free you, and when it is captured it waits for you to free it.
- *(new)* **Even teams.** In team modes one bot more joins when needed, so both teams have as many players.

### How bots play

- **Difficulty.** Six steps, a mix of them, and *(new)* Match Me: Fugitive, Hard-Boiled, Dead on Arrival, Hardcore, Old School, New York Minute, Mixed, Match Me.
  - A step sets reaction time, how a bot fires, how steady its aim is, how well it sees and hears, how it moves in a fight, and when it gives up a lost fight.
  - Match Me follows your results: the bots get better when you win and easier when you lose.
- **Levels.** Every bot has a level inside the range of its difficulty. The scoreboard shows it in the rank badge, with the bot's crew tag.
- **Movement in a fight.** No bot stands still and shoots. After a burst it moves on with its gun on the opponent. Better bots are harder to read, turn round when hit, and step out of sight when hurt.
- *(new)* **The player's toolkit.**
  - Loadouts like a player's of the bot's level: weapon ranks, attachments, a second gun, body armour, items and weight.
  - Bursts (Bullet Time, Big Dog and the others) with adrenaline from kills.
  - Rolls and firing from a crouch. (The grab finisher stays in the lab only: the game's own grab task can freeze the game.)
  - Grenade kinds, thrown by hand.
  - Voice taunts.
  - Your bullet time slows the bots down.
- *(new)* **Team brain.**
  - Each bot judges its fight before it commits: it can go in, hold an angle, flank, break off, wait for a third party, or lie in wait.
  - Roles: point, partner, support, flanker, anchor and overwatch.
  - Each team has a commander for its plays: pin and flank, crossfire, moving by bounds, gathered pushes and falling back in pairs.
  - Strong spots and a profile per map, learned from matches.
  - Team callouts in the team chat.
- **Characters.** Thirty named bots, half of them with a play style of their own (rusher, anchor, flanker, marksman, scavenger, grenadier, duelist and more), some in a crew. *(new)* BOT KINDS can make every bot play one way.
- **Teamwork.** In team modes bots move in pairs, the first pair with you, help a team mate in a fight and go after whoever killed their partner.
- **Painkillers and looting.** Bots pick up what a fallen fighter left behind and take a painkiller when hurt.
- **Every map.** The multiplayer maps have no navigation data bots can use. *(new)* All eighteen maps the LAN lobby offers come with a walk map learned ahead of time, so bots find their way from the first match. They keep learning as matches are played and remember new routes.

### Like players

- **Chat and moods.** Bots write in the game's text chat. They have moods and hold a grudge against whoever keeps killing them. Rivals from earlier matches greet you as such.
- *(new)* **Vendettas.** A bot that keeps dying to the same player may declare a Vendetta the way players do, and the game shows and settles it. A bot knows when you declare one on it.
- *(new)* **Leaving in a huff.** Once a match at most, a very sore bot leaves the match. A while later another bot takes its place.
- *(new)* **Lobby life.** In the lobby the bots of the next match say hello as they come and goodbye when they go. Some say they are ready.
- **Looks.** In Deathmatch every bot has its own look. In team modes bots wear their gang's colours.
- **Scoreboard.** Bots show on the HUD score bar, the scoreboard, the final score page and the "killed by" screen with their names.
- *(new)* **Experience.** Your experience from a match with bots counts off, as the game gives it, or scaled by how good the bots are (the default).

### Around the game

- **Set up in the game's own menu.** MATCH SETTINGS in the LAN lobby has the bot rows: BOT COUNT, BOT DIFFICULTY and BOT OPTIONS. *(new)* BOT OPTIONS chooses a page of six more rows:
  - **Play:** grenades, teamwork, pro tricks, action focus, Bursts, taunts.
  - **Character:** chat, chat tone, mood, temper, going rogue, Vendettas.
  - **Match:** kinds, even teams, XP for you, regulars, crews, lobby life.
- **Leaving a match.** When the pause menu shows its QUIT box, the bots are taken out of the world first, so the game can close the match cleanly with 15 bots in it.
- **Unlock code.** Type PAINKILLERS in a LAN lobby to open every unlock for that launch. Your profile is copied first and put back afterwards, so nothing from that launch is saved.
- **Offline only.** Bots only run in a LAN session. The plugin does not touch the game's protected code or its anti-cheat, and it never contacts Rockstar's servers.

## Install

1. Put the Win32 `dinput8.dll` of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) into the game folder, next to `MaxPayne3.exe`.
2. Make a folder `plugins` there and copy `MP3Kex.asi` and `MP3KexLogic.dll` into it.
3. Keep the game itself off the internet. Add an outbound and an inbound Windows Firewall rule that blocks `MaxPayne3.exe`. The Rockstar launcher and Steam can stay online.
4. Start the game, choose MULTIPLAYER, then LAN, and host a match.

To remove it, delete `dinput8.dll` and the `plugins` folder. No game file is changed.

## Settings

The menu rows write `plugins\MP3Kex.ini`. You can also edit it by hand; a change counts from the next match. A line that is missing counts as its default.

| Line | Values | Meaning |
| --- | --- | --- |
| `bots = 3` | 0 to 15 | How many bots join |
| `skill = deadonarrival` | fugitive, hardboiled, deadonarrival, hardcore, oldschool, newyorkminute, mixed, matchme | How well they fight |
| `chat = on` | on, off | Whether they write in the text chat |
| `temper = normal` | calm, normal, hot | How fast a bot gets sore |
| `grenades = on` | on, off | Whether bots carry grenades |
| `tone = salty` | clean, salty | How the bots talk in the chat |
| `teamwork = on` | on, off | Pairs, helping a team mate, avenging a partner |
| `tricks = on` | on, off | Whether the best bots use the tricks of strong players |
| `focus = normal` | low, normal, high | How strongly bots are drawn to where the fighting is |
| `rogue = on` | on, off | Whether a sore bot hunts one player, or leaves in a huff |
| `regulars = on` | on, off | Whether mostly the same bots come to every match |
| `crews = on` | on, off | Whether bots show crew tags |
| `bursts = on` | on, off | Whether bots play Bursts |
| `taunts = on` | on, off | Whether bots taunt with their voice |
| `mood = on` | on, off | Whether bots have moods at all |
| `kinds = mixed` | mixed, plain, rushers, marksmen, flankers, anchors, brawlers, objective | Each bot its own way, or all one way |
| `even = on` | on, off | Even teams in team modes |
| `xp = scaled` | off, normal, scaled | Your experience from matches with bots |
| `lobby = on` | on, off | Bots come and go and talk in the lobby |
| `vendettas = on` | on, off | Whether bots declare Vendettas |

## Not done yet

- Bots are not listed in the lobby's player list before a match: the game draws no rows there for slots without a player. The lobby's heading shows their number instead ("LAN - 5 BOTS").
- Bots do not use shootdodge: the game's own shootdodge command does nothing for a body that is not the local player.
- Bots do not vote for the next map: the vote belongs to the game's network session.
- Prone fire has no command for bots; they fire from a crouch instead.
- Whether the game saves experience from LAN matches is still being checked. The plugin log lists every award (`progress:` lines in `plugins\MP3Kex.log`).

## Build

`bash build.sh` with the MinGW cross compiler (`g++-mingw-w64-i686-posix`) writes both files to `build/`. `bash test/run.sh` builds and runs the tests that need no game (Linux `g++`).

## Licence

GPL-3.0. See `LICENSE`.
