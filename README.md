# Max Payne 3 KEX

Offline bots for Max Payne 3 multiplayer. Host a LAN match alone and the empty slots fill with bots that fight, chat and score like players. The game stays off the internet the whole time.

Status: in development. The features below work in test matches; the list under "Not done yet" is what is still missing.

## Features

- **Bots in LAN matches.** Up to 15 bots join the match you host from MULTIPLAYER > LAN. They take real player slots, so the game's own rules, spawn points, scoreboard and HUD handle them.
- **Set up in the game's own menu.** MATCH SETTINGS in the LAN lobby has nine new rows, each starting with BOT: BOT COUNT, BOT DIFFICULTY, BOT CHAT, BOT TEMPER, BOT GRENADES, BOT CHAT TONE, BOT TEAMWORK, BOT PRO TRICKS and BOT ACTION FOCUS.
- **Game modes.** Deathmatch with its variants (Payne Killer, Marked Man, Run and Stun, Time Attack), Team Deathmatch and Gang Wars. In Payne Killer a bot can become Max or Passos and gets their weapons. In Run and Stun a bot can be the stunner: it gets the stun gun, and the runners it brings down come back as stunners. Runner bots keep away from a stunner that comes close and fight when cornered. In Gang Wars bots fetch the bags and carry them home, go for the checkpoints, plant, guard and defuse the bombs, and go for the hidden target once the game shows it to their team, and stay by their own team's target to guard it.
- **Difficulty.** Six steps and a mix of them: Fugitive, Hard-Boiled, Dead on Arrival, Hardcore, Old School, New York Minute, Mixed. A step sets how fast a bot reacts, how it fires (shots in a burst, time between shots and between bursts, how many bursts go exactly where it aims), how steady its aim is, how well it sees and hears, how it moves in a fight, how well it throws and when it gives a lost fight up.
- **Levels.** Every bot has a level inside the range of its difficulty (Fugitive 1 to 8, up to New York Minute 45 to 50). The scoreboard shows it in the rank badge next to the bot's name, with the bot's crew tag.
- **Movement in a fight.** No bot stands still and shoots. After a burst it moves on with its gun on the opponent: to one side, closer with a short-range weapon, back with a rifle. Better bots are harder to read, turn round when hit, and step out of sight when hurt. Two bots that only graze each other across a railing go in close.
- **Characters.** Thirty named bots, half of them with a play style of their own (rusher, anchor, flanker, marksman, scavenger, grenadier, duelist and more) and some in a crew. A style changes where a bot stands, which weapon it carries and what it goes for.
- **Painkillers and looting.** Bots pick up what a fallen fighter left behind and take a painkiller when hurt. With health regeneration on, a bot's health comes back the way a player's does.
- **Teamwork.** In team modes bots move in pairs, the first pair with you. A bot helps a team mate that is in a fight, and goes after whoever killed its partner.
- **Judgement.** A hurt bot that is losing a fight backs off to a place out of sight and comes back when it is well again.
- **Rivals.** The plugin remembers how you and each bot have done against each other (`plugins\MP3Kex.rivals`). A bot that is well behind greets you as a rival.
- **Weapons.** Each bot carries its own multiplayer weapon and fights at that weapon's range.
- **Grenades.** Some bots carry a grenade. They throw it at an opponent who went behind cover or at opponents standing together, never near a team mate, and the kills count for the thrower.
- **Chat.** Bots write in the game's text chat. They have moods and hold a grudge against whoever keeps killing them. BOT CHAT TONE chooses between clean and salty lines.
- **Looks.** In Deathmatch and Payne Killer every bot has its own look, taken from the game's gang fighters and characters. In team modes bots wear their gang's colours.
- **Scoreboard.** Bots show on the HUD score bar, the scoreboard, the final score page and the "killed by" screen with their names.
- **Every map.** Twelve multiplayer maps have no navigation data. Bots learn those maps as matches are played and remember the routes.
- **Leaving a match.** When the pause menu shows its QUIT box, the bots are taken out of the world first, so the game can close the match cleanly with 15 bots in it. If you answer no, they are back within a few seconds.
- **Unlock code.** Type PAINKILLERS in a LAN lobby to open every unlock for that launch. Your profile is copied first and put back afterwards, so nothing from that launch is saved.
- **Offline only.** Bots only run in a LAN session. The plugin does not touch the game's protected code or its anti-cheat, and it never contacts Rockstar's servers.

## Install

1. Put the Win32 `dinput8.dll` of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) into the game folder, next to `MaxPayne3.exe`.
2. Make a folder `plugins` there and copy `MP3Kex.asi` and `MP3KexLogic.dll` into it.
3. Start the game with the internet off, choose MULTIPLAYER, then LAN, and host a match.

To remove it, delete `dinput8.dll` and the `plugins` folder. No game file is changed.

## Settings

The menu rows write `plugins\MP3Kex.ini`. You can also edit it by hand; a change counts from the next match.

| Line | Values | Meaning |
| --- | --- | --- |
| `bots = 3` | 0 to 15 | How many bots join |
| `skill = deadonarrival` | fugitive, hardboiled, deadonarrival, hardcore, oldschool, newyorkminute, mixed | How well they fight (novice, normal and expert are still read) |
| `chat = on` | on, off | Whether they write in the text chat |
| `temper = normal` | calm, normal, hot | How fast a bot goes after the player who keeps killing it |
| `grenades = on` | on, off | Whether some bots carry a grenade |
| `tone = salty` | clean, salty | How the bots talk in the chat |
| `teamwork = on` | on, off | Pairs, helping a team mate, avenging a partner |
| `tricks = on` | on, off | Whether the best bots push in after their own grenade and wait where an opponent comes back |
| `focus = normal` | low, normal, high | How strongly bots are drawn to where the fighting is |
| `rogue = on` | on, off | Whether a sore bot goes after one player |
| `regulars = on` | on, off | Whether mostly the same bots come to every match |
| `crews = on` | on, off | Whether bots show crew tags |

## Not done yet

- Gang Wars: bots play the bag, checkpoint, bomb and hidden target rounds and only fight in the other round types. In bomb rounds bots plant and defuse by themselves.
- Walking: on maps without route data a map is learned over several matches. Bots get onto ledges up to 1.4 m that a route leads over, as a player does with the climb key, but the climb is a plain hop without the game's climbing animation. Low walls nobody has crossed yet still stop them.
- Run and Stun: a bot that is the first stunner of a round keeps its own look.
- A bot that becomes Max or Passos keeps its own look.
- Bots are not listed in the lobby's player list before a match: the game draws no rows there for slots without a player. The lobby's heading shows their number instead ("LAN - 5 BOTS").
- The game's cover task does not put bots into cover; they break the line of sight by moving instead.
- A bot never leaves a match half way.
- Offline progression from bot matches is not checked. The plugin log notes your experience at the start of a match and every change (`progress:` lines in `plugins\MP3Kex.log`).
- In one test run the game closed with a fault at the end of a match with 15 bots (1 of 21 match ends). The cause is not found yet.
- A bot's grenade appears where it lands after its flight time. The throw itself and the flight are not shown.
- Bots do not use shootdodge, bullet time, bursts or the combat roll. The game's own shootdodge command does nothing for a body that is not the local player.

## Build

`bash build.sh` with the MinGW cross compiler (`g++-mingw-w64-i686-posix`) writes both files to `build/`.

## Licence

To be chosen by the repository owner.
