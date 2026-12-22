# Clipfin

A native Windows tray recorder. Press **F8** to save the last 30 or 60 seconds of a game, or record a display at 60 or 120 FPS. Drag the finished MP4 straight into another app.

**[Download Clipfin for Windows x64](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin.exe)** · [Portable ZIP with guide and licenses](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin-Windows-x64.zip) · [Releases and checksums](https://github.com/XDeeMaX/Clipfin/releases/latest)

Requires Windows 11 x64 and an NVIDIA GPU with H.264 NVENC support and a compatible driver. Version 1.2.1 is unsigned. No installer, FFmpeg, Python, or account is required. See the [Code signing policy](#code-signing-policy).

| Choose a display | Set a size limit | Trim or split |
|:---:|:---:|:---:|
| <img src="docs/home.png" alt="Monitor picker, recording settings and recent clips" width="288"> | <img src="docs/share.png" alt="Export destination and custom megabyte limit" width="288"> | <img src="docs/cut.png" alt="Frame preview and trim handles" width="288"> |

**Updating to [1.2.1](https://github.com/XDeeMaX/Clipfin/releases/tag/v1.2.1)?** Save any play you want to keep, finish your recording, then quit Clipfin from the tray before replacing the executable. Opening a second copy brings up the running version.

## Auto Replay

1. Choose **30 s** or **60 s**, a resolution and a frame rate. Open **Auto Replay · Off** at the top of the panel or in the tray menu. Select a playback output if your headphones are not the Windows default. To include your voice, choose a mic and enable **Include microphone**. Both Auto Replay and its mic start disabled. The choices are remembered independently of the manual audio source.
2. Enable **Auto Replay for recognized games**. Waiting uses no capture devices. A recognized game must be in front. Auto Replay requests only its window from Windows Graphics Capture. If Clipfin cannot isolate the window, it stays off or pauses. It never switches to the whole display. Use borderless fullscreen for the best chance of seeing the overlay.
3. **Replay · 24 s · F8** means 24 seconds of gameplay are available in memory. **MIC** means the optional mic is live. The stereo track includes everything sent to the chosen Windows playback endpoint, including music, calls and notification sounds. A different output or an exclusive device may be inaudible. If a selected mic fails, playback continues with a warning. Clipfin never substitutes another mic.
4. Press the displayed shortcut or select **Save replay** in the tray. Clipfin pins the play at that moment, shows **Saving…**, then confirms the duration and current state once the MP4 is complete in **Temporary**. Capture can continue while the file saves. Early presses save what is available. A full buffer starts at a clean keyframe, usually within half a second of the selected length. Only one save runs at a time.
5. Alt+Tab or opening a supported recorder pauses game video, playback and mic input. **Paused** shows how much is held in memory. F8 saves that play and leaves capture paused. Choose **Save & Resume** or **Discard & Resume** to start fresh. If the exact play has been saved, choose **Resume**. A choice made in the panel waits for the original game to return. Another interruption during a save cancels the restart.
6. **Stop replay** releases input, clears unsaved history and blocks automatic restarts for that game process. A save already requested finishes. On a write failure after stopping, only the requested clip stays in memory for **Retry save** or **Discard clip**. Quitting releases it. Completed clips follow the standard ten-group Temporary rotation and can be dragged, copied, shared or kept.

**Display replay** is a separate, session-only control below the display picker. It deliberately includes the selected monitor, other windows and the manual audio source, even when switching apps. **REC** and elapsed time mean a manual recording is writing a file. Stop replay before starting a manual recording.

### Recognition and feedback

| Buffering with the mic | Holding a play |
| --- | --- |
| <img src="docs/replay-active.png" width="204" alt="Replay · 24 s · MIC · F8"> | <img src="docs/replay-paused.png" width="184" alt="Paused · 24 s · F8"> |
| **Recording directly to disk** | **Finished saving after Stop** |
| <img src="docs/recording-active.png" width="128" alt="REC · 01:42"> | <img src="docs/replay-saved.png" width="267" alt="24 s saved · Capture off · Temporary"> |

- Recognition uses local executable, game library and window class rules in [game_rules.h](game_rules.h). Fullscreen alone is insufficient. Custom installations, elevated or protected games and unusual engines can be missed. Overlays drawn inside the game itself can be part of the game image.
- Manual recording has priority. The current detector checks for process names associated with OBS Studio, Streamlabs, Bandicam, Medal, XSplit and Action! in this Windows session. A supported process counts even when minimized or idle. This is a limited list of signatures, with live compatibility still to be verified. A blocked start stays off for that game session. A held play stays paused when the other app closes.
- During replay, **F8** saves, **F9** pauses or resumes and **F10** stops. **F7** is an independent backup for a game that handles F8 itself. The label shows F7 if Windows cannot reserve F8, or **Tray** if both are busy. A conflict never turns a pause or stop key into a save key.
- **… → Recording overlay** controls the click-through status label or optional clickable timer. After three seconds of capture, **REC**, **Replay** and the timer fade to two-thirds opacity over 0.6 seconds. A translucent label still means capture is active. Pausing, saving and errors stay prominent. Windows must accept capture exclusion before the label appears. Exclusive fullscreen can hide it. Check the tray for status, target, audio and available commands.
- **… → Save feedback** controls the 3.2-second confirmation and sound independently. Two rising notes confirm a finalized MP4. A falling tone signals failure. An overlapping clip may include an earlier chime through playback audio.

NVENC encodes once while replay runs. A bounded buffer holds compressed H.264 and stereo PCM. A worker writes the MP4 and encodes AAC on save. The packet limit is 180 MiB or 360 MiB for 30 or 60 seconds respectively. GPU surfaces, driver allocations and a pending save use additional memory. Gameplay performance depends on the game and GPU load. Nothing is uploaded.

## Start recording

1. Run **Clipfin.exe**. Click the Clipfin icon in the notification area to reopen the panel. If Windows hides it, open the tray overflow beside the clock.
2. Choose a display, resolution and frame rate. Native uses the current desktop dimensions, including portrait orientation. Other aspect ratios add borders to preserve the full picture.
3. Select an audio source and use **Test** to check the stereo meters. Choose **Permanent** or **Temporary**, then click **Start recording**.
4. Stop with the shortcut, the panel, or the optional timer. Drag a recent clip, select **Copy** and paste it, or open **Share** to edit it.

| Shortcut | Action |
|---|---|
| **F8** | Save the current or paused play. **F7** also saves if the game intercepts F8. |
| **F9** | Pause. Press again to save an unsaved play and resume, or resume directly after saving. |
| **F10** | Stop replay or finish a manual recording. A pending replay save finishes. |
| **F6** | Show or hide the panel |
| **F5** | Start a manual recording only when the idle Clipfin panel has focus |
| **Esc** | Close the panel or return to the previous screen |

Discard & Resume stays in the panel and tray. No single key silently discards a play and restarts. The tray shows available shortcuts. Startup with Windows is optional in the **…** menu.

## Working with clips

- **Keep or rotate.** Permanent recordings go to `Videos\Clipfin` by default. Temporary mode keeps the newest 10 temporary recordings in `%LOCALAPPDATA%\Clipfin\Temporary`. Saving the 11th deletes the oldest temporary recording and its temporary exports. Use **Keep** on any file you want to retain. Copying a file reference to the clipboard does not protect it from cleanup.
- **Fit an upload limit.** Pick a preset for ChatGPT, YouTube, Facebook, Gmail or email, or enter a custom limit in decimal MB. Presets are editable estimates. A file that fits is copied unchanged. Otherwise Clipfin makes a separate copy and checks its size. Compression can reduce detail, resolution or frame rate.
- **Trim or split.** Set the size limit, then select **Trim / split**. Drag the handles to preview a range or use the 0.1-second controls. Splitting uses the entire original and saves numbered MP4s under the chosen cap.
- **Record music.** Choose system playback, a Windows recording input, or the dedicated Scarlett 2i2 4th Gen stereo loopback option at 44.1 or 48 kHz. When using a DAW, play a few seconds and verify the meters before taking a full recording. Audio is encoded as stereo AAC at 192 kbps.
- **Stay local.** Clipfin never uploads your files. Attachment support depends on the receiving app. Windows recording inputs can include a microphone, and system audio can include other apps and notifications.

For a walkthrough, [download the illustrated offline guide](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin-Quick-Guide.html).

## Code signing policy

Clipfin is seeking free signing through the [SignPath Foundation](https://signpath.org/). Approval is pending application and review. The following attribution applies only to future releases signed through this program.

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org/).

[XDeeMaX](https://github.com/XDeeMaX) is the maintainer, committer, reviewer and signing approver. The maintainer reviews outside contributions, starts each [release build](.github/RELEASING.md) manually and must approve each signing request. Check the release notes and the executable's Digital Signatures tab before relying on a signature.

### Privacy policy

Clipfin processes video and audio locally. It saves clips in your selected folders and keeps preferences and temporary file tracking in the Windows registry. Game and recorder detection runs locally. Clipfin has no analytics or automatic uploads. This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it. Apps and services you choose to share clips with have their own privacy policies.

## License

Clipfin is open source under the [GNU General Public License version 3 only](COPYING.txt) (`GPL-3.0-only`). Third-party notices appear below and in the corresponding headers. The project is provided without warranty.

## Build

Use Visual Studio 2022 with the C++ desktop toolset, Windows SDK, C++/WinRT and fxc. Run **build.cmd** from the extracted folder. The release is **build\Clipfin.exe**. Start it normally for the panel or with **--tray** to start hidden. A second launch brings up the existing instance. The project uses no package manager or network calls. No FFmpeg or Python installation is required for the app or its build.

- main.cpp, extras.h, files.h and paint.h implement the tray, display selection, clip library, retention, local file transfer and trim UI.
- capture.cpp, game_window.h, sound.h, replay_mix.h and screen.hlsl implement game window capture, DXGI display duplication, D3D11 conversion, NVENC H.264, stereo audio and MP4 output.
- game_rules.h, auto_replay.h, replay_session.h and replay_ui.h handle recognition, session state, global shortcuts and overlays. replay.h and replay_writer.h own buffered samples and independent saves.
- compact.cpp uses Windows Media Transcoder for bounded exports and Windows Media Editing for frame previews.
- icons.cpp generates both icons. The generated versions are included.
- Build flags in build.cmd isolate QA helpers from the release binary.

## Calibration tools

Use **build.cmd test** to build the console harness. The replay test uses an offscreen D3D11 moving pattern and generated stereo tone. It uses no live desktop or microphone input. Use fresh scratch folders outside this checkout. Arguments are output folder, buffer seconds, width, height, FPS, audio mode and save times in milliseconds. Audio modes are 0 for silent, 1 for the original tone, 2 for distinct playback tones and 3 for playback plus a delayed mic tone.

~~~powershell
$qa = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("ClipfinQA-" + [guid]::NewGuid()))
.\build\test.exe replay "$qa" 30 1920 1080 60 3 1800 31620 33750
.\build\test.exe replay "$qa" 60 2560 1440 120 3 8000 61425 63380
~~~

Build **build.cmd preview** separately from the console and release builds. With a new empty scratch directory as working directory, **preview.exe --session-tests** exercises generated media, simulated foreground and recorder changes, shortcut dispatch, delayed and failed saves, retention and drag payloads. It creates session.log and offscreen UI images. **preview.exe --lights-only** tests status pixels, labels and generated cue data. Both commands avoid real capture, global shortcut registration, playing sounds and the production media folder.

The full preview build checks the shortcut, save, overlay, retention and drag behavior in a scratch directory. On a landscape display it samples one pixel of a calibration patch via Desktop Duplication to verify overlay exclusion. It briefly toggles the test light's exclusion for a positive control. It never saves a screen image from this probe.

Run build\test.exe without arguments to enumerate attached monitors. Running the capture test overlays a test pattern briefly and records the selected screen. Run it only when that screen is safe to record. Supply an absolute writable filename stem without an extension. For example, in PowerShell from this directory, use the following commands.

~~~powershell
.\build\test.exe 1 120 "$PWD\master" 6000 1
.\build\test.exe 2 60 "$PWD\portrait" 2200 0
.\build\test.exe export "$PWD\master.mp4" 1
.\build\test.exe parts "$PWD\master.mp4" 2
.\build\test.exe trim "$PWD\master.mp4" 1
.\build\test.exe meter asio 1200
~~~

The final 1 in the first capture enables the Windows audio stream with synthetic audio substituted in the QA writer. The separate stereo hardware test used the production writer with no substitution. The meter checks signal without writing any audio. The preview build expects master.mp4 in a clean scratch folder, creates its own disposable test files in a retention subfolder and checks the display, file drag payload, clipboard payload and cleanup logic. Close the running utility before testing shortcut availability. Run **build.cmd preview**, then launch build\preview.exe with that scratch directory as the working directory. It writes preview.log and example UI screenshots. Never run preview in a folder holding other recordings.

## Verification for 1.2.1

The hidden session harness passed 69 checks, including simulated game and recorder transitions, key conflicts, interruption during Save & Resume, retry after Stop, output retention and drag payloads. The overlay harness passed 52 checks, including opacity transitions on hidden Windows overlays, status rendering at five scales and generated sound cues. The shortcut tests sent Windows messages directly to the hidden test window without registering global keys.

Earlier 1.2.0 synthetic runs submitted 2,052 frames at 1080p60 and 7,753 frames at 1440p120 with zero missed frames. Decoding confirmed monotonic timestamps, the expected frame counters, distinct stereo channels and optional mic tone. Live game isolation, physical device mixing, real keyboard conflicts and game frame pacing remain unverified.

## Earlier calibration and limitations

- The calibration setup used an RTX 3050 with a 2560 × 1440 landscape display and a 1440 × 2560 portrait display at both frame rates. The landscape 120 FPS test decoded 720 consecutive changing frames in 6 seconds. The portrait 120 FPS test decoded 361 consecutive changing frames in about 3 seconds. These were short calibration runs. Performance under long or GPU-heavy sessions is workload dependent.
- The stereo loopback test decoded separate 440 Hz and 660 Hz tones from a 44.1 kHz, 192 kbps AAC recording. No live FL Studio project was used.
- An oversized 208,839,585-byte 1080p60 clip exported to 24,949,810 bytes under a 30 MB cap. A small-file limit also triggered duration guidance. The split test produced three separate audio/video files under 2 MB each.
- Limits are local presets. Files that already fit are used unchanged. Editing and recompression can change detail, frame rate, dimensions and audio. Time boundaries are approximate to the available frames.
- Both replay modes buffer in memory while active. Saving writes to Temporary. Quit or stop normally before shutting down Windows. A process crash or power loss can leave an unfinished .partial file.

## Third-party notices

The bundled ASIO headers are used under their GPLv3 option. The original notices are included in the source and the portable ZIP.

- The three Steinberg ASIO interface headers in asio are from [the ASIO SDK mirror](https://github.com/audiosdk/asio). The SDK notice and licensing options are in asio/LICENSE.txt. ASIO is a trademark of Steinberg Media Technologies GmbH.
- nvEncodeAPI.h is the NVIDIA interface header from [nv-codec-headers n13.0.19.0](https://github.com/FFmpeg/nv-codec-headers/blob/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h). Its copyright and permission notice is at the top of that file. The NVIDIA driver and its binaries are not included.
- Technical references include [Microsoft Desktop Duplication](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/desktop-dup-api), [WASAPI loopback](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording), [NVIDIA’s NVENC programming guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html) and [Windows media transcoding](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/transcode-media-files).
