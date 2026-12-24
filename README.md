# The unofficial port of Balatro for the PlayStation 1

A fan-made port of Balatro's gameplay to the original PlayStation, written in C++ with
[PSYQo](https://github.com/grumpycoders/pcsx-redux/tree/main/src/mips/psyqo).

**Not affiliated with, or endorsed by, the makers or publishers of Balatro.** Balatro and its name, art, music and texts
belong to their owners.

**You need your own copy of the game.** Its art, sound, texts and number tables are not in this repository. The build
reads them from your copy and writes them to `build/`, which git ignores. Please don't share the disc image or anything
else from `build/`: it holds the game's files.

## Building

You need:

- your own copy of Balatro for PC, version 1.0.1o. The build checks parts of it and stops on a version it doesn't know;
- `mipsel-none-elf-gcc`, and PSYQo from the [nugget](https://github.com/pcsx-redux/nugget) repository;
- a C++20 compiler for your own computer, available as `c++` (Clang or GCC);
- Python 3 (no extra packages) and `ffmpeg`;
- [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux). Besides running the game, the build
  uses it to run parts of your copy's Lua code, convert the sound and write the disc image.

### 1. Unpack your copy of Balatro

The game's files are a normal zip inside the game. Unpack them into a folder called `balatro-src/`, next to this file:

- **Mac:** unzip `Balatro.app/Contents/Resources/Balatro.love`. With the Steam version:

      unzip ~/Library/Application\ Support/Steam/steamapps/common/Balatro/Balatro.app/Contents/Resources/Balatro.love -d balatro-src

- **Windows:** open `Balatro.exe` with 7-Zip (or similar tools) and extract everything into `balatro-src`. In Steam,
  right-click the game, then Manage > Browse local files, to find it.

When it's right, the folders look like this:

    psx-balatro/            this repository
    ├── README.md
    ├── balatro-src/        your unpacked copy of Balatro (you create it)
    │   ├── game.lua
    │   ├── main.lua
    │   ├── localization/
    │   └── resources/      its art, fonts and sounds
    ├── psx/                the port's code; run `make` here
    ├── tools/              the converters, run by `make`
    └── build/              everything the build makes (created by `make`)
        ├── psx-port.bin    the disc image
        └── psx-port.cue

### 2. Build it

    cd psx
    make          # builds build/psx-port.bin and .cue
    make run      # builds, then starts it in PCSX-Redux
    make test     # the rules' tests, on your computer

Paths that may differ on your machine:

| What | Where the build looks | How to change it |
|---|---|---|
| nugget | `~/projects/psxdev/third_party/nugget` | `make NUGGET=/path/to/nugget` |
| PCSX-Redux | `~/psxdev-tools/PCSX-Redux.app/Contents/MacOS/PCSX-Redux` | `PCSX_REDUX=/path/to/PCSX-Redux make` |
| The emulator's settings, used by `make run` | `~/projects/psxdev/.pcsx-redux` | `REDUX_DIR=/path/to/folder make run` |

`tools/run.sh`, which `make run` uses, also expects a `~/projects/psxdev` folder. Change `BASE` in it if yours is
somewhere else.

Or just ask your favorite AI to build the iso for you (at this point, isn't this what we're all doing?).

## Cool stuff

- **Achievements screen.** Choose the trophy on the main menu, or Achievements in the Options menu during a run. They are saved on the memory card.
- **Seeds as button codes.** Enter any PC seed with the controller, and see the code of your run when it ends. More below.
- **Seed converter.** `tools/seedcode.html` turns a PC seed into the buttons to press.

## TODO

- Multi language support

- There's problably a couple other things that I might have missed

## Seeds

A seed gives the same run as on the PC. On the PS1 you enter it with the controller, as a sequence of up to 12 button presses.

To play a PC seed:

1. Open `tools/seedcode.html` in a browser and type the seed. It lists the buttons to press. The page works offline.
2. In the game, choose Seeded Run in the run setup and press the buttons in order.
3. Press Start to confirm. Select erases the last press.

Codes use the D-pad, △, ○, ✕, □, L1, R1, L2 and R2. Every PC seed has a code. The game over screen shows the code of the run you just played, so you can play it again or share it.

## Third-party code

`psx/luarng.h` contains code based on LuaJIT, under the MIT licence. Its notice is in that file.
