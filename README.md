# C-Lab Creator for Windows x64

Record and edit MIDI, arrange patterns and open Creator 3.16 `.SON` files in the native Windows x64 port.

![The Windows x64 port of Creator running on a large monitor above an Ensoniq EPS-16 Plus and other music devices](docs/creator-on-big-screen.jpg)

**[Download Creator 1.0.0 for Windows x64](https://github.com/MagnusPerotinus/Creator/releases/download/1.0.0/CreatorPort-1.0.0-win-x64.zip)** · [Release notes](https://github.com/MagnusPerotinus/Creator/releases/tag/1.0.0)

Extract the ZIP to a writable folder and run `creator.exe`. A blank song is ready immediately. To use your own template, put `AUTOLOAD.SON` in your song folder. Select **Desk → MIDI Ports** to configure your devices.

## Learn Creator

Open **Creator-Tutorial.html** from the ZIP. **Ctrl+F1**, **Desk → Tutorial** and `creator.exe --tutorial` open the same offline document in your default browser. **First Steps** follows a four-bar bass line through recording, editing and arrangement. The guide includes 40 captioned screenshots from the Windows port, MIDI routing and file exchange instructions, and a keyboard reference. Use the browser's Find and Print commands.

The executable also works on its own. `creator.exe --export-tutorial` writes the embedded [HTML guide](docs/Creator-Tutorial.html) to the current directory and refuses to replace an existing file.

The [technical manual](docs/Creator-Technical%20Manual.pdf) covers the original Atari ST design, Windows compatibility, MIDI routing, source structure, builds and tests.

## Build from source

Use Windows PowerShell with MSYS2 UCRT64 GCC/G++, CMake and Ninja. From the repository root, build and run the Windows application with

```powershell
.\port\build.cmd -Release
.\port\build-release\creator.exe
```

Both output folders contain only `creator.exe` after a fresh build. Release uses the Windows GUI subsystem. Omit `-Release` for the Debug console build in `port/build`. CMake keeps its compiler files in `port/.cmake`. Neither build needs Python or the test directory.

## Tests and packaging

`port/tests` contains the test sources, scripts and generated test workspaces. Pass `-Test` to build and run the checks. That configuration keeps its compiler files, test programs, logs and fixtures under `port/tests/build`. Only the tested application is copied to the output folder.

```powershell
.\port\build.cmd -Test
.\port\build.cmd -Release -Test
powershell -NoProfile -ExecutionPolicy Bypass -File .\port\tools\make-release.ps1
```

To check recording and replay across all 16 MIDI channels without external devices, run `powershell -NoProfile -ExecutionPolicy Bypass -File .\port\tests\check-channels.ps1` after building Release.

The packaging command tests Release, verifies the ZIP under `release`, and checks that the executable can start alone, save and reopen a song, and export the illustrated guide. The ZIP contains only the executable, the HTML tutorial and the PDF manual. Existing release packages are protected against replacement.

## Sources

- [Sequencer and editor](port/src/app/c17) — C17 implementation of the Atari application.
- [Windows host](port/src/win) and [runtime](port/src/runtime) — MIDI, timing, file access and graphics.
- The [sequencer guide](docs/Creator-Tutorial.html) uses the shared MIDI functions described in the Notator SL version 3 and expanded Creator / Notator SL manuals. It contains no scans.
- [Ghidra](https://github.com/NationalSecurityAgency/ghidra) and [Hatari](https://hatari.tuxfamily.org/) — analysis and comparison with the Atari ST version.

## Credits

- **C-Lab and Gerhard Lengeling** for Creator. The original manual also credits **Chris Adam** and **Rainer Schupp**.
- **[MagnusPerotinus](https://github.com/MagnusPerotinus)** for the Windows x64 port.
- **[John Novak](https://github.com/johnnovak)** and the **[DOSBox Staging](https://www.dosbox-staging.org/)** team for the [adaptive CRT shaders](https://github.com/dosbox-staging/dosbox-staging/pull/2777). Novak created the 1080p VGA shader and tuned the 1440p and 4K presets for **Hyllian**'s CRT shader, ported to DOSBox by **Tyrells**.

The port includes translated routines, interface definitions, artwork, glyphs and defaults adapted from earlier software. Keep private reference inputs outside the repository. Third-party licences are included in the executable and source tree.
