# SkyLink

A launcher for the PC port of Skylanders: Spyro's Adventure (SSARecomp). It starts the game and lets up to three friends
join it over a direct, encrypted connection between the PCs. Fan project, not affiliated with Activision.

Developed by **prodbyxiouh**. Free to use, change and share under the [MIT License](LICENSE). The third-party parts
keep their own licences, listed in `LICENSES.md`.

## Get it

Download `SkyLink.exe` from the [latest release](https://github.com/xiouh/SkyLink/releases/latest) and open it. That one file is
all you need. It keeps itself up to date: when there is a new release it downloads it from this page, checks it and offers to
restart. *HD textures* fetches its own program the first time. The exe isn't signed, so Windows may ask first: *More info*,
*Run anyway*.

## Build it yourself

Double-click `build.bat`. It needs Visual Studio 2022 with "Desktop development with C++", runs the tests and puts
`SkyLink.exe` next to it. With its source next to it SkyLink doesn't use the releases: it checks the source each time it opens
and builds a new version when something changed.

**A new release:** raise `VERSION` in `CMakeLists.txt`, commit, then push a tag of the same number (`git tag v0.8.0`,
`git push origin main v0.8.0`). GitHub builds, tests and publishes it (`.github/workflows/release.yml`).

## Do I need the game?

To host, to play alone, or to join in your own game: then you need the [PC port](https://github.com/xiouh/SSARecomp) and your own Xbox 360
disc. SkyLink doesn't come with the game and doesn't link to copies of it. **Friends who join by watching the host's screen need only SkyLink**, in the same
version as the host: it says so when they differ and fetches the right one.

## On a USB stick

SkyLink, the port and your own disc files in one folder: plug the stick into any PC, open `SkyLink.exe` and play. Nothing is
installed, the Visual C++ runtime comes along, and the saves stay on the stick, so the PC is left as it was.

    .\tools\make-portable.ps1 -To E:\SkyLink

It copies from this PC, so set the port up here first. About 8 GB: use a 16 GB stick and give it a while. Run it again
whenever SkyLink or the port changes and only what differs is copied; `-NoRom` leaves the disc files alone.

| | |
|---|---|
| `SkyLink.exe` | open this |
| `skylink.ini` | the settings. Its being next to SkyLink.exe is what keeps everything on the stick |
| `Game\` | the port, and in `rom\` the files from your own disc |
| `UserData\` | saves, Skylanders, pictures, HD textures |

The drive letter doesn't matter: `skylink.ini` holds the game's place relative to the stick, so E: on one PC and F: on the
next both work. Take that file away and SkyLink is itself again, with its settings in `%LocalAppData%\SkyLink` and the game's
saves in `Documents\Skylanders`.

The disc files on the stick are yours. They are no more part of SkyLink there than anywhere else: the script copies your own
files between your own drives, and nothing about them is uploaded or committed. Don't pass the stick on.

### The launcher and nothing else to click

If you would rather the stick didn't hold a folder:

    .\tools\make-portable.ps1 -To E:\SkyLink -OneFile

That leaves two files on it, `SkyLink.exe` and `SkyLink.dat`. Open the launcher. The first time, it sees the data file next
to it and lays the game out beside itself with a bar to watch - about half a minute on a quick stick - then carries on as
usual. After that it opens straight away.

**The game can't go inside `SkyLink.exe` itself.** A Windows program can't be larger than 4 GiB: the loader refuses one byte
over it with "not a valid application for this OS platform", and measuring it, 4,292,154,880 bytes loads where
4,296,349,184 doesn't. A disc is 7.45 GB. Compressing it is no help, because it is mostly Bink video (3.14 GB in `movies\`)
and packed audio (2.27 GB), both compressed already - `global.str` gzips to 99.5% of itself and `default.xex` to 100.0%. Even
leaving out every cutscene it comes to 4.30 GB, still over. So a data file beside the launcher is as near as the platform
gets to the game coming with it.

The stick has to be **exFAT or NTFS** - FAT32 can't hold a 7.5 GB file - and it wants **about twice the room**, near enough
16 GB, because it ends up holding `SkyLink.dat` and the game laid out from it. Once that has happened you can delete
`SkyLink.dat` and keep the folder, which works on its own. The folder has neither problem, so take it unless the file count
is what you're after.

Packing doesn't copy the game twice on your own PC: it builds the layout out of hard links first, so staging costs nothing
and only the finished `SkyLink.dat` is written. `-Stage <folder>` puts that staging somewhere else; it has to be on the same
drive as the port for the links to be free.

The format is plain: the files, an index, then a trailer at the very end, so it can be found by seeking back from there
whatever sits in front of it ([`src/bundle.h`](src/bundle.h)). Nothing is compressed, for the reason above. Opening the
launcher again replaces only files whose size doesn't match, which is what makes the second start immediate and what puts a
damaged stick right on its own; it is a size check and not a hash, because hashing 7.5 GB at every start would cost minutes.

`SkyLink.dat` is something you make on your own PC, from your own files, for your own stick. It is never part of a release:
the workflow in `.github/workflows/release.yml` builds on a clean GitHub runner, which has no disc, and uploads only
`SkyLink.exe`, `SkyTextures.exe` and `version.txt`.

## Play together

1. **Host:** *Host a game*, then *Copy the invite*. Send it to your friend.
2. **Friend:** copy it, *Join a friend*, *Paste the invite*, *Copy the reply*. Send that back.
3. **Host:** copy it, *Paste the reply*, then *Start the game* and share your screen (Discord, for example).

The friend is player 2 once the host is in a level. Players 3 and 4 need the game's own settings: F4 > Extras.

### Both have the game (experimental)

The friend chooses *Play in my own game* before pasting the invite. Each PC then runs its own game, so the friend sees a sharp
picture without a screen share's delay. It needs the [prodbyxiouh edition of the port](https://github.com/xiouh/SSARecomp) in the
same version on both PCs, each built from its owner's own disc.

- On each PC you are player 1 and your friend is player 2, in the Player 2 place only (two players).
- Each of you loads your own save, puts on your own Skylander and goes to the same level. Your friend's Skylander comes by itself.
- Controls, places and Skylanders are shared, and so are the chests, gems and coins you take while you are in the same
  level: what one of you takes is gone in the other's game too. **Enemies, switches and progress are each game's own**,
  so they can still differ.
- Your friend's Skylander is put right when it drifts off. Pausing one game doesn't pause the other.

A code works once. Give it only to the person it is for: it holds your IP address.

## HD textures

*HD textures* opens SkyTextures. It reads the textures from your own disc files, enlarges them 4x with
Real-ESRGAN on your graphics card (45 MB, downloaded once after asking) and puts them into
`Documents\Skylanders\Textures\Spyro's Adventure`, where the game finds them (on a stick: `UserData\Textures\Spyro's
Adventure`, and the upscaler is kept there too). In the game, F4 > Graphics > HD textures switches
them off. To remove them, delete that folder. The pack is made from Activision's art: keep it to yourself.

Normal, light and reflection maps, soft effects and the menus' pictures are left as they are.

## Pictures and music

The scenes are SkyLink's own, modelled and rendered with Blender by the scripts in `tools/`. The title theme isn't part of SkyLink:
when the port has read it from your own disc, SkyLink plays that file from your PC. Otherwise it plays "Between the Islands", a
tune made for it (`tools/tune.py`). The loudspeaker in the menu switches the music off; it also stops while you play.

Your own pictures can take the place of SkyLink's: Settings > *Your own pictures*. They are read from a folder on your PC and are
never part of SkyLink. Please don't add pictures from the games to this repository.

## What works, and what doesn't yet (0.10.0)

| | |
|---|---|
| Direct encrypted connection, up to three friends | yes |
| Controller (Xbox-style) and keyboard, rumble | yes |
| The game's picture and sound for friends | not yet: share the screen until then |
| Friends' own Skylanders | when both have the game; otherwise the host places a figure for them |
| Both have the game | experimental: two players; chests and treasure are shared, enemies aren't |
| Two routers that both block direct connections | no: use a VPN together |
| PlayStation and Switch controllers | only through a tool that makes them Xbox controllers |

## How it works

- `src/session.*`: one connection. libjuice finds a way between the PCs (ICE). With "Connect over the internet" on, Google's
  public STUN server tells each PC its own internet address; nothing of the game goes through it.
- `src/secure.*`: X25519 keys made fresh for every session, XChaCha20-Poly1305 for every packet.
- `src/codes.*`: the invite and the reply.
- `src/coop.*`, `src/pad_block.*`: the friend's controller, into the shared memory the game reads.
- `src/together.*`, `src/together_block.h`: both have the game, and the loot each game loses. The port's half is
  `src/hooks/together_hook.cpp` and `src/hooks/loot_hook.cpp` there.
- `src/main.cpp`: the window, and the page that lays `SkyLink.dat` out the first time a stick is opened.
- `src/bundle.*`: what is in that file, and putting it there (`SkyLinkBundle.exe`, built by `build.bat`).
- `tests/`: `link_test` (connection, codes, lost and forged packets) `pad_test` (a controller up to the point the game reads it)
  `together_test` (both have the game, with stand-ins for the two games), `portable_test` (the stick's paths, and a new drive
  letter) and `bundle_test` (a stick packed into one file and laid out again).

Third-party code and licenses: `LICENSES.md`.
