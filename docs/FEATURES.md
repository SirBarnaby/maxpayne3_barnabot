# All features in detail

Everything the bots and the plugin do, every setting, the known limits and how to build.
New here? Start with the [README](../README.md).

Offline bots for Max Payne 3 multiplayer. Host a LAN match alone and the empty slots fill with bots that fight, chat and score like players. The game itself never goes on the internet.

**Status: 1.2.0 released; 2.0 in testing on the `staging` branch.** Every feature below has run in test matches on the PC game (Steam, latest patch). The 1.1 and 1.2 additions are marked *(new in 1.1)* and *(new in 1.2)*. The 2.0 additions, marked *(new in 2.0)*, have run in the lab's bot matches and wait for a hand test before the release; `brain = classic` brings 1.2's bots back meanwhile. "Limits" lists what the game does not let a plugin do.

## Features

### Matches and modes

- **Bots in LAN matches.** Up to 15 bots join the match you host from MULTIPLAYER > LAN. They take real player slots, so the game's own rules, spawn points, scoreboard and HUD handle them.
- **Game modes.** Deathmatch with its variants (Payne Killer, Marked Man, Run and Stun, Time Attack), Team Deathmatch and Gang Wars.
  - In Payne Killer a bot can become Max or Passos and gets their weapons and their look.
  - In Run and Stun a bot can be the stunner, with the stunner's look.
  - In Gang Wars bots fetch and carry the bags, go for the checkpoints, plant, guard and defuse the bombs, and go for the hidden target. In turf and total turf rounds they spread over the territories. In delivery rounds one carrier per team takes the bag to the drop-off. In last man standing rounds they stay with a team mate and the last one holds a strong spot.
- **Dead Men Walking.** The co-op mode is in the LAN list (Soft Lock and Free Aim), with its own card and both maps, Hoboken Alleys and Tietê River Docks. The game leaves it out of LAN; the plugin adds it from the game's own data and texts. One bot joins you as your partner.
  - It keeps beside you, aims where you look, and fights the mode's own enemies near you. It holds its ground within a few metres of you rather than charging, and takes cover or falls back to you when hurt.
  - When you are captured it comes to free you, and when it is captured it waits for you to free it.
- **Even teams.** In team modes one bot more joins when needed, so both teams have as many players.

### How bots play

- **Difficulty.** Six steps, a mix of them, and Match Me: Fugitive, Hard-Boiled, Dead on Arrival, Hardcore, Old School, New York Minute, Mixed, Match Me.
  - A step sets reaction time, how a bot fires, how steady its aim is, how well it sees and hears, how it moves in a fight, and when it gives up a lost fight.
  - Match Me follows your results: the bots get better when you win and easier when you lose.
- **Levels.** Every bot has a level inside the range of its difficulty. The scoreboard shows it in the rank badge, with the bot's crew tag.
- **Run and gun.** *(new in 1.2)* A bot that meets an opponent keeps running: it runs side to side and forward while it fires, at the real rate of its gun, empties the magazine, reloads on the move and carries on. Only the weakest step fires short bursts. Bots roll out of the line of fire, so they are harder to hit, and dive out when they are losing. Better bots settle their aim faster and react sooner.
  - *(new in 2.0)* Bots no longer run at you with the gun down: one that closes in, or pushes in on an opponent it has not hurt for a while, fires as it comes. Bots walk straight at their target as a habit of the weakest steps only, and keep moving when several opponents are in sight. Strong bots stop for a few aimed shots at the head only while their opponent is not on to them; hit or aimed at, they keep moving.
  - *(new in 2.0)* A bot fires only where its body faces, as a player's gun does, and turns at the pace a player turns rather than snapping round; it runs rather than sprints while it fires (a sprinting body faces the way it runs). It rolls right after the opponent it fights has hit it, and now and then right after a kill, off the spot it fired from, as players do; no longer at random.
  - *(new in 2.0)* A bot's Bullet Time slows your game for its few seconds when the bot can see you, as another player's Bullet Time does in multiplayer. Snipers and marksmen hold high places in Deathmatch too and move on once they are hit there; bots peek out and back from a corner they hold; long guns walk with their sights up at range.
- **Aim like a player's.** *(new in 2.0)* A bot's aim drifts from shot to shot rather than jumping about. It is wider while the aim settles on a new opponent, the faster that opponent crosses the line of fire and for a moment after they turn back, while the bot itself runs, and just after it is hit. Bots aim at the chest; the stronger ones go for the head when the opponent is near, slow and their aim has settled (from never for Fugitive to most shots for New York Minute). Shots go where the opponent's body really is, crouched, lying or behind low cover. Against a body standing still 10 m away a settled New York Minute bot hits nearly every shot and a Fugitive bot about half; against one running across at 20 m, about three in five and one in eight (`test/aim_test.cpp`). Their bullets arrive at once, as a player's do: the game sends the bullets of its own AI people at their gun's bullet speed, slowly enough to step out of their way.
- **Reactions.** *(new in 2.0)* From 600 ms for Fugitive to 220 ms for New York Minute, up to 1.6 times longer when the opponent turns up away from where the bot faces and looks; the first shot comes the moment the reaction is over.
- **Senses.** *(new in 2.0)* Bots know only what a player could: what is in front of them (a wider view for better bots), gunfire they hear, the shooters the minimap shows, and who hit them. Someone at the edge of their view takes a moment to notice. They remember where they last knew an opponent to be, go and look there, and give up when nobody is there. Among several opponents in sight they take on the most urgent first: one aiming at them or who just hit them, a near one, a hurt one.
- **Situations.** *(new in 2.0)* A bot that sees an opponent some way off who has not noticed it takes aimed shots from a crouch, and gets moving once it is noticed (shot at, or aimed at with a locked aim) or hit. A bot hit from out of sight fires back where the shots came from as it steps out of that line, then takes cover. Strong bots take vantage points when nobody is about.
- **Awareness.** *(new in 1.2)* Bots see what they look at. On the way somewhere and in a fight they keep checking their surroundings: corners and side openings with quick looks left and right, now and then a glance over the shoulder, and sprint across open ground when nobody is about. A bot that sees a nearer threat turns to it. A bot hit from where it was not looking turns on the shooter once its reaction time has passed and fires back as soon as its gun is round. *(The turn at a player's pace, no longer in no time: new in 2.0.)* A bot that keeps getting hit changes how it fights: it dives, or breaks away wider. Strong bots that know a fight is round a corner come into it with a shootdodge.
- **Straight back in.** *(new in 2.0)* A bot that comes back into the match has its gun in its hand within about a second and gets moving at once (before, it stood for about two and a half seconds unarmed).
- **Health like a player's.** *(new in 1.2)* The game kills its AI people with one hit to the head; bots no longer suffer that, so a single revolver round does not drop a healthy bot. A hit to the head still costs more than a hit to the body, as it does for a player.
- **Loadouts by skill.** *(new in 1.2)* Strong bots mostly take the weapons players rate best; the weakest sometimes take an odd one.
- **When hurt.** Better bots are harder to read and step out of sight when hurt. A hurt bot stays out of sight until its health is back, until it is seen there or an opponent comes close, or until it has waited long enough for its difficulty.
- **Cover like a player's.** *(new in 2.0)* A bot that gets out of sight takes the players' own cover pose there: crouched behind low cover, or pressed to a corner, on the side the opponent could see past. From the pose it now and then fires blind, over the top or round the corner, with the players' blindfire animation, far less accurately than an aimed shot. Bots climb onto ledges with the players' climb.
- **Corridor holders.** *(new in 2.0)* In every match about one bot in three (two of seven) holds the strong places where the fighting is thickest, rather than roaming: it goes to cover after any real hit, waits there longer and fires blind the most.
- **The player's toolkit.**
  - Loadouts like a player's of the bot's level: weapon ranks, attachments, a second gun, body armour, items and weight.
  - Bursts (Bullet Time, Big Dog and the others) with adrenaline from kills. *(new in 2.0)* A bot's Burst now goes through the match's own Burst event, so it shows and sounds as another player's does.
  - *(new in 2.0)* Items as a player's: besides armour, a helmet (a head hit costs less), a gas mask (tear gas does not hurt it) or hollow points (more damage against a fighter without armour).
  - Shootdodge like a player: a dive to a side, forward or back with the gun firing on the way, a moment lying on the back still firing, then the quick getup, all with the players' own animations. Better bots dive more often and stay down longer. *(new in 1.1)* A bot whose dive got it nowhere, or that is hit while it lies there, gets up at once. *(new in 2.0)*
  - Rolls out of the line of fire with the evasive roll of the story's gunmen, and firing from a crouch. (The grab finisher stays in the lab only: the game's own grab task can freeze the game.)
  - Grenade kinds (frag, flash, incendiary, tear gas, smoke), thrown with the players' own throw. The grenade is seen in the air on the arc of a real throw and bounces off what it hits. *(Seen in the air: new in 1.1)*
  - Voice taunts.
  - Your bullet time slows the bots down.
- **Team brain.**
  - Each bot judges its fight before it commits: it can go in, hold an angle, flank, break off, wait for a third party, or lie in wait. *(new in 2.0)* A bot holding an angle fights as soon as it is hit there or its opponent sees it, rather than staying crouched under fire.
  - Roles: point, partner, support, flanker, anchor and overwatch.
  - Each team has a commander for its plays: pin and flank, crossfire, moving by bounds, gathered pushes and falling back in pairs.
  - Strong spots and a profile per map, learned from matches.
  - Team callouts in the team chat.
- **Characters.** Thirty named bots, half of them with a play style of their own (rusher, anchor, flanker, marksman, scavenger, grenadier, duelist and more), some in a crew. BOT KINDS can make every bot play one way.
- **Teamwork.** In team modes bots move in pairs, the first pair with you, help a team mate in a fight and go after whoever killed their partner.
- **Painkillers and looting.** Bots pick up what a fallen fighter left behind and take a painkiller when hurt.
- **Every map.** The multiplayer maps have no navigation data bots can use. All eighteen maps the LAN lobby offers come with a walk map learned ahead of time, so bots find their way from the first match. They keep learning as matches are played and remember new routes.
- **Nav data.** *(new in 2.0)* All eighteen maps also come with nav data of their own (`plugins\nav\level<N>.nav`, built from the lab's surveys by `tools/nav_build.py`): every floor fighters reach on a 2 m grid, with how far one sees from each place in 16 directions. With it bots take routes round open ground and out of the sight of opponents they know of, vault waist-high walls with the players' vault, pick fight moves that keep or break their line of fire, look along the open lines and round the bend ahead, and find cover by what the nav data says hides them.

### Like players

- **Chat and moods.** Bots write in the game's text chat. They have moods and hold a grudge against whoever keeps killing them. Rivals from earlier matches greet you as such.
  - *(new in 1.2)* About half the bots never write at all, some write rarely and a few are chatty, and the chat as a whole is sparse. A line can get an answer from another bot (a comeback to a taunt, a laugh at a bad death, a greeting back), so short exchanges form now and then. The lobby has many more lines and idle talk between matches.
- **Vendettas.** A bot that keeps dying to the same player may declare a Vendetta the way players do, and the game shows and settles it. A bot knows when you declare one on it.
- **Leaving in a huff.** Once a match at most, a very sore bot leaves the match. A while later another bot takes its place.
- **In the lobby.** The bots of the next match are listed in the lobby's player list with their levels and crew tags. They say hello as they come and goodbye when they go, some say they are ready, and after a match they talk about it.
- **Looks.** In Deathmatch every bot has its own look. In team modes bots wear their gang's colours. *(new in 2.0)* In Deathmatch most bots wear gang fighters' looks and about one in four one of the game's own characters, the way a Deathmatch lobby of players looks.
- **Hits after your death.** *(new in 2.0)* The screen after your death shows where a bot's shots hit you, as it does for another player's: the game records only players' shots, so the plugin writes the bots' hits into the same record.
- **Scoreboard.** Bots show on the HUD score bar, the scoreboard, the final score page and the "killed by" screen with their names.
- **Experience.** The result pages show the experience a match with bots earned: none, as the game gives it, or scaled by how good the bots were (the default).
- **Your LAN career.** *(new in 1.1)* Your first LAN match starts a LAN career from the experience and rank you have online. From then on LAN matches add to it, with the game's own experience bar, award texts and rank-ups, and it is kept between launches in `plugins\MP3Kex.career`. Your online rank is never touched: as you leave a LAN match the plugin hands the game back its own experience before the game saves your profile. Delete the file to start again from your online experience.

### Around the game

- **Set up in the game's own menu.** MATCH SETTINGS in the LAN lobby has the bot rows: BOT COUNT, BOT DIFFICULTY and BOT OPTIONS. BOT OPTIONS chooses a page of six more rows:
  - **Play:** grenades, teamwork, pro tricks, action focus, Bursts, taunts.
  - **Character:** chat, chat tone, mood, temper, going rogue, Vendettas.
  - **Match:** kinds, even teams, XP for you, regulars, crews, lobby life.
- **Leaving a match.** When the pause menu shows its QUIT box, or when a match ends and the game goes back to the lobby, the bots are taken out of the world first and the game moves on once their bodies are gone, so it can close the match cleanly with 15 bots in it. *(1.2)* The game is given up to 9 seconds for that at a match's end, and a question left open from story mode (its RETRY / QUIT screen) no longer keeps bots out of the next multiplayer match. *(new in 2.0)* The bots' bodies are now deleted at once, with the game's own command, and so is a bot's dead body when the match lays a corpse down for it at its respawn (left for later, it could crash the game minutes into a match). Before, the game only marked them and deleted them a moment later, so a quick YES to the QUIT box could leave the game clearing a match with a body it had already destroyed, and it crashed. A bot that leaves a match in a huff takes its body with it the same way.
- **Unlock code.** Type PAINKILLERS in a LAN lobby to open every unlock for that launch. Your profile is copied first and put back afterwards, so nothing from that launch is saved.
- **Offline by itself.** *(new in 1.1)* From the first second of a launch the plugin turns on the game's own switch for playing without Social Club online, so LAN opens while Steam and the Rockstar launcher stay signed in, and it lets the game reach only this computer and your local network. No firewall rule is needed. The LAN lobby's heading says so: "LAN - 3 BOTS - OFFLINE". If the game ever tried to reach the internet, the heading adds how many of those calls were blocked ("OFFLINE, 2 BLOCKED"), and each one is written to the log. In a test with the game's firewall rules switched off, a whole session (start, LAN lobby, a full match, the result pages) made no internet connection and tried none.
- **Light on the game.** *(new in 1.2)* The plugin's own work takes about 2% of the game's time in the lobby and about 3% in a 15-bot match. It also keeps 15 bots inside a limit of the game's that used to crash big matches (the game has room for 32 bot routes at once and did not check when it ran out).
- **The same in every launch.** *(new in 2.0)* In about half of the test PC's launches the game's memory was laid out so that the plugin found no room to pass some of its requests to the game: bots then never rolled or shootdodged, threw their grenades without the players' throw, and a head hit cost them no more than a body hit. The plugin now finds that room in every launch.
- **Offline only.** Bots only run in a LAN session. The plugin does not touch the game's protected code or its anti-cheat, and it never contacts Rockstar's servers.

## Install

1. Put the Win32 `dinput8.dll` of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) into the game folder, next to `MaxPayne3.exe`.
2. Make a folder `plugins` there and copy `MP3Kex.asi` and `MP3KexLogic.dll` into it.
3. Start the game as usual (Steam and the Rockstar launcher can stay online), choose MULTIPLAYER, then LAN, and host a match. The lobby's heading ends in "OFFLINE" when the plugin is keeping the game off the internet.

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
| `xp = scaled` | off, normal, scaled | The experience the result pages show for a match with bots |
| `lobby = on` | on, off | Bots are listed, come and go and talk in the lobby |
| `vendettas = on` | on, off | Whether bots declare Vendettas |
| `career = on` | on, off | Your LAN career: LAN matches add to a rank of their own, kept in `MP3Kex.career` |
| `network = offline` | offline, online | offline: the game stays in Social Club's offline mode and reaches only your computer and local network. online: the plugin leaves the game's network alone (bots then only join sessions that never reached the internet) |
| `brain = new` | new, classic | classic: the bots move, see, aim and react as 1.2's did (no nav data), for comparing the two |

## Limits

These are the game's, not the plugin's choices: a plugin could only change them by touching the game's protected code, which this one never does.

- There is no map vote in a LAN match you host: you pick the next map in MATCH SETTINGS, so the bots have nothing to vote on.
- A bot's shootdodge is made of the players' own animations, not the game's shootdodge task, which refuses every body but the local player in a network game. It looks and plays the same.

## Build

`bash build.sh` with the MinGW cross compiler (`g++-mingw-w64-i686-posix`) writes both files to `build/`. `bash test/run.sh` builds and runs the tests that need no game (Linux `g++`): settings, chat, network rules, walk map, nav data and the aim model.

The nav data of a map is built from the plugin's level surveys and match traces (`plugins\traces`): `python3 tools/nav_build.py survey-*-L<N>.txt --walk ready/level<N>.txt --trace trace-*-L<N>.txt --out nav/level<N>.nav` (repeat `--trace` for each trace). Several surveys of one map can be given: each column is taken from the survey that met more surfaces there. Floors the survey cannot see (props such as walkways) are filled in under the places fighters walked, links whose straight line meets a wall go through an extra point both ends see, and links through places where bots on their way stood stuck twice or more in the traces are left out where there is a way round. `test/nav_sweep.cpp` times routes on it, and `tools/trace_score.py` turns a match trace into the scorecard the rework is measured by.

## Licence

GPL-3.0. See `LICENSE`.
