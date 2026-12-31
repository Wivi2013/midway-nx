<h1 align=center>Battlestations: Midway - Native NX Port</h1>

Native port of the first Battlestations game: **Battlestations: Midway from Xbox 360**.

There is no emulation here. None, zilch, nada. It is pure PowerPC code translated to C++ using [ReXGlue](https://github.com/rexglue/rexglue-sdk). This port runs on Deko3D with shaders
recompiled to run specifically on the Switch, and it does not need any kind of overclocking.

> [!NOTE]
> You need your own Xbox 360 copy of the game. I don't want to wake up with the USS Enterprise's planes buzzing around my home.

## How to install

> [!NOTE]
> The supported version is the USA and Europe disc (media ID `44F57A0A`), in .iso format.

1: Open the [installer page](https://wivi2013.github.io/midway-nx/) made specifically for this port, in Chrome or Edge on a computer.

2: Drop your legal dump of Battlestations: Midway on the page, or click the box to pick it.

  2.1: Attach the Title Update 1 package too (`TU_19K61UP_0000004000000.0000000000081`, found in `Content/0000000000000000/534307D9/000B0000/` on your Xbox 360).

3: Press `Start building` then let the browser do its thing. It builds the port from your own files, right there on your computer: nothing gets uploaded. It takes about 7 minutes on a fast computer and your CPU will be busy, so go grab a coffee. Keep the tab open.

  3.1: When it is done, press `Save as zip`.

  3.2: You can alternatively plug your console's SD card or console itself (in Hekate UMS mode), select `Write to SD card` and then select your SD card's root folder. You can skip next step if you done that.

4: Extract the contents of the .zip and move them to the root of your Switch's SD card. You need about 5 GB free.

5: Create a forwarder for the game with Sphaira. Set address space to 39 Bit and 4 CPU cores. Don't open it from the album, there isn't enough memory for the game there.

6: Play the game (optional).

The game folder should look like this at the end

```text
/switch/midway-nx/
      game/                         (the game itself)
          default.xex               (360 executable)
          default.xexp              (your Title Update 1, extracted by the installer)
      shaders/                      (the game's shaders, translated for the Switch)
      userdata/                     (your saves, made by the game)
      midway-nx.nro                 (the executable)
      midway-nx.toml                (game settings/debug options)
```

### Optional Russian text and Cyrillic fonts

For disc `44F57A0A` with Title Update 1, use a clean copy of the installed game folder and your Russian PC data. The PC folder needs `lockit/english.lan`, `lockit/russian.lan` and both `batang2_24.dat` and `batang2_24.tga` under `Fonts/Russian`. Use Python 3.10 or later from the repository root.

```sh
python tools/russian_text.py "/path/to/switch/midway-nx/game" "/path/to/PC data" midway-ru
```

The script matches console keys first, then unambiguous English strings. It checks button prompts, format placeholders and font coverage. Unmatched lines stay in English and their IDs are printed. To supply your own translations, pass `--overrides extra.json` with a UTF-8 JSON object mapping each printed ID to a string. Keep the original placeholders in order. Use a new output directory for each run.

Back up `game/lockit/english.lan` and `game/mpak/Skel_Init.mpak` together. Copy the contents of `midway-ru` into `switch/midway-nx/game`, choose **English** and restart. Restore both originals to undo. Reinstalling can replace both files. This changes in-game text and fonts only. Audio stays as installed.

# In-game Quick Settings menu

This port comes with a built-in quick settings menu that allows the customization of some gameplay features and accessibility settings.

### How to access:
Press L and + at the same time to open the menu. It has the following pages:

| Page | Settings |
| --- | --- |
| General | Language, frame rate cap, rumble and its intensity, Xbox button layout |
| Graphics | Resolution, dynamic resolution, brightness, anti-aliasing |
| Menu | Menu style, background opacity, the buttons that open it, FPS counter |
| Achievements | The ones you unlocked |

The menu comes in five styles, Radar being the default one:

<div align="center">

<img src="misc/menu_radar.gif" alt="Radar style" width="45%">
<img src="misc/menu_bridge.png" alt="Ship's Bridge style" width="45%">
<img src="misc/menu_chart.png" alt="Pacific Chart style" width="45%">
<img src="misc/menu_flight_deck.png" alt="Flight Deck style" width="45%">
<img src="misc/menu_periscope.png" alt="Periscope style" width="45%">

</div>

The destroyer you see in the periscope is my own lineart, by the way. Mari is eternal and will always be.

These settings are changed at the time you apply and get saved on the configuration file. So every time you open the game, it will be configured just as it was last time you played.


## Performance

This port is designed around the stock handheld clocks "low load" clocks, which is `1020/307/1331`. It never touches your clocks, so whatever you set in sys-clk or Horizon OC is what the game gets.

### Expected framerate and performance in each part of the game

<div align="center">

`These numbers were taken while using the console at 1020/307/1331, in handheld mode`

| Scenario | Framerate |
| --- | --- |
| First mission, before the attack | 30 FPS |
| First mission, during the attack | 27~30 FPS |
| First mission, the end with all the smoke | 25 FPS |

</div>

30 FPS is the cap by default, same as the 360.

# Building yourself

The installer page is the easy way. The whole source is here if you want to work on it: `app/` is the port, `sdk/` the ReXGlue SDK with its Switch layer, `tools/payload/` packs the prebuilt parts of a release, `tools/toolchain/` builds the compiler that runs in your browser, and `installer/` is the page. [docs/building.md](docs/building.md) explains the rest.

# Special Thanks:

[Holy](https://github.com/HolyJoey) for lifting my spirits and pushing me to do better.

[marc.andre](https://www.tiktok.com/@rakuwoo) for testing my ports and showing them to the world with his TikTok profile.

The entire [Horizon OC dev team and discord server](https://github.com/Horizon-OC/Horizon-OC) for helping me through the whole process.


## Credits:

[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest) for [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base), which this port is built on.

[Tom Clay](https://github.com/rexglue/rexglue-sdk) and the [Xenia](https://xenia.jp) team for the ReXGlue SDK, [masterspike52](https://github.com/masterspike52/reNut) for reNut's renderer and [StevensND](https://github.com/StevensND/nfsmw-nx) for the Switch layer.

Everything else this port uses is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Legal

No affiliation with Square Enix Europe, Microsoft or Nintendo. "Battlestations: Midway" is a trademark of Square Enix Europe.
This repository contains no assets or program code from the original game. Users must provide their own legally obtained copy.
Running homebrew requires custom firmware, which is against Nintendo's TOS. Doing so risks a ban on your console. You have been warned.

The source code is under the GPL-3.0 ([LICENSE](LICENSE)), except where a folder says otherwise.
