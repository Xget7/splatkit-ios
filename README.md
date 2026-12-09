# SplatKit iOS

A native 3D Gaussian splatting (3DGS) viewer for iOS 17+ on A14, M1 and newer GPUs, drawn with Metal: a `UIView` that loads a world from a file and walks or flies through it.
The MIT-licensed sources include the shared C++ engine.

[![SwiftPM](https://img.shields.io/github/v/release/Xget7/splatkit-ios?include_prereleases&label=SwiftPM)](https://github.com/Xget7/splatkit-ios/releases)
[![license: MIT](https://img.shields.io/github/license/Xget7/splatkit-ios)](LICENSE)
[![platform: iOS 17+](https://img.shields.io/badge/platform-iOS%2017%2B-lightgrey.svg)](#install)

## Install

Add `https://github.com/Xget7/splatkit-ios` in Xcode Package Dependencies, select product `SplatKit` and choose exact version `0.1.0-beta.3`.
The package downloads the release XCFramework for arm64 devices and arm64/x86_64 simulators.

```swift
import SplatKit

let view = SplatMetalView()
view.delegate = self
view.loadWorld(file: worldURL)   // an .spz or .lodsplat in the app's storage
view.resume()                    // forward pause() and release() from the lifecycle too
```

**[AGENTS.md](AGENTS.md) is the whole integration guide**: the host sample, world preparation, limits and every rule the view expects.
Hand it to your coding agent, or read it yourself.

This repository is generated from [Xget7/splatkit](https://github.com/Xget7/splatkit); issues and pull requests go there.
[Changelog](CHANGELOG.md) | [MIT license](LICENSE)
