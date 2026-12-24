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
- Python 3 (no extra packages) and `ffmpeg`;
- [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux). Besides running the game, the build
  uses it to run parts of your copy's Lua code, convert the sound and write the disc image.

Unpack the game's files into `balatro-src/`, so that `balatro-src/game.lua` exists. Then:

    cd psx
    make          # builds build/psx-port.bin and .cue
    make run      # builds, then starts it in PCSX-Redux
    make test     # the rules' tests, on your computer

Paths that may differ on your machine:

| What | How to set it |
|---|---|
| nugget | `make NUGGET=/path/to/nugget` |
| PCSX-Redux | `PCSX_REDUX=/path/to/PCSX-Redux` |
| Folder for the emulator's settings, used by `make run` | `REDUX_DIR=/path/to/folder` |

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
