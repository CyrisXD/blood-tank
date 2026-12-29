# Credits

Blood Tank as a whole is licensed under GPL-3.0 (see `LICENSE`). It builds on:

| Project | Used for | Licence |
|---|---|---|
| [cybervisi0n/ps5-app-sdk](https://github.com/cybervisi0n/ps5-app-sdk) | `ps5/vendor/tool`, `ps5/vendor/libc-prx`, the linker script and symbol map (copied unchanged, build files left out); `ps5/param.json` is adapted from its template | GPL-3.0 |
| [cybervisi0n/ps5-app-crt](https://github.com/cybervisi0n/ps5-app-crt) | `ps5/start.c` follows its `app_crt.cpp` | MIT |
| [ps5-payload-dev/SDL](https://github.com/ps5-payload-dev/SDL) | `ps5/main.c`: the screen setup and tile layout follow its PS5 video code | zlib |
| [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) | Headers and libraries, needed to build; not included | GPL-3.0 or later, parts BSD |
| [heydemoura/PS5_Longshot](https://github.com/heydemoura/PS5_Longshot) | Reference for console calls | GPL-3.0; the file consulted is MIT, Copyright (C) 2026 Mihawk |
| [anomalyco/blood](https://github.com/anomalyco/blood) | The language, and its runtime inside the built app | MIT |

Licence texts that are not in `LICENSE` are in `ps5/vendor/licenses/`.

The character in `core/mascot.blood` is modelled after the Blood project's mascot, which belongs to the Blood project. The GPL covers the code that draws
it, not the character.
