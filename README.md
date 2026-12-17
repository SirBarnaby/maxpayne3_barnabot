<p align="center">
  <img src="assets/social-preview.png" alt="Max Payne 3 Barnabots poster: the title beside a photocopied gunman walking into an office" width="100%" />
</p>

<h1 align="center">Max Payne 3 Barnabots</h1>

<p align="center"><em>Max Payne 3 multiplayer with bots: full matches, any time, no internet needed.</em></p>

<p align="center">
  <a href="https://github.com/SirBarnaby/maxpayne3_barnabot/releases/latest"><img src="https://img.shields.io/badge/download-v1.2.0-24292f?style=flat" alt="Download version 1.2.0" /></a>
  &nbsp;
  <img src="https://img.shields.io/badge/bots-up%20to%2015-24292f?style=flat" alt="Up to 15 bots" />
  &nbsp;
  <img src="https://img.shields.io/badge/maps-all%2018%20LAN%20maps-24292f?style=flat" alt="All 18 LAN maps" />
  &nbsp;
  <img src="https://img.shields.io/badge/runs-offline-24292f?style=flat" alt="Runs offline" />
  &nbsp;
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-GPL%20v3-24292f?style=flat" alt="GPL v3 licence" /></a>
</p>

<p align="center">
  <img src="assets/firefight.gif" alt="A bot leaves a warehouse at sunset, wins a firefight and checks the yard" width="100%" />
</p>

Max Payne 3 has one of the best-feeling multiplayer modes of its time, but good luck finding a full lobby today. This mod fills the empty slots of a LAN match with bots. They dive, roll, trash-talk, hold grudges and rank up on the scoreboard like real players. Host a match alone, pick a map and play.

<p align="center"><sub><a href="#features">Features</a> · <a href="#meet-the-bots">Meet the bots</a> · <a href="#see-it-in-action">See it in action</a> · <a href="#install">Install</a> · <a href="#settings">Settings</a> · <a href="#faq">FAQ</a></sub></p>

## Features

- **Up to 15 bots** in real player slots, so the scoreboard, the HUD and the "killed by" screen all work as usual.
- **The modes you remember.** Deathmatch, Team Deathmatch, Payne Killer, Gang Wars and more. Bots carry bags, plant and defuse bombs, and can even become Max or Passos.
- **Dead Men Walking, offline.** The co-op mode joins the LAN menu, with a bot as your partner. It covers you and comes to free you when you are captured.
- **Six difficulties**, from *Fugitive* to *New York Minute*, plus *Mixed* and *Match Me*, which adapts to how well you play.
- **All 18 LAN maps** work from your first match, with nothing to set up.
- **Built into the game's menu.** Choose the number of bots, their difficulty and their behaviour in the LAN lobby's *Match Settings*.
- **Your own LAN career.** Earn experience and rank up in LAN matches. Your online rank is never touched.
- **Stays offline.** While the mod is on, the game can only reach your PC and your local network.
- **No game files changed.** Delete what you added and the game is as it was.

## Meet the bots

There are thirty named regulars. Half of them have a play style of their own, such as rusher, marksman, flanker or scavenger.

- **They fight in style.** Shootdodges, rolls, grenades and Bursts, all with the players' own animations. The 2.0 test version adds blind fire from cover.
- **They play fair.** Bots react to what they see and hear, not to what the game knows. Sneak up on one and it will be surprised.
- **They work as a team.** Pairs stick together, pin and flank, and go after whoever killed their partner.
- **They remember you.** Keep killing the same bot and it may declare a Vendetta. Old rivals greet you in the next match.
- **They talk, a little.** Some chat, some never do, and once in a while a very sore bot quits the match.

## See it in action

**Clearing the warehouse**

<p align="center"><img src="assets/warehouse.gif" alt="A bot in a striped coat moves through a warehouse and an office with its gun up" width="100%" /></p>

The clips follow bots through a real match and are sped up to about twice normal speed.

## Install

You need Max Payne 3 on PC (tested with the Steam version, latest patch).

Download **MaxPayne3-KEX-1.2.0.zip** from the [latest release](https://github.com/SirBarnaby/maxpayne3_barnabot/releases/latest). Then:

1. Extract the ZIP into the game folder, next to `MaxPayne3.exe`. You should now have a `plugins` folder there.
2. Download the **Win32** `dinput8.dll` of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) and put it in the same folder.
3. Start the game as usual, go to **Multiplayer → LAN** and host a match. The lobby's heading should end in **OFFLINE**.

**To remove it**, delete `dinput8.dll` and the `plugins` folder.

<details>
<summary><b>Build the 2.0 test version yourself</b></summary>

The code in this repository is newer than the download. On Linux, or in [WSL](https://learn.microsoft.com/windows/wsl/install) on Windows:

```bash
sudo apt install git zip g++-mingw-w64-i686-posix
git clone https://github.com/SirBarnaby/maxpayne3_barnabot
cd maxpayne3_barnabot
bash package.sh
```

This makes `build/MaxPayne3-KEX-dev.zip`, which installs the same way.

</details>

## Settings

Open **Match Settings** in the LAN lobby:

| Row | What it does |
| --- | --- |
| **Bot Count** | How many bots join, from 0 to 15 |
| **Bot Difficulty** | How well they fight |
| **Bot Options** | Grenades, teamwork, chat, mood, Vendettas, play styles, even teams, experience and more |

Everything is saved in `plugins\MP3Kex.ini`, which you can also edit by hand. [Every setting is explained here](docs/FEATURES.md#settings).

## FAQ

**Can I get banned?**  
Bots only run in LAN matches, and the game is kept off the internet while the mod is on. The mod doesn't touch the game's anti-cheat or contact Rockstar's servers. If you want to play online, remove the mod first.

**Can a friend join?**  
The mod is made for hosting a LAN match on your own.

**Are there bots in the story mode?**  
No, only in multiplayer.

**How finished is it?**  
Very playable, and still improving. The download is 1.2.0. The code here, and the clips above, are from the 2.0 test version, where the bots fight differently.

**Is this an official mod?**  
No. It isn't affiliated with Rockstar Games or Remedy, and it contains no game files.

Found a bug or have an idea? Open an [issue](https://github.com/SirBarnaby/maxpayne3_barnabot/issues).

## More

- [All features in detail](docs/FEATURES.md), with settings, limits and build notes
- [Contract Wars Offline](https://github.com/SirBarnaby/cwclient_offline): bots for another shooter that lost its crowd

## Licence

GPL v3 (see [LICENSE](LICENSE)). Max Payne is a trademark of its owners.
