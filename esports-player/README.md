# esports-player

TAS playback for Steam *Puyo Puyo Champions* (build 15209927), offline Challenge Time Attack.
An injected DLL hooks `Manager::vtable[17]` (`0x1FC60`) to apply the 16-bit seed and `OP::vtable[24]` (`0x2CD80`) to feed each frame's command at `player_clock`.

## Requirements

- Steam `PuyoPuyoChampions.exe` with SHA-256
  `2a3540514327f6b6ece4c2b11e000d626dd211dd977fa69524a4789afcd4e9c7`
- MinGW-w64 `g++` (C++20) to build.

## Usage

1. `build.cmd` → `puyo_esports_tas.dll`, `inject.exe`
2. Copy a `.tas` file to `%TEMP%\puyo_esports_tas_movie.tas`.
3. Launch the game and open the Challenge → Time Challenge menu.
4. `inject.exe <PID> <full path to puyo_esports_tas.dll>` (once per launch)
5. Start a 10,000,000-point Time Challenge. Press **F12** to abort.

Log: `%TEMP%\puyo_esports_tas_player.log`

## TAS Format

- Header: `# seed=4CF5` (or `seed=4CF5` / 4-hex-digit first line).
- One line per frame from `player_clock = 11`: `_` idle, `<` / `>` left / right, `D` down, `L` / `R` rotate left / right. Combine on one line (`RD`) or add a count (`D 10`).
