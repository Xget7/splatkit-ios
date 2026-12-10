# SplatKit agent guide

SplatKit draws Gaussian splat worlds in a native view: Vulkan on Android, Metal on iOS, and a React Native Fabric view over both.
This file is the integration contract for an agent adding SplatKit to an app.
The last section covers work on SplatKit itself.

| Platform | Dependency | Needs | Typed API |
|---|---|---|---|
| Android | `implementation("io.github.xget7:splatkit-android:0.1.0-beta.5")` | API 29+, Vulkan 1.1, arm64-v8a | `com.splatkit.SplatSurfaceView` |
| iOS | SwiftPM `https://github.com/Xget7/splatkit-ios`, product `SplatKit`, exact `0.1.0-beta.5` | iOS 17+, A14 or M1 and newer | `SplatMetalView`, `SplatViewDelegate` |
| React Native | `npm install @splatkit/react-native@next` | React Native 0.87, New Architecture | `src/contracts.ts`, `src/performance.ts` in the package |

Every release is a prerelease and the API can change before 1.0.
Read the changelog of the version you install: [Android and engine](https://github.com/Xget7/splatkit/blob/main/CHANGELOG.md), [iOS](https://github.com/Xget7/splatkit-ios/blob/main/CHANGELOG.md), [React Native](https://github.com/Xget7/react-native-splatkit/blob/main/CHANGELOG.md).

## Rules on every platform

1. A world is a local file: an `.spz` (versions 1 to 4), a `.lodsplat`, or a tileset folder loaded through its `tileset.json`.
   Pass an absolute, readable path inside the app's storage.
   A URL, a bundled asset id, a content URI or a `.ply` fails the load, so download or copy the file first.
2. Worlds are prepared on a computer, see [Preparing a world](#preparing-a-world).
   Pick the format by size: `.spz` up to a few million splats, `.lodsplat` for several million, a tileset for a scene larger than phone memory.
   A 12M splat SPZ needs about 4.6 GB to load on an iPhone 17 Pro; the same scene as a `.lodsplat` at SH degree 1 loads in about 4 seconds and peaks near 2.7 GB.
3. A world that will not fit in memory fails to load before it is decoded, with a message that says what it needs and what is free; prepare large worlds as `.lodsplat` or tiles.
   A hierarchy built for a budget of 0 that does not fit loads the world flat instead.
   Android measures against the system's available memory, which leaves out what ending background apps would free, so it can refuse a world that would have loaded by pushing them out.
4. Loading is asynchronous and reports twice: uploaded (`worldReady`), then the first finished GPU frame (`worldFrameReady`).
   Hide the loading UI and start camera motion on the second.
   Keep the view attached and resumed while it loads.
   On the native views a failed load keeps the previous world on screen.
   The React Native view releases the old world before it loads the next, so a failed reload leaves it empty.
5. Set load options before the load they apply to: maximum SH degree, splat budget, residency budget and source frame.
   Changing one later needs a reload.
6. Coordinate frames are three letters from `r l u d b f` naming where +X, +Y and +Z point.
   An SPZ loads in the frame its tag declares, else `rub`.
   An untagged file in another frame needs the source frame set before the load: World Labs Marble exports are `rdf`.
   A `.lodsplat` is already converted and ignores the setting.
   The source frame applies to the world, its tiles and the collider alike, so all of them must be written in the same frame.
7. The SDK draws no controls.
   A one-finger drag looks around; every other control is the host's.
   Walking needs a collider GLB: with one the camera walks on floors and is blocked by walls, without one it flies.
   Drive it with `setWalkVelocity(forward, right)` in meters per second, where forward is the camera's view direction.
8. Units are meters and radians.
   The default lens is 65 degrees vertical with a near plane at 0.05 and no far plane; a host depth range stops drawing at its far plane, at most 100,000 times the near plane.
   The default 16-bit sort keys tie every depth past 65,536 times the near plane, so a world deeper than that needs a sort depth of 32.
9. The splat budget tops out at 4,000,000, SH degree runs 0 to 3 and render scale 0.1 to 2.
   `maxFramesPerSecond` at 60 halves the GPU work on a 120 Hz panel.
   A nearer far plane trims sort and draw work in a scene that reaches far: splats whose centre lies past it are neither sorted nor drawn, and vanish, so set it where that is hidden.
   Level of detail selection ignores the far plane, so splats past it still count against the splat budget; the saving has not been measured.
   Set it with `setLens(LensSettings(depthRange = DepthRange(near, far)))` on Android, `setLens(LensSettings(depthRange: DepthRange(nearPlane: near, farPlane: far)))` on iOS, or `nearPlane` and `farPlane` together on the React Native world request; a `near` of 0.05 keeps the default.
10. A terminal GPU failure stops rendering; recreate the view to recover.
    A device that cannot sort on the GPU fails every load with `renderer lacks GPU sort support`.
11. Judge performance on a physical device.
    The iOS simulator and an arm64 Android emulator render for functional checks only.
    Tested hardware is an iPhone 17 Pro and a Xiaomi Mi 9 (Adreno 640); Mali is untested.

## Preparing a world

```sh
git clone https://github.com/Xget7/splatkit && cd splatkit
scripts/prepare-world.sh scene.ply out/ --collider
```

It needs CMake 3.22 or newer and a C++17 compiler, builds its tools on the first run and prints which file is the world and which the collider.
The input is any Gaussian splat PLY or an SPZ.

| Flag | Writes | Use it for |
|---|---|---|
| none | `out/scene.spz` | Every scene; this is the world. |
| `--collider` | `out/scene.collider.glb` | Walking through a space. |
| `--lod` | `out/scene.lodsplat`, which becomes the world | Several million splats: the detail tree is built here instead of on the phone. |
| `--tiles` | `out/scene.tiles/` with `tileset.json` | Scenes larger than phone memory; only the tiles near the camera stay loaded. |
| `--sh N` | | Keeping SH up to degree N; each degree dropped shrinks files and GPU memory. |
| `--source-frame F` | | An input written in frame F; the output is `rub` and loads with no frame set. |

A `.lodsplat` is uncompressed and many times the size of its SPZ: 1.25 GB against 214 MB for a 12M splat scene.
World Labs Marble exports need no preparing: load the SPZ with source frame `rdf` and use the collider GLB that comes with it.

Copy a world into an installed app for a test:

```sh
adb push world.spz /sdcard/Android/data/<application.id>/files/world.spz
xcrun devicectl device copy to --device <device-id> --domain-type appDataContainer \
  --domain-identifier <bundle.id> --source world.spz --destination Documents/world.spz
```

## Android

The app needs `minSdk` 29 and ships arm64-v8a only.
Listener callbacks arrive on the main thread.

```kotlin
import android.app.Activity
import android.os.Bundle
import com.splatkit.SplatSurfaceView
import java.io.File

class WorldActivity : Activity() {
    private lateinit var splats: SplatSurfaceView

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        splats = SplatSurfaceView(this)
        setContentView(splats)
        splats.listener = object : SplatSurfaceView.Listener {
            override fun onWorldFrameReady(splatCount: Int) { /* hide the loading UI */ }
            override fun onWorldFailed(message: String) { /* show the error */ }
            override fun onGpuFailed(message: String) { /* recreate the view */ }
            override fun onColliderReady() { /* show the walk control */ }
        }
        splats.loadWorld(File(filesDir, "world.spz"))
        splats.loadCollider(File(filesDir, "collider.glb"))
    }

    override fun onResume() { super.onResume(); splats.resume() }
    override fun onPause() { splats.pause(); super.onPause() }
    override fun onDestroy() { splats.release(); super.onDestroy() }
}
```

- Forward `resume()`, `pause()` and `release()` from the host lifecycle; Compose hosts the view through `AndroidView` with the same calls.
- `isAvailable` is false when the device lacks the Vulkan features; check it before loading.
- Load: `loadWorld(file)`, `loadWorld(file, maxShDegree, splatBudget, residencyBudget)`, `loadTiledWorld(tilesetJson)`, `loadCollider(file)`; prefer files to byte arrays.
- Load options read at load time: `maxShDegree`, `splatBudget` (0 for the world's splat count up to the renderer limit, flat without GPU level of detail), `residencyBudget`, `sourceFrame` (`CoordinateFrame.RDF`, `CoordinateFrame.parse("rfu")`).
- Quality: `applyQuality(RenderQuality.LOW | MEDIUM | HIGH | ULTRA)`, then `renderScale`, `shDegree`, `maxFramesPerSecond`, `linearBlending` to override.
- Render policy: `applyRenderPolicy(RenderPolicy(lodErrorPixels = 1f, sortDepth = SortDepth.BITS_32))` sets the level-of-detail error, sort depth, sub-pixel threshold and culling; `deviceCapabilities` says which fields the device applies.
- Walking: `setWalkVelocity(forward, right)`, `walk(forward, right)` for one step, `look(deltaYaw, deltaPitch)`, `setCharacter(CharacterSettings)`, `setMotionEnabled(true)` for the gyroscope, `touchLookEnabled`, `lookSensitivity`.
- Camera: `cameraPose`, `lookAt(from, target, up)`, `setAnchor`, `orbit`, `dolly`, `focus(x, y)` against the collider, `animateOrbit`, `applyCameraRequest(CameraRequest)` with `cameraState`, `setLens(LensSettings)`.
- Observation: `readStats()` for FPS, frame, GPU and sort milliseconds and loaded and drawn counts; `cameraPoseListener` with `cameraPoseIntervalMillis`; `gpuDescription`; logs under the tag `SplatKit`.
- A timing of zero means it was not measured.
- `com.splatkit.ui.JoystickView` and `SplatHudView` are optional ready-made controls.
- Skip `0.1.0-alpha05`, which corrupts sorting on Adreno.

## iOS

`SplatMetalView` is a `UIView`; delegate calls arrive on the main thread.

```swift
import SplatKit
import UIKit

final class WorldViewController: UIViewController, SplatViewDelegate {
    private let splats = SplatMetalView()

    override func viewDidLoad() {
        super.viewDidLoad()
        splats.frame = view.bounds
        splats.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(splats)
        splats.delegate = self
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        splats.loadWorld(file: documents.appendingPathComponent("world.spz"))
        splats.loadCollider(file: documents.appendingPathComponent("collider.glb"))
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        splats.resume()
    }

    override func viewDidDisappear(_ animated: Bool) {
        splats.pause()
        super.viewDidDisappear(animated)
    }

    func splatView(_ view: SplatMetalView, worldFrameReady splatCount: Int) { /* hide the loading UI */ }
    func splatView(_ view: SplatMetalView, worldFailed message: String) { /* show the error */ }
    func splatView(_ view: SplatMetalView, gpuFailed message: String) { /* recreate the view */ }
    func splatViewColliderReady(_ view: SplatMetalView) { /* show the walk control */ }
}
```

- Forward `resume()` and `pause()` from the host lifecycle and call `release()` when the screen is torn down.
- `isAvailable` is false on a device below Apple GPU family 7.
- `renderPolicy` (an `SKRenderPolicy`) sets `lodErrorPixels`, `sortDepth` (16 or 32), the sub-pixel threshold and culling; `deviceCapabilities` says which fields the device applies.
- The members mirror Android with Swift labels: `loadTiledWorld(tileset:)`, `setWalkVelocity(forward:right:)`, `look(deltaYaw:deltaPitch:)`, `setCharacter(_:)`, `setLens(_:)`, `cameraPose`, `lookAt(from:target:up:)`, `setAnchor`, `orbit`, `dolly`, `focus(x:y:)`, `animateOrbit`, `renderScale`, `shDegree`, `maxShDegree`, `splatBudget`, `residencyBudget`, `sourceFrame` (`.rdf`, `CoordinateFrame("rfu")`), `maxFramesPerSecond`, `readStats()`.
- iOS only: `spatialUpscaling` (MetalFX below render scale 1, on by default) and `captureFrame(to:completion:)` for a PNG of the next frame.
- An iPhone draws above 60 Hz only when the app's Info.plist sets `CADisableMinimumFrameDurationOnPhone` to true.
- The simulator renders on the Mac's GPU without MetalFX or present timing.

## React Native

The view is Fabric only: the New Architecture must be on, and there is no legacy bridge fallback.
The peer range is React Native `>=0.87.0 <0.89.0` (0.87.1 is the validated version) with React `^19.2.3`.

Changes a fresh 0.87 template needs:

- `android/build.gradle`: `minSdkVersion = 29`.
- `android/gradle.properties`: `reactNativeArchitectures=arm64-v8a`.
- `ios/Podfile`: `platform :ios, '17.0'`, the same deployment target in Xcode, then `pod install`.
- iOS: a scene delegate, because iOS 26 ends apps that skip the UIScene lifecycle; the [example app](https://github.com/Xget7/splatkit/tree/main/apps/react-native) has one.
- A native way to hand JavaScript the absolute directory that holds the world files, such as an initial prop.

```tsx
import {useMemo, useRef, useState} from 'react';
import {StyleSheet} from 'react-native';
import {
  ColliderPhase,
  QualityPreset,
  SplatKitBuilder,
  SplatKitCommands,
  SplatKitView,
  WorldPhase,
  conservativeCapabilities,
  nativeCapabilitiesFromEvent,
  toNativePolicyProp,
  toNativeViewProps,
} from '@splatkit/react-native';

export function Scene({worldPath, colliderPath}: {worldPath: string; colliderPath: string}) {
  const view = useRef<React.ComponentRef<typeof SplatKitView>>(null);
  // Each capabilities report gives a new configuration, and each configuration a new policy revision.
  const [capabilities, setCapabilities] = useState({value: conservativeCapabilities, revision: 1});
  const [walkable, setWalkable] = useState(false);

  const configuration = useMemo(
    () =>
      new SplatKitBuilder()
        .withWorld({requestId: 'lobby', filePath: worldPath, maxShDegree: 3})
        .withPreset(QualityPreset.balanced)
        .build(capabilities.value),
    [worldPath, capabilities],
  );

  // A host control calls this at touch rate; it skips React's render cycle.
  const walk = (forward: number, right: number) => {
    if (walkable && view.current) SplatKitCommands.setWalkVelocity(view.current, forward, right);
  };

  return (
    <SplatKitView
      ref={view}
      style={StyleSheet.absoluteFill}
      {...toNativeViewProps(configuration)}
      collider={{requestId: 'floor', filePath: colliderPath}}
      character={{eyeHeight: 1.5, bodyRadius: 0.35, stepHeight: 0.35}}
      policy={toNativePolicyProp(configuration, capabilities.revision)}
      onCapabilities={event => {
        const value = nativeCapabilitiesFromEvent(event.nativeEvent);
        setCapabilities(previous => ({value, revision: previous.revision + 1}));
      }}
      onWorldEvent={({nativeEvent}) => {
        if (nativeEvent.phase === WorldPhase.failed) console.warn(nativeEvent.errorCode, nativeEvent.message);
      }}
      onColliderEvent={({nativeEvent}) => setWalkable(nativeEvent.phase === ColliderPhase.ready)}
    />
  );
}
```

- Build `world` with `SplatKitBuilder`; the native request needs fields the builder fills.
- Build the first request against `conservativeCapabilities` and rebuild when `onCapabilities` arrives, which needs a loaded engine.
  Android fails a request outside the conservative limits with `INVALID_REQUEST`, and then no capabilities follow; iOS hands it to the engine.
- `toNativeViewProps` carries `world`, `paused`, `renderScale` and `shDegree`.
  The rest of a preset (level-of-detail error, sort depth, culling) reaches native only through the `policy` prop.
- `world` is a transaction: give every reload a new `requestId`.
  iOS reloads only when the id changes; Android also reloads on any other edit to `world`, and `collider` follows the same rule.
  Load-time fields (`maxShDegree`, `lodCapacitySplats`, `residencyCapacitySplats`, `sourceFrame`) need a new `requestId`; `classifyPolicyChange(previous, next)` says which case a change is.
- A tileset loads with `kind: WorldKind.tileset` and `filePath` naming its `tileset.json`.
- `policy` (`toNativePolicyProp(configuration, revision)`) and `camera` (`toNativeCameraProp(request)`) carry a `revision`; every change takes a new positive one.
- Native validates every request again and reports what it applied: read effective values from `onPolicyEvent` and `onCameraEvent`.
  Both backends fix the alpha cutoff at 2/255 whatever the preset asks.
- A loaded collider stays until the world reloads; to return to flying, drop the `collider` prop and load the world under a new `requestId`.
- Presets: `QualityPreset.highEnd`, `high`, `balanced`, `performance`; `withPerformance({...})` overrides single fields.
- Other view props: `paused`, `renderScale`, `shDegree`, `maxFramesPerSecond`, `linearBlending`, `cullMarginDegrees` (0 to 80), `motionEnabled`, `touchLookEnabled`, `lookSensitivity`, `cameraPoseInterval`.
- Commands take the view ref first and return nothing: `setWalkVelocity`, `look`, `setCameraPose`, `lookAt`, `setAnchor`, `orbit`, `dolly`, `focus`, `animateOrbit`.
- Events: `onWorldEvent` (`WorldPhase.uploaded`, `frameReady`, `failed`), `onColliderEvent`, `onStats` (twice a second, each timing beside a `*TimingAvailable` flag), `onCameraEvent`, `onCameraPose`, `onFocusResult`, `onPolicyEvent`, `onCapabilities`.
- Phases, modes and frames are exported constants (`WorldPhase.frameReady`, `CoordinateFrame.rdf`); compare against them instead of strings.
  `errorCode` is a plain string with the values below.
- Reanimated is optional and the host's: `dispatchCommand` on an animated ref moves the camera from the UI thread.

| `errorCode` | Event | Meaning |
|---|---|---|
| `INVALID_REQUEST` | world, collider | The request failed validation before any load. |
| `WORLD_LOAD_FAILED` | world | The file could not be decoded or loaded, or on iOS needs more memory than is free. |
| `GPU_FAILED` | world | A terminal GPU failure stopped rendering. |
| `GPU_UNAVAILABLE` | world | The GPU backend could not start. |
| `COLLIDER_LOAD_FAILED` | collider | The collider GLB could not be loaded. |
| `INVALID_CAMERA` | camera | The camera request failed validation; the camera is unchanged. |
| `INVALID_POLICY` | policy | The policy failed validation. |
| `POLICY_PREPARATION_FAILED` | policy | Native could not prepare a valid policy; the previous one stays. |

The package ships its TypeScript in `node_modules/@splatkit/react-native/src`: `specs/SplatViewNativeComponent.ts` holds every prop, event and command, `contracts.ts` and `performance.ts` the request types and limits.

## C++ hosts

Part labels with highlighting and picking, orbit limits, bounds framing, reveal sweeps, SHA-256 load verification, drawn-frame queries, the background colour and the Metal scene backdrop live on the C++ `SplatEngine` only.
The platform views and React Native do not expose them yet.
A native host builds from source: link `splatkit_vulkan` from `packages/splatkit-android/src/main/cpp` and include `splatkit/vulkan/VulkanRenderer.h`, or link `splatkit_ios` from `packages/splatkit-ios` and include `SplatKit/metal/MetalRenderer.h`, then hand the renderer to a `SplatEngine`.
`packages/splatkit-engine/include/splatkit/engine/SplatEngine.h` states each call's thread contract.

## Checking an integration

- The world reports uploaded and then frame-ready, and stats show a drawn splat count above zero.
- A blank view with no event means no world was set, or on React Native that the New Architecture is off.
- A failed load carries the reason in its message; check that the file exists at that absolute path inside the sandbox.
- Soft detail in the distance is the level-of-detail error threshold: lower `lodErrorPixels` in the render policy and watch the GPU time.
- Android logs under `adb logcat -s SplatKit`.

## Working on SplatKit itself

This applies in a checkout of [Xget7/splatkit](https://github.com/Xget7/splatkit).
The splatkit-ios and react-native-splatkit repositories are generated from it by `mirror.yml`, so changes and issues go to Xget7/splatkit.

Layout:

- `packages/splat-core`: formats, level of detail, tiles, navigation and the world loader, with no graphics dependency.
- `packages/splatkit-engine`: `SplatEngine`, the camera, the GPU record layout and the `SplatRenderer` interface.
- `packages/splatkit-android`: the Vulkan renderer, JNI and the Kotlin view.
- `packages/splatkit-ios`: the Metal renderer, the Objective-C boundary and the Swift view.
- `packages/react-native-splatkit`: the Fabric package, published to npm from its mirror.
- `apps/`: the `android-dev` and `ios-dev` apps and the `react-native` example; `scripts/`: world preparation, packaging, benchmarks and their tests.

Checks:

```sh
scripts/install-hooks.sh                         # once: lint staged files on commit, changed languages on push
python3 scripts/sdk_harness.py check engine      # also: android, metal
python3 -m unittest discover -s scripts/tests
scripts/lint-cpp.sh                              # clang-format and clang-tidy, as CI runs them
scripts/lint-kotlin.sh                           # ktlint, detekt and Android Lint
scripts/lint-swift.sh                            # SwiftLint, warnings failing
(cd packages/react-native-splatkit && npm ci && npm run check)
scripts/lint-ts.sh                               # tsc, ESLint and Prettier; npm ci in both packages first
```

Rules:

- GPU optimizations: complete the prior-results review in `docs/gpu-refs/README.md` before proposing, implementing or delegating an experiment.
- Use the 12M reference world in `docs/VALIDATION.md` for renderer acceptance, performance and battery benchmarks; small worlds do not establish representative results.
- Metal and Vulkan benchmarks share the protocol in `docs/GPU_PROFILING.md`; app-published timings do not establish GPU pass or frame analysis.
- Changes that may move FPS, frame or GPU milliseconds or memory bandwidth follow the PR benchmark evidence section of `docs/VALIDATION.md`.
  Put before and after tables in the PR's Evidence with units, absolute and percentage changes and repeat ranges; embed no benchmark images.
- Accept an FPS optimization only with a demonstrated end-to-end benefit and no unresolved critical-stage regression; validate thermal and workload comparability before attributing a change.
- Report skipped checks, approximation limits and emulator or physical-device provenance explicitly.
- Integration facts go in this file and decisions in the pull request text and in comments beside the code; add no other documents.
- Markdown uses plain hyphens and one sentence per line.
- A version bump merged to `main` is a release; `docs/RELEASING.md` has the order.

Build storage: reuse ignored build directories in this checkout across sessions and reference large fixtures by path.
Reserve session scratchpads for small disposable probes.
React Native iOS: use the scripts in `apps/react-native/package.json` and serialize builds sharing Derived Data.
Separate build directories are for concurrent builds or required clean-build verification.

### The React Native example

`apps/react-native` is a template React Native 0.87.1 app that links `packages/react-native-splatkit` and builds the Android SDK from source.
It needs Node `^22.13.0`, `^24.3.0` or `>=26.0.0`, the Android SDK with NDK, Xcode 26 and CocoaPods.
Worlds are not committed; `src/World.ts` names the files it loads.

```sh
scripts/prepare-world.sh scene.ply out/ --sh 1 --lod --collider
cd apps/react-native && npm ci

npm run android                                  # arm64 device with Vulkan 1.1
files=/sdcard/Android/data/com.splatkit.example/files
adb push ../../out/scene.lodsplat $files/world.lodsplat
adb push ../../out/scene.collider.glb $files/collider.glb

(cd ios && pod install) && npm run ios -- --device   # set the signing team in Xcode first
copy() { xcrun devicectl device copy to --device <device-id> --domain-type appDataContainer \
  --domain-identifier com.splatkit.example --source "$1" --destination "Documents/$2"; }
copy ../../out/scene.lodsplat world.lodsplat
copy ../../out/scene.collider.glb collider.glb
```

Restart the app after replacing a world file.
`metro.config.js` pins `react` and `react-native` to the app, because a linked package resolves its own copies and the second view config registry fails with `View config getter callback for component 'SplatKitView' must be a function`; an app that installs from npm needs none of it.

### Agent skills

- Issue tracker: GitHub issues on Xget7/splatkit through `gh`, see `docs/agents/issue-tracker.md`.
- Triage labels: the five default roles, each label named after its role, see `docs/agents/triage-labels.md`.
- Domain language: the names in the code are the vocabulary, see `docs/agents/domain.md`.
- Pull requests: every body follows `.github/PULL_REQUEST_TEMPLATE.md` with Summary, Evidence and Merge Danger.
  Never add generated-by footers, AI or tool signatures, badges or promotional attribution to PR descriptions or commit messages.
  Split dependent work into a GitHub stack of one PR per concern with `gh stack`.
