# mobile

how the phone version is built, for whoever starts the android port. the iphone app builds and runs; android has the build switches and the shared code but no system code yet. paths below are relative to `Telegram/`, except `cmake/nice_target_sources.cmake`, `cmake/options_android.cmake` and `cmake/external`, which are in the root.

## branches

this is tdesktop with tele's patches and the phone version on top:

| branch | what is in it |
|---|---|
| `mobile` | the phone version. work here |
| `tele-base` | a tdesktop release with [tele](https://github.com/gettele/desktop)'s patches. comes from a script, so don't put features here |

`git diff tele-base mobile` shows everything the phone version changes.

the libraries we change (`lib_ui`, `lib_base`, `cmake` and so on) all live in [tele-mobile-libs](https://github.com/kzorin52/tele-mobile-libs), as `<library>/mobile`. those that tele changes too also have `<library>/tele-base`. they are normal submodules here:

```
git clone --recurse-submodules https://github.com/kzorin52/tele-mobile.git
```

### changing a library

commit inside the submodule and push it before the main repository, or others can't fetch it:

```
cd Telegram/lib_ui
git switch -C mobile
git commit -am "fix: ..."
git push origin HEAD:refs/heads/lib_ui/mobile
cd ../..
git commit -m "fix: ..." Telegram/lib_ui
```

for a library that isn't in `tele-mobile-libs` yet, push its current commit there as `<library>/mobile` and change its url in `.gitmodules`.

### updating tdesktop and tele

every monday github tries to merge the newest tdesktop release and opens an issue with the files that would conflict. to update:

```
git config rerere.enabled true
Telegram/build/mobile/update.py status
Telegram/build/mobile/update.py base
Telegram/build/mobile/update.py merge
```

- `base` applies tele's patches to the release tele is made for and puts the result into `tele-base`, here and in the libraries.
- `merge` brings that into `mobile`, libraries first. if a library has conflicts, resolve and commit them there, then run `merge` again.
- build and test before you commit the merge. new versions also break things that merge without a conflict.
- push the changed library branches first, from `out/update/libs.git` (`tele-base`) and from the submodules (`mobile`), then `tele-base` and `mobile` here.

if tele hasn't moved to the release yet, merge the tag into `tele-base` by hand, and the new library versions into `<library>/tele-base`. 7.5.4 was done like that. once tele catches up, `base` replaces the content of the branch with tele's own version.

### github checks

`mobile build` compiles linux and the iphone simulator on every push. it only checks that the code compiles: the builds have no telegram credentials and aren't published. `mobile update` is the monday check. tdesktop's own workflows are turned off in the repository settings. a tdesktop update can add new ones; turn them off with `gh workflow disable <file>`.

## how the code is split

| where | what goes there |
|---|---|
| `SourceFiles/platform/platform_*.h` | what the app asks of the system. no system types in here |
| `SourceFiles/platform/mobile` | logic shared by both phones: lifecycle, notifications, push registration, audio session rules, main window |
| `SourceFiles/platform/ios` | only calls into ios. android gets `platform/android` next to it, with the same file names ending in `_android` |
| `SourceFiles/tele/mobile` | the phone interface: gestures, page animations, touch menus, phone texts and settings. compiled on desktop too |
| `lib_*/…/platform/{mobile,ios,android}` | the same split inside the libraries |

`cmake/nice_target_sources.cmake` picks files by name: `ios/` or `_ios.` only builds for ios, `android/` or `_android.` only for android, `mobile/` or `_mobile.` for both. `tele/mobile` is the exception and builds everywhere.

which condition to use:

| condition | when |
|---|---|
| `Ui::PhoneMode()`, `Tele::Mobile::Enabled()` | layout and touch. always on for phones, and on desktop with `-telemobile` |
| `Platform::IsMobile()` | behaviour that differs because it's a phone: no tray, no updater, smaller limits |
| `DESKTOP_APP_MOBILE` | the same, where code must not be compiled at all, and in cmake |
| `Q_OS_IOS`, `Platform::IsIOS()` | only for something apple does. ask first whether android needs it too |
| `Q_OS_DARWIN` | code shared by mac and iphone, like metal and videotoolbox |

on android qt also defines `Q_OS_LINUX`, so check mobile before linux. in cmake, `LINUX` is off on android.

to work on the interface without a phone, start a linux build with `-telemobile`.

## how lists and pages are drawn

on a phone the chat, the chat list and sliding pages are drawn as gpu layers, so a scroll step moves textures instead of repainting the screen. a frame has 8.3 ms at 120 hz.

| part | where |
|---|---|
| textures inside the window's own render pass | qt patch `0007` and `lib_ui/ui/rhi/rhi_layer` |
| a list in a ring texture; only new strips and changed parts are painted | `lib_ui/ui/widgets/scroll_layer` |
| which lists use it, and their floating dates and avatars | `tele/mobile/list_layers` |
| page slides, back swipe, side menu | `tele/mobile/page_motion` |

- **repainting:** a layer keeps its pixels until something calls `update()` or `repaintItem()` for them. new code that changes how a row or a message looks has to do that, or the old picture stays.
- **positions:** widgets stay on whole points. the touch engine passes the rest of the position to `ElasticScroll::showRemainder`, and the layer moves the picture by single pixels. lists without a layer move in whole points.
- **animations:** scrolling started by the app (`Tgw::ScrollFlight::carryRest`), new messages sliding in and swipes to reply also stop on whole pixels, not whole points. page slides are not rounded at all: the gpu blends between pixels, like ios does.
- **strips:** one paint can be split into several strips. don't advance an animation or mark an image as complete in the middle of it.
- **without the patch:** lists and pages are painted the usual way: slower, same picture. `kListsOnLayers` in `list_layers.cpp` turns off only the lists.
- **android:** most of patch `0007` is shared qt code, but it was only built for ios. the files in `plugins/platforms/ios` need an android counterpart, and the backing store has to flush through rhi.
- **desktop:** linux builds with stock qt don't use layers, not even with `-telemobile`. check layers in the simulator.

## building for iphone

you need an apple silicon mac with xcode and homebrew's `cmake`, `ninja`, `meson` and `ccache`. sources, libraries and builds all go to `~/tele-ios` on the mac; `TELE_IOS_ROOT` moves everything but the synced tree.

put your own credentials in `~/tele-ios/api.env`, and never commit them:

```
TDESKTOP_API_ID=<your id>
TDESKTOP_API_HASH=<your hash>
```

build in this tree on the mac, or, if you edit on another machine, copy it over first. this deletes anything in `~/tele-ios/tdesktop` that isn't in your tree:

```
TELE_IOS_MAC=<user>@<mac> Telegram/build/ios/sync.sh
```

then on the mac, in `Telegram/build/ios` (the copy is in `~/tele-ios/tdesktop`). the order matters:

```
./prepare_core.sh host iphoneos iphonesimulator
./prepare_media.sh iphoneos iphonesimulator
./prepare_rust.sh iphoneos iphonesimulator
./prepare_qt.sh host iphoneos iphonesimulator
./prepare_webrtc.sh iphoneos iphonesimulator
./build.sh iphoneos
```

the prepare scripts skip what is already done. `build.sh iphoneos` writes an unsigned `~/tele-ios/out/tele.ipa` and the matching `tele.entitlements`; you sign and install it yourself. `build.sh iphonesimulator` builds `~/tele-ios/build/iphonesimulator/tele.app`. add `--configure` after changing credentials or cmake options. `TELE_IOS_BUNDLE_ID` sets the bundle id, `TELE_IOS_HEAVY_JOBS` lowers memory use; both are read when configuring.

### demo mode

demo mode shows made-up chats from a json file and doesn't connect to telegram, so you can test without an account. turn it on once in the simulator build, then build again:

```
source ./env.sh
tele_ios_target iphonesimulator
cmake -DTELE_DEMO=ON ~/tele-ios/build/iphonesimulator
./build.sh iphonesimulator
xcrun simctl install booted ~/tele-ios/build/iphonesimulator/tele.app
xcrun simctl launch booted dev.tele.ios -teledemo <full path to scenario.json>
```

the smallest scenario is `{"self": {"name": "Demo"}, "peers": []}`. `SourceFiles/tele/tele_demo_scenario.cpp` shows every field. leave `TELE_DEMO` off in builds you hand out.

## what android must supply

there is no android script yet. start with the build, then make it link, then go feature by feature.

### build

- qt and the libraries for the target abi, in one folder passed as `DESKTOP_APP_ANDROID_LIBS`. the ios prepare scripts show the revisions and options.
- the five generators built for your own machine: build `build/mobile/host_tools` with cmake and pass its `bin` folder as `DESKTOP_APP_HOST_TOOLS`.
- android branches in `cmake/external` for qt, ffmpeg, openal, iconv and rnnoise. `cmake/options_android.cmake` and the webrtc defines exist.
- android sources in `cmake/lib_tgcalls.cmake`. tgcalls has them in `platform/android`.
- the gradle project, manifest, icons, permissions, packaging and signing. resources are compiled in, so there is no `Telegram.rcc`.

### needed to link

| header | what to write |
|---|---|
| `platform/platform_specific.h` | `GetPermissionStatus`, `RequestPermission`, `OpenSystemSettings`, `OpenSystemSettingsForPermission`, `ClipboardChangeCount`, `LaunchMaps`, `LocalizedCurrencyName`, `CountCores`, `KeyboardLanguages`, and `psAppDataPath` from `specific_mobile.h`. the rest is shared |
| `platform/platform_lifecycle.h` | `PrepareWorkingDir`, `SetScriptsOffShortcut`. the rest is shared |
| `platform/mobile/lifecycle_mobile.h` | everything except `SecretWindowShown`: background task, memory warnings, device lock, screenshots and recording, switcher cover, open system screens |
| `platform/mobile/main_window_mobile.h` | `SetSystemBarsDark`, `SetupStatusBarTap` (may be empty) |
| `platform/mobile/audio_session_mobile.h` | all of `AudioSession::Native` and `AudioCapture::Native`. report back through the `System*` functions and `AudioCapture::Push` |
| `lib_base` | device info, `Start` and `Finish` from `base_platform_info.h`; files, haptics, network, power save, process, media controls and url schemes from `base/platform`; `battery_saving.h` and `system_unlock.h` |
| `lib_ui` | `IsApplicationActive`; `KeyboardHeightValue`, which includes the bottom safe area |
| `lib_spellcheck` | `platform_language.h` and `platform_spellcheck.h` |

### features

every function in these headers needs an android version:

| header | feature |
|---|---|
| `platform_media_picker.h` | photos, files, camera, sharing, saving to the gallery |
| `platform_mobile_notifications.h` | notifications with reply and mark as read, badge |
| `platform_mobile_push.h` | push token and payloads. use `TokenType::Fcm`; registration with telegram is shared |
| `platform_system_calls.h` | the system call screen. `Supported()` can return false at first |
| `platform_system_pip.h` | video outside the app. may return `nullptr` |
| `platform_wallet_keys.h` | wallet keys behind the screen lock, and copying secrets |
| `platform_web_app_device.h` | haptics, motion sensors and biometry for mini apps |
| `platform_app_icon.h`, `platform_qr_code.h`, `platform_local_translation.h`, `platform_current_geo_location.h`, `platform_text_recognition.h` | one small feature each |

- **calls:** `PhoneCameras` and `PhoneScreenCaptureSupported` (`webrtc_platform_phone.h`), `CreateCallAudioDeviceModule` and `SetCallAudioReady` (`webrtc_platform_call_audio.h`), and tgcalls' `CreatePlatformInterface`. use the shared route and camera ids.
- **web view:** a backend for `lib_webview`. it has to implement `setInteractionHandler` for touches and call `Config::activityHandler` for typing and long drags, or a mini app gets auto-locked while in use.
- **links and shared files:** pass incoming links to `OpenStartUrl` in `start_url_mobile.h`. pasted images may need what `pasteboard_ios` does.
- **video:** decoding is software only until android's decoder is added in `ffmpeg_utility.cpp`.

system callbacks have to be moved to the main thread. `EnterFromSystem` in `helpers_mobile.h` then runs them inside tele's event loop; `HandlerQueue` in `handler_queue_mobile.h` keeps events that arrive before tele is ready.

### nothing to write

- passkeys are off on both phones (`webauthn_mobile.cpp`).
- bot widgets report as unavailable on android. keep it that way until they can run in an isolated service: on iphone they share the app's process.
- tray, global shortcuts, updater and crash reports are off.

## known gaps on iphone

- the keyboard doesn't follow your finger when you drag it down. it closes at a threshold.
- tele can't restart itself. settings that need it ask you to close and reopen the app.
- a memory fault in the widget engine crashes the app, and a widget that hits the memory cap stops the others too.
- scripts have smaller limits, pause in the background, and can't run programs or reach files outside their own folder.
- ordinary download links in web views do nothing. a mini app's own download request works.
- an open system screen, like a document, keeps tele unlocked until the phone locks.
- screen sharing in a call shows only tele itself. sharing the whole phone needs a broadcast upload extension, which has to be signed separately.
- one unexplained case: sound stayed silent in both directions after screen sharing stopped in a video call. it didn't happen again in five tries.

## not checked yet

most features were tested in the simulator with demo data. on a real iphone, everyday use, scrolling, animations, calls and sharing tele's own screen in a call work. treat these as unknown:

- **android:** no ndk build was ever made. 256 shared files passed a syntax check with android's defines, using linux qt headers.
- **macos and windows:** not built since the mobile changes. linux builds.
- **real iphone, not confirmed one by one:** bluetooth, the earpiece, the system call screen, lock screen controls, picture in picture, haptics, voiceover, and wallet keys behind face id.
- **real push:** only simulated pushes were tested. the app has to be signed with the push entitlement from `tele.entitlements`.
- **real account:** uploads, group calls and live streams, map tiles, and reconnecting after a long time in the background.
- **on-device translation:** never run; it's off in the simulator.
