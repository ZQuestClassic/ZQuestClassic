# Packaging Quests

This is currently Windows only.

With ZQuest's `File -> Export -> Package` you can generate a standalone app bundle that plays just your quest.
This gives you the option to distribute your quest in a way that allows people to play without
grabbing any other files, or even needing to select a file when starting a save slot.

All following examples assume a qst file `game.qst` with a title "My Game" (as set in the quest header). The package would look like this:

```
- My Game
	- My Game.exe
	- data/
		- zplayer.exe
		- zc_args.txt
		- game.qst
		- ... all support files ...
```

This is located in the `packages` folder of the root installation folder.

Double clicking `My Game.exe` launches `./data/zplayer.exe` with the CLI
switches listed in `zc_args.txt`. By default, the export tool provides
these switches:

> `-only game.qst -window-title "My Game"`

You can set whatever else you like. For example, if you want to skip the
save file screen entirely, you can use `-standalone` instead of `-only`.

Every time a package export is done in ZQuest, the folder is created
from scratch.

To include additional files, make a folder `./packages/My Game_extra`
and place whatever your quest needs (music, images, `zc_args.txt`,
`zc.cfg`, etc). The export tool will copy this folder into the package
folder at the end, which allows you to overwrite whatever you want.

# Customizing your package

If certain assets are found in ZC's folder, ZC will use them instead of default assets. To provide your own asset for whatever feature, add it to the `My Game_extra` folder as indicated.

Each feature lists the versions of ZC that support it. Other versions ignore the file.

## Icons

Supported in: 2.55, 3.0

If a PNG is present at `icon.png`, it will be used as the icon for the exe.
Only PNG is supported, and it must be 32bpp ARGB.

## Logo

Supported in: 3.0

If a PNG is present at `assets/logo.png`, it will be used on the title screen and the save select screen.

## Title Background

Supported in: 3.0

If a PNG is present at `assets/title_background.png`, it will be used as the background of the title screen,
in place of the default one (and of any holiday one).

It is stretched to fill the screen, which is 256x224 pixels. For a more detailed image, use a larger size
with the same proportions, such as 1024x896.

The title screen does not show when using `-standalone`.

## Title Music

Supported in: 3.0

If a MP3 is present at `assets/title_music.mp3`, it will be used on the title screen.
