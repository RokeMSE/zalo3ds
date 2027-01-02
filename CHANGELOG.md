# Changelog

The `build` workflow uses the text under a version as the notes of its release.

## Unreleased

- Hold the console like a notebook: Settings, "Hold". For the right or the left hand, with a
  keyboard of its own that shows the Vietnamese text while you type.
- Photos in the chat are at most 200 pixels wide, so that they fit on the narrow page.

## 1.0.0

The first version that works on a real New 3DS. Version 0.1.0 can stop at "The Zalo login page
changed": please update. Not tested yet on an Old 3DS.

- Fix the sign-in with the QR code.
- Photos show in the chat. L opens one on the whole screen, and Up and Down show the others.
- If the app cannot read Zalo's login page, it saves the page to the SD card for a report.

Zalo can lock accounts that use unofficial clients: use this at your own risk.

To install, download one of the files below. Your session and settings stay.

- `zalo3ds.cia`: install it with FBI, over the old version.
- `zalo3ds.3dsx`: copy it to `sdmc:/3ds/` and open it in the Homebrew Launcher.

Both need custom firmware or another way to run homebrew.

## 0.1.0

The first release: a Zalo client that runs on the console, without a bridge server.

**Not tested yet on a real console, or with the real Zalo servers.** Please report what you
find. Zalo can lock accounts that use unofficial clients: use this at your own risk.

- Sign in with a QR code. The console keeps the session.
- Friends, groups and recent messages. Live messages, quotes and recalled messages.
- Send text, typed in Telex (`tieengs Vieetj`).
- Mention a member of a group, or `@All`.
- Four colour themes.
- Photos, stickers, voice messages and files show only as labels.

To install, download one of the files below:

- `zalo3ds.cia`: install it with FBI. It appears in the HOME menu.
- `zalo3ds.3dsx`: copy it to `sdmc:/3ds/` and open it in the Homebrew Launcher.

Both need custom firmware or another way to run homebrew, on an Old or a New 3DS.
