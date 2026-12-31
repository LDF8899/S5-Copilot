<div align="center">

# S5 Copilot

[简体中文](README.md)　·　**English**

**Two plugins for the original Panasonic LUMIX S5 · LUMI and SwitchLog**

Hold Q to ask LUMI a question. Tap Q to select a Log curve in the stock quick menu.

[SwitchLog](#switchlog) · [Camera compatibility](#camera-compatibility) · [Try it](#try-it) · [How it works](#how-it-works) · [Contribute](#contribute)

<a href="assets/lumi/concept-01.png"><img src="assets/lumi/concept-01.png" width="37%" alt="LUMI character study with a lens for a face and a red shutter button"></a> <a href="assets/lumi/viewfinder.gif"><img src="assets/lumi/viewfinder.gif" width="60%" alt="Animated viewfinder preview showing LUMI listening, thinking and answering in a speech bubble"></a>

<sub>Character art and a simulated viewfinder preview. The animation uses the plugin’s drawing commands with a mock scene and substitute font. Click either image to enlarge.</sub>

</div>

## SwitchLog

Choose the curves you want in the plugin settings. In live view, tap Q, select Photo Style and turn the dial to the right of Panasonic V-Log. Only LogC3 appears by default. You can enable all seven at once.

[![Simulated Q menu scrolling through seven Log curves with the selection in amber](AIDIAG/Voice/dist/SwitchLog-4.1.0/q-scroll.gif)](AIDIAG/Voice/dist/SwitchLog-4.1.0/q-seven.png)

<sub>Simulated menu, in order from left to right. ARRI LogC3 EI 800, ARRI LogC4, RED Log3G10, Sony S-Log3, Canon C-Log3, Nikon N-Log and DJI D-Log. Click for all seven positions.</sub>

| Version | What changes | Files and guides |
| --- | --- | --- |
| Standard | Original seven profiles | [Plugin](AIDIAG/Voice/dist/SwitchLog-4.1.0/MODS/lc3curve.s5p) · [Setup](AIDIAG/Voice/多Log曲线.md) · [Resolve](dev/resolve_guide.html) |
| R1 experiment | Revised video curves. Both ARRI profiles stay unchanged. Sony, Canon, Nikon and DJI drop global input scaling. | [Plugin](AIDIAG/Voice/dist/SwitchLog-R1/MODS/lc3curve.s5p) · [Setup](dev/SwitchLog-R1.md) · [Resolve](AIDIAG/Voice/dist/SwitchLog-R1/Resolve/使用指南.html) |

**Install** on a first-generation DC-S5 running V2.90 with S5 Assistant 4.1.0. Power off and back up `MODS/lc3curve.s5p` and `MODS/LIST.TXT`. Install one version in `MODS`. Keep exactly one `lc3curve.s5p` line in the list and preserve the other entries. Restart and test a short clip.

**Record** after checking the selected curve and XMP Ready. Wait about three seconds after stopping and check for XMP OK. Keep the original clip and its matching sidecar together, for example `PANA0966.MOV` and `PANA0966.XMP`.

**Grade** with the tools matching the recorded version. In DaVinci YRGB, use the matching 1D LUT to recover V-Log, then a CST from Panasonic V-Gamut / V-Log to DaVinci Wide Gamut / Intermediate. The matching DCTL replaces both steps. Treat the source gamut as V-Gamut until in-camera gamut conversion is verified.

<a href="AIDIAG/Voice/dist/SwitchLog-4.1.0/01-compare.png"><img src="AIDIAG/Voice/dist/SwitchLog-4.1.0/01-compare.png" width="41%" alt="Standard G48 profiles compared with published manufacturer functions"></a> <a href="AIDIAG/Voice/dist/SwitchLog-4.1.0/02-stops.png"><img src="AIDIAG/Voice/dist/SwitchLog-4.1.0/02-stops.png" width="56%" alt="10-bit code values allocated per exposure stop for seven profiles and V-Log"></a>

<sub>Click to enlarge. The left chart compares standard G48 profiles with published curves. The right chart shows 10-bit code values per stop. Both are mathematical models. For S-Log3, 18% gray moves from about 399 in the standard version to 420 in R1.</sub>

[Curve handbook (PDF)](AIDIAG/Voice/dist/SwitchLog-4.1.0/SwitchLog曲线手册.pdf) · [R1 comparison](AIDIAG/Voice/dist/SwitchLog-R1/R1研究报告.html) · [Screen targets](dev/switchlog_charts/README.md)

## LUMI · A question between takes

**“I’m shooting at 25 fps. Why does the movement look so choppy?”**

> **LUMI**　Try 1/50 s for more natural motion blur. If you’re at 1/200 s now, that lets in two more stops of light. A two-stop ND filter will keep the same exposure without changing your aperture or ISO.

This is an illustrative exchange translated into English. **The app and camera menus are currently in Chinese, and the assistant is prompted to reply in Chinese.** The quick start below pairs the Chinese button labels with English instructions.

The development build takes a snapshot of camera settings when you release Q. That gives the assistant information such as shutter speed, aperture and ISO without asking you to read them aloud. You decide which changes to make.

## 2026-12-31 update

[Research notes and reproduction steps (Chinese)](AIDIAG/research/2026-12-31.md) cover LUMI 0.7.6, SwitchLog R1 and Resolve. PB03 can pair a voice question with a card 1 RAW thumbnail on recognized detail screens. The physical camera workflow still needs verification. SwitchLog R1 changes video tone curves. In-camera gamut conversion remains experimental.

## Camera compatibility

> [!IMPORTANT]
> This independent, experimental project targets the **first-generation DC-S5** with the MC801 platform, V2.90 firmware family and **S5 Assistant 4.1.0** environment for PB03 and SwitchLog. It requires a compatible plugin host already on the camera. The S5 II and S5 IIX are outside the tested configuration. Do not mix firmware or plugins from incompatible builds.

| | [S5 Voice 0.4 archive](AIDIAG/Voice/dist/) | LUMI 0.7.6 development source |
| --- | --- | --- |
| Voice | Push to talk, text replies and optional playback | Hold Q to talk in live view. A short press should open the stock quick menu on release. |
| Context | Current voice question only | Voice snapshots, opt-in photo reviews and optional idle samples with a 12 × 12 brightness grid |
| Viewfinder | Text panel | LUMI listens, waves and answers in a speech bubble |
| Testing | Deployed on the project test setup. Network routing and playback quality need further field testing. | Landscape orientation was verified on the DC-S5. Android replay and loopback tests passed. The new camera build still needs field testing. |

LUMI shows the last 24 readings in the current session. Local diagnostics are on by default and can be disabled in Settings before connecting. Idle live view sends camera parameters and brightness readings to the phone about every 32 seconds. This does not activate the microphone or call a cloud service. The grid cannot identify subjects or colors.

[Progress and verification](AIDIAG/Voice/开发进度.md) · [Calibration results](AIDIAG/research/噜咪研究成果.md) · [Visual diagnostics](AIDIAG/Voice/视觉诊断V71.md) · [Q button tests](AIDIAG/Voice/噜咪0.7-Q测试.md) (Chinese)

## Try it

1. **Choose a matching pair.** For the archived voice experience, use the [0.4 camera plugin](AIDIAG/Voice/dist/AIMIC.S5P) and [0.4 Android app](AIDIAG/Voice/dist/S5Voice.apk). Check the [SHA-256 record](AIDIAG/Voice/dist/card.json). For LUMI, build both components from the same revision using the [build guide](开发环境.md) and the Android `-Trial` switch. The archived files do not include LUMI.
2. **Pair without an API key.** On a trusted, dedicated camera Wi-Fi network, open **AI 语音** (AI Voice) on the camera and enable connections. For LUMI 0.7.6, tap **设置 → 测试语音回传** (Settings → Test voice return). For the older 0.4 app, select **免密钥测试连接**. Compare the six digits on both screens. If they match, select **配对码一致，允许连接** (Codes match, allow connection) on the camera.
3. **Test the microphone.** Return to live view. Hold **Q** for about 0.45 seconds, wait for **正在聆听** (Listening), then speak for up to 12 seconds. Release to send. The local test confirms receipt without calling DeepSeek.
4. **Enable live answers.** Disconnect the test session. Open **设置 DeepSeek** (DeepSeek settings), enter your own API key, enable **开启语音问答** (Voice Q&A) and save. Keep mobile data available for internet access while connected to camera Wi-Fi. Tap **连接相机** (Connect camera) and pair again.
5. **Read or listen.** Enable **机身朗读回答** (Read answers aloud) for optional camera speaker playback. LVF keeps its original function.

Use the microphone and speaker between takes. Avoid recording video, unloading the plugin or powering off during capture or playback. The phone keeps only the latest recording, so export any take you want to keep before asking another question.

### Privacy and costs

Visual diagnostics run with the receiver off and write to the camera log. In a separate connected session, a selected photo thumbnail can accompany the next question after one-time approval on the phone. Live color capture and album selection still need camera tests.

- The camera and phone communicate over plain TCP. The pairing code is a visual check. Use a trusted network.
- With live Q&A enabled, the phone sends recorded speech to DeepSeek for transcription. The chat request includes the transcript and available camera context. Your API key stays on the phone.
- Local test mode makes no cloud requests. Live queries may incur charges. You can use offline Android speech synthesis or opt into paid cloud narration. See the [bandwidth, power and API cost estimates](AIDIAG/research/copilot_budgets.md).

## How it works

**The camera draws LUMI.** The [AIMIC plugin](AIDIAG/Luminol/plugins/aimic.c) reads camera settings, captures speech and draws the face and bubble using the existing 100 ms HUD refresh. It needs no extra animation timer or GIF decoder. When the reply clears, you get the frame back.

**Android handles the conversation.** The [companion app](AIDIAG/Voice/android/src/Main.java) manages [Wi-Fi routing](AIDIAG/Voice/android/src/CameraWifi.java), [receives audio and camera data](AIDIAG/Voice/android/src/Receiver.java), prepares the [DeepSeek request](AIDIAG/Voice/android/src/DeepSeek.java) and returns text and optional audio to the camera.

### Explore the project

Most technical notes are currently in Chinese. These links take you directly to the relevant code, tests and research.

| Interest | Start here |
| --- | --- |
| Exposure, V-Log and brightness calibration | [Camera telemetry and vision](AIDIAG/research/camera_telemetry_and_vision.md) |
| Focus tracking, depth data and stabilization | [DFD and IMU research](AIDIAG/research/external_reference_lumix-s5-all-in-one.md) |
| Audio capture and playback | [Microphone research](AIDIAG/research/audio_capture_analysis.md) · [Speech processing](AIDIAG/Voice/android/src/SpeechAudio.java) |
| Testing without a camera | [Host simulator](AIDIAG/Luminol/tests/test_aimic_host.c) · [Loopback tests](dev/test-host.sh) |
| Field testing | [0.4 checklist](AIDIAG/Voice/0.4测试.md) · [Field notes](AIDIAG/real/) |
| Plugin foundation | [Luminol build notes](AIDIAG/Luminol/BUILD-350.txt) · [Luminol MIT license](AIDIAG/Luminol/LICENSE) · [Third-party notices](AIDIAG/Luminol/THIRD_PARTY_NOTICES.md) |

## Contribute

**What would you want LUMI to catch between takes?** [Open an issue in English or Chinese](https://github.com/LDF8899/S5-Copilot/issues) with your camera model, firmware version, shooting settings and the moment you wanted a reminder. Tell us when you would prefer silence, too.

You can help without owning an S5 by translating menu labels, improving the English guide or adding anonymized test cases. Please keep private footage, audio, credentials and proprietary firmware out of issues and pull requests.

If you want to follow LUMI’s progress, star **S5 Copilot** on GitHub.
