# carts-local/

Games other people made. **Nothing in this folder is part of Card-8 and none of
it is published**: `.gitignore` keeps everything here except this file out of
the repository, and `tools/release.sh` leaves it out of the source archive.
Carts belong to their authors; the Lexaloffle BBS terms ask that a cartridge is
not redistributed without its author's permission.

The tests use what they find here and skip what they don't:

| file | what uses it |
|---|---|
| `celeste.p8`, `celeste.p8.png` | the memory tests in `tools/run_tests.sh` (Celeste Classic is the yardstick) |
| `picad.p8.png` | the "upper RAM stays lent" test |
| any other `.p8` / `.p8.png` | the "every cart runs 400 frames" and "same as before" tests |

Put your own copies here: carts you saved from PICO-8 (`INSTALL_GAMES` gives
you Celeste Classic) or downloaded from the BBS in a browser.
