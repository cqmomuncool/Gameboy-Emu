# Gameboy-Emu
Gameboy emulator for fun
# Game Boy Emulator

A Game Boy (DMG) emulator that runs in your web browser. Pick one of the built-in games or drag in your own `.gb` file and play right away. Nothing to install, and nothing is uploaded anywhere.

**Play it here:** `https://YOUR-USERNAME.github.io/YOUR-REPO-NAME/`
*(replace with your GitHub Pages link)*

## Features

- Runs `.gb` games in the browser, on desktop and mobile
- Six built-in public-domain games: **Test, Sprite, Space, Puzzle, RPN, Sound**
- Drag and drop any `.gb` file onto the screen, or use the **Upload a .gb file** button
- Keyboard controls and on-screen touch buttons
- Supports the most common cartridge types (MBC1, MBC3, MBC5)

## Controls

| Game Boy button | Keyboard |
|---|---|
| D-pad | Arrow keys |
| A | Z |
| B | X |
| Start | Enter |
| Select | Backspace |

On phones and tablets, use the on-screen buttons below the screen.

## How it works

An emulator is a program that pretends to be another machine. This one copies the Game Boy's main parts:

1. **CPU:** reads one instruction from the game, carries it out, and repeats. All of the Game Boy's instructions are implemented.
2. **Memory:** the Game Boy has a single address space shared by the game ROM, video memory, work RAM, and hardware registers. Reads and writes are routed to the right place.
3. **Graphics (PPU):** after each screen line is "drawn" by the CPU's timing, the emulator draws that line from the background, window, and sprites using the Game Boy's four shades of green.
4. **Timers and interrupts:** the timer, vertical blank, and button interrupts let games run on schedule.
5. **Input:** key presses update the joypad register that games read.

The browser version runs about 60 frames per second, matching the real console.

## Project files

| File | What it is |
|---|---|
| `index.html` | The full browser emulator, with the six games built in |
| `gb.cpp` | A command-line C++ version of the emulator core (CPU, memory, timers, interrupts, serial output). It has no graphics. |

### Running the C++ version

```
g++ -O2 -std=c++11 -o gb gb.cpp
./gb somegame.gb
```

It prints text that test ROMs send through the serial port, which is useful for checking the CPU.

## Limitations

- No sound yet
- No save files (battery saves)
- Game Boy Color games are not supported
- Not every game has been tested, so some may have bugs

## Ideas for next steps

- Add sound
- Save game progress in the browser
- Game Boy Color support
- Run the standard Blargg CPU test ROMs and fix any failures

## Built with AI assistance

This project was built with help from Claude, an AI assistant made by Anthropic. I chose the project, tested it, picked the games, and published it.

## Legal

The built-in games are public-domain test and demo programs. Only load games you own or have permission to use. This project is not affiliated with or endorsed by Nintendo.

## License

See the [LICENSE](LICENSE) file.
