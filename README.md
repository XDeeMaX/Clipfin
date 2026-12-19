# Clipfin

A native Windows screen recorder that lives in the system tray. Pick a monitor, record at 60 or 120 FPS, then drag the finished MP4 straight into another app.

**[Download Clipfin for Windows x64](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin.exe)** · [Portable ZIP with guide and licenses](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin-Windows-x64.zip) · [Releases and checksums](https://github.com/XDeeMaX/Clipfin/releases/latest)

Requires Windows 11 x64 and an NVIDIA GPU with H.264 NVENC support and a compatible driver. The download is unsigned. No installer, FFmpeg, Python, or account is required.

| Choose a display | Set a size limit | Trim or split |
|:---:|:---:|:---:|
| <img src="docs/home.png" alt="Monitor picker, recording settings and recent clips" width="288"> | <img src="docs/share.png" alt="Export destination and custom megabyte limit" width="288"> | <img src="docs/cut.png" alt="Frame preview and trim handles" width="288"> |

## Start recording

1. Run **Clipfin.exe**. Click the coral dot in the notification area to reopen the panel. If Windows hides it, open the tray overflow beside the clock.
2. Choose a display, resolution and frame rate. Native uses the current desktop dimensions, including portrait orientation. Other aspect ratios add borders to preserve the full picture.
3. Select an audio source and use **Test** to check the stereo meters. Choose **Permanent** or **Temporary**, then click **Start recording**.
4. Stop with the shortcut or the timer on the recorded display. Drag a recent clip, select **Copy** and paste it, or open **Share** to edit it.

| Shortcut | Action |
|---|---|
| **Ctrl + Alt + R** | Start or stop recording |
| **Ctrl + Alt + F9** | Show or hide the panel |
| **Esc** | Close the panel or return to the previous screen |

The record button shows a fallback shortcut if the first choice is taken. Startup with Windows is optional in the **…** menu.

## Working with clips

- **Keep or rotate.** Permanent recordings go to `Videos\Clipfin` by default. Temporary mode keeps the newest 10 temporary recordings in `%LOCALAPPDATA%\Clipfin\Temporary`. Saving the 11th deletes the oldest temporary recording and its temporary exports. Use **Keep** on any file you want to retain. Copying a file reference to the clipboard does not protect it from cleanup.
- **Fit an upload limit.** Pick a preset for ChatGPT, YouTube, Facebook, Gmail or email, or enter a custom limit in decimal MB. Presets are editable estimates. A file that fits is copied unchanged. Otherwise Clipfin makes a separate copy and checks its size. Compression can reduce detail, resolution or frame rate.
- **Trim or split.** Set the size limit, then select **Trim / split**. Drag the handles to preview a range or use the 0.1-second controls. Splitting uses the entire original and saves numbered MP4s under the chosen cap.
- **Record music.** Choose system playback, a Windows recording input, or the dedicated Scarlett 2i2 4th Gen stereo loopback option at 44.1 or 48 kHz. When using a DAW, play a few seconds and verify the meters before taking a full recording. Audio is encoded as stereo AAC at 192 kbps.
- **Stay local.** Clipfin never uploads your files. Attachment support depends on the receiving app. Windows recording inputs can include a microphone, and system audio can include other apps and notifications.

For a walkthrough, [download the illustrated offline guide](https://github.com/XDeeMaX/Clipfin/releases/latest/download/Clipfin-Quick-Guide.html).

## License

Clipfin is open source under the [GNU General Public License version 3 only](COPYING.txt) (`GPL-3.0-only`). Third-party notices appear below and in the corresponding headers. The project is provided without warranty.

## Build

Use Visual Studio 2022 with the C++ desktop toolset, Windows SDK, C++/WinRT and fxc. Run **build.cmd** from the extracted folder. The release is **build\Clipfin.exe**. Start it normally for the panel or with **--tray** to start hidden. A second launch brings up the existing instance. The project uses no package manager or network calls. No FFmpeg or Python installation is required for the app or its build.

- main.cpp, extras.h, files.h and paint.h implement the tray, display selection, clip library, retention, local file transfer and trim UI.
- capture.cpp, sound.h and screen.hlsl implement DXGI desktop duplication, Direct3D 11 rotation and SDR conversion, NVENC H.264 encoding, stereo audio and MP4 output.
- compact.cpp uses Windows Media Transcoder for bounded exports and Windows Media Editing for frame previews.
- icons.cpp generates both icons. The generated versions are included.
- Build flags in build.cmd isolate QA helpers from the release binary.

## Calibration tools

Use **build.cmd test** to build the console harness. Run build\test.exe without arguments to enumerate attached monitors. Running the capture test overlays a test pattern briefly and records the selected screen. Run it only when that screen is safe to record. Supply an absolute writable filename stem without an extension. For example, in PowerShell from this directory, use the following commands.

~~~powershell
.\build\test.exe 1 120 "$PWD\master" 6000 1
.\build\test.exe 2 60 "$PWD\portrait" 2200 0
.\build\test.exe export "$PWD\master.mp4" 1
.\build\test.exe parts "$PWD\master.mp4" 2
.\build\test.exe trim "$PWD\master.mp4" 1
.\build\test.exe meter asio 1200
~~~

The final 1 in the first capture enables the Windows audio stream with synthetic audio substituted in the QA writer. The separate stereo hardware test used the production writer with no substitution. The meter checks signal without writing any audio. The preview build expects master.mp4 in a clean scratch folder, creates its own disposable test files in a retention subfolder and checks the display, file drag payload, clipboard payload and cleanup logic. Close the running utility before testing shortcut availability. Run **build.cmd preview**, then launch build\preview.exe with that scratch directory as the working directory. It writes preview.log and example UI screenshots. Never run preview in a folder holding other recordings.

## Verification and limitations

- The calibration setup used an RTX 3050 with a 2560 × 1440 landscape display and a 1440 × 2560 portrait display at both frame rates. The landscape 120 FPS test decoded 720 consecutive changing frames in 6 seconds. The portrait 120 FPS test decoded 361 consecutive changing frames in about 3 seconds. These were short calibration runs. Performance under long or GPU-heavy sessions is workload dependent.
- The stereo loopback test decoded separate 440 Hz and 660 Hz tones from a 44.1 kHz, 192 kbps AAC recording. No live FL Studio project was used.
- An oversized 208,839,585-byte 1080p60 clip exported to 24,949,810 bytes under a 30 MB cap. A small-file limit also triggered duration guidance. The split test produced three separate audio/video files under 2 MB each.
- Limits are local presets. Files that already fit are used unchanged. Editing and recompression can change detail, frame rate, dimensions and audio. Time boundaries are approximate to the available frames.
- The app has no background recording buffer. Quit or stop normally before shutting down Windows. A process crash or power loss can leave an unfinished .partial file.

## Third-party notices

The bundled ASIO headers are used under their GPLv3 option. The original notices are included in the source and the portable ZIP.

- The three Steinberg ASIO interface headers in asio are from [the ASIO SDK mirror](https://github.com/audiosdk/asio). The SDK notice and licensing options are in asio/LICENSE.txt. ASIO is a trademark of Steinberg Media Technologies GmbH.
- nvEncodeAPI.h is the NVIDIA interface header from [nv-codec-headers n13.0.19.0](https://github.com/FFmpeg/nv-codec-headers/blob/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h). Its copyright and permission notice is at the top of that file. The NVIDIA driver and its binaries are not included.
- Technical references include [Microsoft Desktop Duplication](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/desktop-dup-api), [WASAPI loopback](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording), [NVIDIA’s NVENC programming guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html) and [Windows media transcoding](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/transcode-media-files).
