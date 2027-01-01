# The launcher

`Build.ps1` makes `TellyLauncher.exe`, which the release calls `Ghoulies.exe`. It works on the game folder it lies in.

- Its pictures are made at the first start from the player's own disc into `launcher-art` (`src/ArtBuilder.cs`, `Pic.cs`, `Bink.cs`), and again when `made.txt` there does not fit. `recipe/ASSETS.tsv` and `MEMBERS.tsv` say where on the disc they are; no pictures are included.
- `src/Setup.cs`: the first window and the first questions. To add a question, add an entry in `StartSetup` and its heading to `Headings` in `ArtBuilder.cs`, and raise `Version` there.
- `src/Session.cs`: settings are replaced in one step, with a backup, and never over a change made elsewhere. `src/LaunchCore.cs` checks the disc and starts the game.
- `src/Unattended.cs`: `--prepare` and `--play`, the start without a window. `recomplauncher.json`, one folder up, tells RecompLauncher about both and lists the settings it may show. A new, renamed or removed setting has to be changed there too; the checks try every value in it.
- `recipe/defaults.txt`: the amounts behind "HD" and "Reset to default".
- `Build.ps1 -Tests` needs `GHOULIES_TEST_GAME`, a game folder whose settings point to a supported disc image.
