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

**A new release:** raise `VERSION` in `CMakeLists.txt`, commit, then push a tag of the same number (`git tag v0.3.0`,
`git push origin main v0.3.0`). GitHub builds, tests and publishes it (`.github/workflows/release.yml`).

## Play together

1. **Host:** *Host a game*, then *Copy the invite*. Send it to your friend.
2. **Friend:** copy it, *Join a friend*, *Paste the invite*, *Copy the reply*. Send that back.
3. **Host:** copy it, *Paste the reply*, then *Start the game* and share your screen (Discord, for example).

The friend is player 2 once the host is in a level. Players 3 and 4 need the game's own settings: F4 > Extras.

A code works once. Give it only to the person it is for: it holds your IP address.

## HD textures

*HD textures* on the start screen opens SkyTextures. It reads the textures from your own disc files, enlarges them 4x with
Real-ESRGAN on your graphics card (45 MB, downloaded once after asking) and puts them into
`Documents\Skylanders\Textures\Spyro's Adventure`, where the game finds them. In the game, F4 > Graphics > HD textures switches
them off. To remove them, delete that folder. The pack is made from Activision's art: keep it to yourself.

Normal, light and reflection maps, soft effects and the menus' pictures are left as they are.

## What works, and what doesn't yet (0.3.0)

| | |
|---|---|
| Direct encrypted connection, up to three friends | yes |
| Controller (Xbox-style) and keyboard, rumble | yes |
| The game's picture and sound for friends | not yet: share the screen until then |
| Friends' own Skylanders | not yet: the host places a figure for them |
| Two routers that both block direct connections | no: use a VPN together |
| PlayStation and Switch controllers | only through a tool that makes them Xbox controllers |

## How it works

- `src/session.*`: one connection. libjuice finds a way between the PCs (ICE). With "Connect over the internet" on, Google's
  public STUN server tells each PC its own internet address; nothing of the game goes through it.
- `src/secure.*`: X25519 keys made fresh for every session, XChaCha20-Poly1305 for every packet.
- `src/codes.*`: the invite and the reply.
- `src/coop.*`, `src/pad_block.*`: the friend's controller, into the shared memory the game reads.
- `src/main.cpp`: the window.
- `tests/`: `link_test` (connection, codes, lost and forged packets) and `pad_test` (a controller up to the point the game reads it).

Third-party code and licenses: `LICENSES.md`.
