# Ghoulies Remastered

An unofficial Windows version of the Xbox game *Grabbed by the Ghoulies* (2003). It runs the original game code from your own disc image, with its own Windows graphics, sound and input behind it.

![The Ghoulies Remastered launcher](docs/images/launcher.jpg)

**You need your own copy of the game.** Nothing from the game is included. This is a free fan project, not made, approved or supported by Rare or Microsoft.

**[Download the latest version](https://github.com/skeezixmccat-coder/Grabbed-by-the-Ghoulies-windows-port/releases/latest)**: take `Ghoulies-Remastered-1.0.11-Windows-x64.zip` under Assets, not GitHub's automatic source archives.

## Screenshots

<table>
  <tr>
    <td width="50%"><a href="https://github.com/user-attachments/assets/5f45d94e-63e3-4151-ab99-07eb9880e15b"><img width="100%" alt="Baron von Ghoul in his golden bathroom, seen in first person" src="https://github.com/user-attachments/assets/5f45d94e-63e3-4151-ab99-07eb9880e15b" /></a></td>
    <td width="50%"><a href="https://github.com/user-attachments/assets/d4a39cb5-0aeb-4c8b-8a4d-941b5117b53f"><img width="100%" alt="Zombies in the icy freezer, seen in first person" src="https://github.com/user-attachments/assets/d4a39cb5-0aeb-4c8b-8a4d-941b5117b53f" /></a></td>
  </tr>
  <tr>
    <td width="50%"><a href="https://github.com/user-attachments/assets/63c3ce07-8dd8-47fc-8dee-355d8b1e73a4"><img width="100%" alt="Baron von Ghoul, glowing red, holds his propeller staff in a blue room with long shadows" src="https://github.com/user-attachments/assets/63c3ce07-8dd8-47fc-8dee-355d8b1e73a4" /></a></td>
    <td width="50%"><a href="https://github.com/user-attachments/assets/62142076-80f1-4d07-aa64-923adc430cbe"><img width="100%" alt="The chef with her giant wooden spoon faces a pack of imps while Cooper sits in a dog bowl" src="https://github.com/user-attachments/assets/62142076-80f1-4d07-aa64-923adc430cbe" /></a></td>
  </tr>
  <tr>
    <td width="50%"><a href="https://github.com/user-attachments/assets/ad6b1567-f3ca-46da-8334-8b559555e4b5"><img width="100%" alt="The statue of Baron von Ghoul under a cloudy night sky" src="https://github.com/user-attachments/assets/ad6b1567-f3ca-46da-8334-8b559555e4b5" /></a></td>
    <td width="50%"><a href="https://github.com/user-attachments/assets/f555197f-2f87-4bdb-a8e8-bf7256437636"><img width="100%" alt="A chandelier lights a green hall, seen from above" src="https://github.com/user-attachments/assets/f555197f-2f87-4bdb-a8e8-bf7256437636" /></a></td>
  </tr>
</table>

| All effects off | All effects on |
|---|---|
| <a href="https://github.com/user-attachments/assets/8d8dd024-0c17-472c-878b-4a192af2d9c0"><img width="100%" alt="Lighthouse, all effects off" src="https://github.com/user-attachments/assets/8d8dd024-0c17-472c-878b-4a192af2d9c0" /></a> | <a href="https://github.com/user-attachments/assets/3e62b3b6-b3ce-442f-a522-b201e6b4bedb"><img width="100%" alt="Lighthouse, all effects on" src="https://github.com/user-attachments/assets/3e62b3b6-b3ce-442f-a522-b201e6b4bedb" /></a> |
| <a href="https://github.com/user-attachments/assets/1d7a1a22-882e-4adf-8fcc-938ec22016a5"><img width="100%" alt="Moonlit hallway, all effects off" src="https://github.com/user-attachments/assets/1d7a1a22-882e-4adf-8fcc-938ec22016a5" /></a> | <a href="https://github.com/user-attachments/assets/3c23b772-14b2-4290-bf16-a68418fdb35e"><img width="100%" alt="Moonlit hallway, all effects on" src="https://github.com/user-attachments/assets/3c23b772-14b2-4290-bf16-a68418fdb35e" /></a> |

Click a picture to see it in full size. There are more, and the story behind the project, on the [1.0.7 release page](https://github.com/skeezixmccat-coder/Grabbed-by-the-Ghoulies-windows-port/releases/tag/v1.0.7).

## What you need

- 64-bit Windows 10 or 11
- A graphics card whose driver supports OpenGL 4.5
- A disc image (`.iso`) of the **USA** release, English / French / German / Spanish / Italian. Full disc images and game-partition images both work. The launcher checks it and will not start with another version.
- A controller Windows knows as an Xbox controller, or keyboard and mouse

Tested by us on one PC only, with Windows 11: fully on an NVIDIA GeForce RTX 5070 Ti, and briefly on the AMD Radeon built into its processor. A player runs it on a ROG Xbox Ally X. **Intel graphics and Windows 10 have not been tested.** Reports are welcome.

## Start

1. Extract the **whole** ZIP to a folder you can write to, not Program Files.
2. Open **Ghoulies.exe**. The programs are not signed, so Windows may show "Windows protected your PC". If the ZIP came from the project's own page, choose **More info**, then **Run anyway**.
3. Choose your disc image. It is only read, never changed. The launcher makes its own pictures from it, which takes a few seconds.
4. Answer three questions (look, ray tracing, controller or keyboard) and press **Play**.

The first start prepares every effect in the game so that play does not stutter later. It shows its progress and takes about half a minute on a fast PC, longer on others. It happens again after a graphics driver update, and when ray tracing is first used.

## With RecompLauncher (optional)

The game is not listed there yet. Once it is, [RecompLauncher](https://recomplauncher.com) can install the game, ask for your disc image and start it without opening this launcher. Most settings are then on the game's page there; your own keys are still changed here, in `Ghoulies.exe`. Both use the same saves and settings.

To start the game from a shortcut or another program: `Ghoulies.exe --play --iso=DISC`. Without `--iso` it uses the disc of the last time.

## HD textures (optional)

Launcher > **Advanced** > **Make HD textures** reads the game's textures from your disc image and enlarges them with your graphics card. It makes about 12,000 pictures (1.6 GB) in `textures\replace`. You can stop and carry on at any time. The result is made from the game's own art: keep it to yourself.

## Controls

| | Controller | Keyboard |
|---|---|---|
| Walk | Left stick | W A S D |
| Attack in a direction | Right stick | Arrow keys |
| Grab, open, continue | A | Space |
| Drop a weapon | B | Backspace |
| Turn the camera | Triggers | Z / C |
| Pause | Start (Menu) | Enter |
| When the game shows X / Y | X / Y | E / Q |
| When it shows White / Black | LB / RB | R / V |
| When it shows Back | View | Tab |
| When it shows the D-pad | D-pad | T F G H |

These are the keys to begin with. Launcher > **Controls** > **Change keys** gives every action another key or a mouse button. The game itself keeps showing controller buttons. The keys below, the F10 menu and photo mode cannot be changed.

| Key | |
|---|---|
| F10, or both sticks pressed in | Settings while you play. "Keep these settings" remembers them. |
| F2 | Photo mode: stop the scene and fly the camera. Start films with the camera locked in place. |
| F3 | First person, just for fun. Look with the mouse, or hold X / Y (E / Q, unless you changed them) to look down / up, both for level. |
| F9 | Screenshot at the full rendered size (from 2x), in `screenshots` |
| F8 | Frame rate display |
| F11 or Alt+Enter | Full screen (to start that way: Advanced > Start in full screen) |

## What it adds

- Rendering from 1x to 12x the original resolution, 16:9 or the original 4:3
- Frame rates from 30 to 240; Automatic follows your screen
- Anti-aliasing (SMAA, FXAA), texture filtering, bloom, contrast, sharpening
- Ambient occlusion, soft shadows, bounced colour
- Optional ray-traced shadows and bounced light. Bounced light costs the most of all settings, the same at 5% as at 100%.
- Field of view, photo mode, first person
- Stereo, 5.1 or 3D headphones, with the rooms' own echo
- All five languages of the disc

In the first questions, "Original" turns the additions off. "Handheld" keeps the HD look but leaves out ambient occlusion, bounced colour and ray tracing, which cost a small graphics chip the most.

## Your files

Everything stays in this folder. Saves are in `native-storage`, settings in `launcher-settings.json`. To move to a newer version, extract it to a new folder and copy those two, plus `textures` if you made HD textures. To remove the game, delete the folder.

Do not share `launcher-art`, `textures`, `native-storage\launcher-cache` or the `shader-` files in `build\native`: they are made from your disc.

## What each setting costs

Measured on a tiny AMD chip with only 2 graphics cores, in the Chapter 5 dining room at 2x, not shown on a screen. With none of these on, it ran at about 153 FPS. Each row turns on just that one thing. Your numbers will differ, but the order should be about the same.

| Turning on | FPS drops to |
|---|---|
| Ambient occlusion with the broad layer | 32 |
| Ambient occlusion, contact only | 40 |
| Bounced colour | 50 |
| Ray-traced shadows | 74 |
| 3x instead of 2x | 82 |
| HD textures | 140 |
| Soft shadows | 144 |
| Anisotropic filtering 16x | 151 |

Ray-traced bounced light was not part of this test. It costs the most of all settings.

### Processor

The game needs little from the processor. Same room at 2x with HD textures and every effect on except ray tracing, a 240 FPS cap and a GeForce RTX 5070 Ti, on a Ryzen 7 9850X3D held back in different ways:

| Processor | Entering the room | Once it settles |
|---|---|---|
| 8 cores, full speed (about 5.5 GHz) | 229–237 | 240 |
| 4 cores, full speed | 229–235 | 240 |
| 2 cores, full speed | 225–229 | 240 |
| 8 cores at 3 GHz | 171–184 | 236 |
| 4 cores at 3 GHz, little cache | 137–147 | 186–190 |
| 2 cores at 3 GHz, little cache | 128–139 | 175–184 |

Clock speed matters most, the number of cores hardly at all. Older processors do less per GHz, so expect lower numbers there. On handhelds and laptops the graphics chip is usually the limit.

## If something goes wrong

- **The game stops:** the launcher shows the reason. Advanced > **Open logs** opens the folder; `report.txt` in the newest one is what a bug report needs, with your graphics card, the chapter and the room.
- **The picture flickers or stays black:** turn off **Direct GPU presenter** on the Advanced page.
- **Slow:** choose the **Handheld** look (Advanced > First-time setup), or see [what each setting costs](#what-each-setting-costs). Ray-traced bounce costs the most of all.
- **A file is missing:** extract the whole ZIP again and check whether your antivirus removed something.
- Never attach disc images, saves, textures or the files named above to a report.

See `KNOWN_ISSUES.md` for limits and `THIRD_PARTY.md` for credits and licences.

## Build it yourself

The complete source of the Windows programs in the release. Original project contributions are GPL-2.0-only; other rights and credits are in `THIRD_PARTY.md` and `docs/`. No game files are included and none are needed to build.

You need Windows with .NET Framework 4.8 and Visual Studio 2022 or newer Build Tools (Desktop development with C++, x86 libraries, Windows SDK). In this folder:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_native.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_launcher.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_hdtextures.ps1
```

That makes `build\native`, `Ghoulies.exe` and `Ghoulies HD Textures.exe`. Start `Ghoulies.exe` from here and choose your own disc image. The HD texture tool also needs the two files of `hd-models` from the release ZIP; `tools\convert_hd_models.py` shows how they were converted.

## Licence

Project code is GPL-2.0-only, see [LICENSE](LICENSE). Third-party parts keep their own licences, see [THIRD_PARTY.md](THIRD_PARTY.md). The licences cover these programs, not the game.
