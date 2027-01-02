# zalo3ds
<p align="center">
  <img src="icon.png" alt="Image description" width="100">
</p>


An unofficial, standalone Zalo client for the Nintendo 3DS, old and new. The console talks to
Zalo directly. There is no bridge server.

**Zalo can lock accounts that use unofficial clients. USE THIS AT YOUR OWN RISK.**
This project has no connection with Zalo, VNG or Nintendo.

## Status

![alt text](image.png)

- Host tests pass against a mock server that uses zca-js 2.4.0 for its cryptography.
- The console program builds with devkitPro, and `check-cia.sh` checks the `.cia`.
- Works on a real New 3DS with the real Zalo servers.
- **Not yet tested:** an Old 3DS.

## Install

Download a file from the [latest release](https://github.com/RokeMSE/zalo3ds/releases/latest).
[CHANGELOG.md](CHANGELOG.md) has the changes.

| File | To use it |
| --- | --- |
| `zalo3ds.cia` | Install it with FBI. Needs custom firmware. It appears in the HOME menu |
| `zalo3ds.3dsx` | Copy it to `sdmc:/3ds/` and open it in the Homebrew Launcher |

## Build

Without a toolchain: push this folder to a GitHub repository. The `build` workflow makes
both files; download them from the run's artifacts.

With devkitPro (`3ds-dev`, `3ds-curl`, `3ds-libjpeg-turbo`, `3ds-mbedtls`, `3ds-zlib`):

| Command | Makes |
| --- | --- |
| `make` | `zalo3ds.3dsx` |
| `make cia` | `zalo3ds.cia` |

`make cia` also needs [makerom](https://github.com/3DSGuy/Project_CTR). Its Linux download
needs glibc 2.38, which the devkitPro container does not have: run `make` there, and then
`./make-cia.sh` on a newer system, as the workflow does.

`icon.png` must have 48 x 48 pixels. After a change, run `./make-banner.sh` to make the
picture for the HOME menu again.

## Controls

| Screen | Keys |
| --- | --- |
| Lists | Up/Down select, A open, L chats, R contacts |
| Chat | D-pad, Circle Pad or stylus scroll, X write, A send, B back, Y Telex on/off, L photo, R mention (groups) |
| Photo | Up older, Down newer, B back |
| Mention | Up/Down select, L/R page, A add, B back |
| Settings | Up/Down select, A change, B back |
| Book | The same keys, and a keyboard on the touch screen |
| Everywhere | SELECT settings, START exit |

Touch works for all of these. The settings are on the bottom screen: Telex, the colours
(blue, green, pink or dark), how you hold the console, and signing out.
`sdmc:/3ds/zalo3ds/settings.json` keeps them.

Set **Hold** to "Book" to turn the console on its side and read it like a notebook. With
"right hand", turn it to the left: the touch screen is the right page. With "left hand",
turn it to the right. Up on the D-pad and the Circle Pad is still up for you. The system
keyboard cannot turn, so the page has a keyboard of its own, which shows the Telex result
while you type. X still opens the system keyboard.

Type in Telex on the system keyboard (`tieengs Vieetj`). The app converts the text
when the keyboard closes and shows it before you send it. Turn Telex off for English.

In a group, R adds `@All` or a member at the end of the text. The system keyboard shows
the name without Vietnamese marks; do not change it there, or it becomes normal text. The
line above the text counts the mentions. The list has up to 300 members.

## What works

QR login, saved session, friends and groups, recent messages, live messages, sending
text, mentions, read receipts, recalled messages, quotes, and automatic reconnect. A
message that mentions you has a bar at its left side, and an `@` in the list of chats.

Photos show in the chat, and L opens one on the whole screen. They must be JPEG or PNG
files. A thread of their own downloads them, and only those that are near the view.

Stickers, voice messages and files show as labels such as `[Sticker]`. There are
no calls, no sending of media, and no history beyond what Zalo Web sends at the start.

## Code

| Path | Contents |
| --- | --- |
| `core/util` | AES-CBC, AES-GCM, MD5, the login key, inflate |
| `core/http` | HTTPS with cookies, WebSocket |
| `core/zalo` | Login, API calls, socket events |
| `core/session` | Worker thread, reconnect, chat store |
| `core/photos`, `core/picture` | Download thread, and JPEG and PNG files at a small size |
| `core/mention` | The text that the user writes, with its mentions |
| `core/telex` | Telex and composition of Vietnamese letters |
| `ui/ui` | The screens, without platform code |
| `ui/hold`, `ui/layout` | The console as a book: turning, and where things are |
| `ui/keyboard` | The keyboard for the book |
| `ui/text`, `ui/qr`, `ui/settings` | Text layout, QR image, settings and colours |
| `platform/3ds` | citro2d, input, keyboard, start-up, and the files for the `.cia` |
| `host` | Draws the screens on a computer |

`./tests/run.sh` builds and runs the tests on Linux. `./tests/shots.sh <NotoSans-Regular.ttf>`
then draws each screen into `build/test/shots`. `.clang-format` has the code style.

On a New 3DS the network thread has its own core, and the program runs at 804 MHz. On an
Old 3DS the thread shares a core with the interface, which goes first.

## Security

`sdmc:/3ds/zalo3ds/session.json` contains the login cookies without encryption. Anyone
with the SD card can use the account. To end the session, remove the device in Zalo on
your phone; signing out here only deletes the file. TLS certificates are always checked
against `romfs/cacert.pem`.

## Credits

Protocol: [zca-js](https://github.com/RFS-ADRENO/zca-js) (MIT). JSON: nlohmann/json (MIT).
Images: libjpeg-turbo (BSD) and stb (public domain). Font: Noto Sans (OFL 1.1). Certificates: Mozilla, through
certifi (MPL 2.0).
