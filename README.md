# MissingPawn - Open-Source Chess Engine

> A modern UCI chess engine focused on pawn structure, positional restriction and experimental evaluation.

## About
![MissingPawn logo](assets/missingpawn-logo.png)

MissingPawn is an open-source chess engine implementing the **Universal Chess Interface (UCI)** protocol. It is designed to provide strong play while serving as a platform for experimenting with modern search algorithms and evaluation techniques.

The project is under active development and new features are added regularly.

## Installation

Download the latest release and add `MissingPawn.exe` to your favorite UCI-compatible GUI.

Examples include:

- Arena
- Cute Chess
- Banksia GUI
- Fritz
- ChessBase

## Build
From the repository root:

```powershell
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

For other CMake generators, omit `-A x64` and the `-C Release` arguments as appropriate.

### Requirements
- C++20 compiler (MSVC 2022 or GCC 12+ recommended)
- CMake 3.20+
- Windows: Windows SDK. No third-party libraries are required.

## Usage

Run the engine from any UCI-compatible chess GUI. When launched without
arguments in an interactive terminal, choose an interface from the menu.
Non-interactive launches without arguments automatically use UCI, so chess
GUIs can continue sending `uci` over standard input.

Select a mode explicitly:

```powershell
MissingPawn.exe uci
MissingPawn.exe play
MissingPawn.exe di
```

`play` starts a simplified terminal game. Enter moves in UCI notation
(`e2e4`), or type `undo`, `new`, or `quit`. The board keeps only the latest
player and engine messages visible in interactive terminals.

`uci` switches to UCI mode for public GUI.

`di`  switches to pivate interface

On Windows, the opening-book database is embedded in `MissingPawn.exe` as a
resource; an external copy is still used as a fallback when running builds
without that resource.

## Strength

MissingPawn includes built-in opening book knowledge and iterative-deepening search with time management.
The Elo rating is stored in Releases.

## Documentation

- [Changelog](Changelog.md) — A version-by-version summary of changes, improvements, and new features.
- [Experimental Features](Experimental.md) — An overview of selected experimental systems and concepts developed for MissingPawn.
- [Third-Party Notices](THIRD_PATRY_NOTICES.md) — Information about third-party components, dependencies, and their applicable licenses or notices.

## License

This project is released under the [GNU General Public License v3 License](LICENSE).

## Author

**Missing Player/Kacper Wieczorek**

# MissingPawn

*"Even a pawn can decide the game."*
