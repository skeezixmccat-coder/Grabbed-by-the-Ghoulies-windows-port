# Known issues, 1.0.11

## Not tested
- Intel graphics, Windows 10, Windows on ARM, Linux with Wine or Proton, Steam Deck.
- AMD graphics only briefly, on one Radeon built into a processor. A player runs it on a ROG Xbox Ally X.
- 5.1 was checked by measuring all six channels, not on a real set of speakers.

## Limits
- Only the USA release works, as an untouched copy or shrunk with extract-xiso. European, Japanese and otherwise changed discs are refused.
- On ultrawide screens the picture stays 16:9 with bars at the sides.
- Resolution, frame rate cap, widescreen and language can only be changed in the launcher.
- Keyboard keys can be changed in the launcher, controller buttons cannot. The game always shows controller buttons.
- The launcher is in English only. The game itself uses the language you choose.
- The original ran at 30 frames a second. Timing at higher rates was worked out and tested by hand; if something moves or behaves differently above 30, please report the room and your frame rate.

## Graphics
- Ray-traced shadows do not always agree with the shadows that were painted into the rooms by hand.
- Moving things receive ray-traced light but do not cast it.
- Bounced colour (the one without ray tracing) only knows what is on screen, so it can shift a little as the camera turns.
- While a character fades in or out, its shadow has the original hard edge.
- HD textures are enlarged by a neural network. Some come out oddly.

## Sound
- Room echo is played by Windows' own effect with the game's settings. It is close to the console, not identical.
- 3D headphones adds about 15 milliseconds of delay and sounds wrong on loudspeakers.

## Extras
- First person was never part of the game. Expect to see too much of whatever is hitting you.
- In photo mode you can fly out of the room. There is mostly nothing there.
