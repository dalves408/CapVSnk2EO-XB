# Fight rules: Dreamcast (the default) or Xbox EO

`settings.ini [game] eo_rules`: 0 Dreamcast, 1 Xbox EO; the F1 menu's GAME tab, "Xbox EO rules", off by default (since 2026-12-30). A room's rule
(`eo_rules` in the server's settings, "Fight rules" on its web page) counts for everyone in it; in a direct match both games must have the same.
A saved match plays by the rules it was fought with (`Head.pad[0]`: 1 Dreamcast, 2 EO, 0 a file from before: EO). On Xbox Live (Insignia) it is
always EO, for the other side may be a real console (from the first Live traffic until the game is back at its title or main menu). The rules never change inside a match. USA version only; the other regions play EO.
Code: `src/cvs2_rules.c` (setting, tables), `rules()` in `scripts/patch_gen.py` (the places in the game).

## What EO changed, and what "Dreamcast" puts back

| Where | EO | Dreamcast |
|---|---|---|
| `132DB0`, `132E60` | a special move or super ends the roll's 27 frames without being hit | they go on: roll cancels |
| `060EA0` | Sagat, Blanka, Cammy deal 95 %; Kyosuke, Zangief, Maki, Eagle, Vice 105 % | 100 % |
| life table `2B6360` | Guile, M. Bison 14000, Blanka, Sagat 14400, Dan 15200, Kyosuke, Haohmaru 14400, Yun 14000 | 14400, 14400, 14800, 14800, 14800, 13600, 14000, 13200 |
| `132280` | P groove cancels special moves into supers | it does not |
| `062810` | a parry stops the attacker for 20 frames | 17 |
| `1523C0` | A groove starts a custom combo out of an attack in the air | only on the ground, or from a free jump |
| `2B6540` | S groove's charge starts at 3 frames a point (5 with little life) | 4 (6) |
| `153120`, `153270`, `1533D0` | no super out of a move once the opponent is beaten | still comes out |
| `0DBCE0` | Cammy bounces higher and falls slower after her Cannon Spike (gravity 0x6800) | 0x8000 |
| `1115A0`, `1118F0` | Kyosuke cannot be hit during his super's throw | he can |
| `11B900` | Hibiki's super ends a beaten opponent's last life, and empties her gauge | neither |
| `0C61A0`, `0DF780`, `0EEE50`, `1320C0` | flags cleared: Chun-Li's near heavy kick, Akuma's landing, Kim's flying kicks, Maki as she is reset | left as they are |

Said by players (SuperCombo wiki) but not found in the Xbox program: no custom combo off Hibiki's and Maki's throws, no hits on Dan and Rolento lying
down, the throw escape bug. The wiki itself says some of its list is the GameCube version only (Sagat's crouching fierce, Eagle's overhead, P groove's
guard gauge and parry window); here those are as on the Dreamcast.
EO-ISM (the right stick's moves) is a way to control, not a rule: it stays, and with Dreamcast rules its special moves can come out of a roll too.

