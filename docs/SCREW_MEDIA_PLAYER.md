# SCREW Media Player

Native Qt 6 music and video player for SCREW OS (`org.screwos.mediaplayer`, binary `screw-media`).
Playback uses Qt Multimedia with the GStreamer backend; tags and cover art are read with TagLib.
No Electron, no web view.

## Layout of the code

| Path | Purpose |
|---|---|
| `media/core` (`screw_media_core`) | No-GUI logic: media types, TagLib metadata + cover art, SRT/VTT parser, play queue (shuffle/repeat/history), JSON library |
| `media/app` (`screw_media_ui`, exe `screw-media`) | Widgets: window, pages (Home, Music, Videos, Playlists, Settings/About), playback bar, Now Playing, player wrapper, MIME-default editor |
| `desktop/shell/builtin_apps.cpp` | Hosts the player as a shell app (theme sync, notifications, command socket) |
| `config/rootfs/usr/share/applications/screw-media.desktop` | File associations (audio + video MIME types) |
| `config/rootfs/etc/xdg/mimeapps.list` | Makes it the default for those types |
| `config/rootfs/etc/xdg/labwc/rc.xml` | `XF86Audio*` keybinds call `screw-media --play-pause/--pause/--stop/--next/--previous` |

## Features

* Music: MP3, WAV, FLAC, AAC/M4A, OGG/Opus and whatever else the installed GStreamer plugins decode
  (Settings → Formats shows what this system really supports). Play/pause/next/previous/seek, volume/mute,
  shuffle, repeat (off/all/one), speed 0.5–2x, queue (reorder by drag, remove, play next), playlists
  (create/rename/delete, names unique), embedded metadata and artwork, recents, favourites.
* Video: MP4, MKV, AVI, WebM, MOV. Fullscreen (double-click, `F`/`F11`, Esc exits), seek, speed, external
  SRT/WebVTT subtitles (auto-detected next to the video, also `name.lang.srt`) with delay, embedded subtitle and
  audio track selection, aspect Fit/Fill/Stretch, floating mini player, resume position (not saved in the first/last 5 s).
* Library: scan chosen folders (re-scanned at startup, so added/removed files are picked up), add files or
  folders, search, sort, remove entries. **Removing an entry never touches the file.** Stored in
  `~/.local/share/screw/media/library.json`; a damaged file is moved to `library.json.corrupt`.
  Video thumbnails are real decoded frames cached in `~/.cache/screw/media/thumbs`.
* Errors: unplayable files give a toast and the queue skips to the next entry; non-media files are refused.
* Integration: single instance (`QLocalServer`), "Open with" from File Manager via `xdg-open`, desktop notifications
  (freedesktop D-Bus / shell notifications) on track change (toggle in Settings), "Make default" button
  edits only the media lines of `~/.config/mimeapps.list`.
* Themes: follow SCREW OS, or force light/dark.

## Shortcuts

Space play/pause, Left/Right seek 5 s (Shift: 30 s), Up/Down volume, M mute, N/P next/previous, S shuffle, R repeat,
`[` / `]` speed, F/F11 fullscreen, Esc leave fullscreen, Ctrl+O open files, Ctrl+Shift+O add folder, Ctrl+F search,
Ctrl+1..5 pages, Ctrl+Q quit. Media keys: Play/Pause/Stop/Next/Previous.

## Command line

`screw-media [files…]`, `--play-pause --play --pause --stop --next --previous` (forwarded to the running player).

## Build and test

```
cmake -S . -B build/gui && cmake --build build/gui --target screw-media
ctest --test-dir build/gui -R media
```

Build deps: `qt6-multimedia-dev libtag1-dev`. Runtime: `libqt6multimedia6 libqt6multimediawidgets6 libtag1v5`
and the GStreamer plugin packages (`good`, `bad`, `ugly`, `libav`, `pipewire`) listed in `config/packages-*.list`.

* `test_media_core` – types, subtitles, queue, metadata/cover art from real files, library, playlists, corruption.
* `test_media_ui` – real playback through GStreamer: play/pause/seek/volume/speed/auto-advance/repeat, broken files,
  external and embedded subtitles, audio-track switch, decoded frames reach the sink, fullscreen, resume, thumbnails,
  playlists, queue, themes, remote commands, MIME defaults. It needs an audio output device; without one it
  reports SKIP (the container used a PulseAudio null sink).

## Known limits

* Codecs depend on installed GStreamer plugins; ASS/SSA styling is not rendered (SRT/VTT and embedded text tracks only).
* Aspect modes are Fit/Fill/Stretch only (no forced 16:9/4:3).
* The mini player asks for always-on-top; whether it is honoured is up to the compositor.
* No hardware-decode tuning or DRM. True picture-in-picture is provided as the floating mini player.
* A tray/desktop widget for now-playing is not implemented; desktop control is via media keys, notifications and the app.
* Verified in a nested labwc session with a null audio sink: no real speakers or physical media-key hardware were available.
