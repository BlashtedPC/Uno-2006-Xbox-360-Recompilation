# RexLiveless Guide translations

Japanese, German, French, Spanish, Italian, Korean and Brazilian Portuguese for the Guide and its on-screen panels.
The translations were written by Claude and have not been checked by native speakers.

## Using them in another recomp
1. Copy this folder.
2. Before the Guide fonts are built, call `guide_lang::SetLanguage(code)`: the player's choice, or
   the system's first preferred language (anything unsupported is English).
3. Pass strings through `guide_lang::Tr()` where they are measured and drawn (`ui.cpp` `Measure`,
   `Text`, `TextFit`, `Caps`, `CapsWidth`, `FitCapsLabel`, plus any direct `AddText`).
4. Japanese and Korean need a system CJK font merged into the Guide fonts (see `ConfigureFonts`).
5. Add the game's own strings to `guide_lang.tsv` (`{}` marks a name or other text, `{#}` a number) and run
   `python make_table.py`.

Not translated on purpose: welcome message, message of the day, daily ticker and credits.
