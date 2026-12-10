import Foundation
import QuartzCore
#if canImport(SplatKitCore)
import SplatKitCore
#endif

/// Owns the native engine and drives it from a dedicated thread, one frame per display
/// link tick and no more than the host's frame rate cap, like the Android render thread.
///
/// The main thread never touches the engine. Everything is posted here; the calls that
/// must complete before the layer goes away block the caller until done. Decoding runs
/// on a loader queue so frames keep flowing; the engine uploads on its next frame.
final class RenderThread {
    // Without a cap the link asks for the most a ProMotion panel shows. The floor is as low as
    // the system may slow the link to save power.
    private static let displayMaximumFramesPerSecond: Float = 120
    private static let floorFramesPerSecond: Float = 30

    /// The display link range for a cap; nil asks for the display's maximum.
    private static func frameRateRange(maxFramesPerSecond: Float?) -> CAFrameRateRange {
        let maximum = maxFramesPerSecond ?? displayMaximumFramesPerSecond
        return CAFrameRateRange(minimum: min(floorFramesPerSecond, maximum),
                                maximum: maximum, preferred: maximum)
    }

    private let thread: Thread
    private let ready = DispatchSemaphore(value: 0)
    private var runLoop: CFRunLoop!
    private var displayLink: CADisplayLink?
    private let loader = DispatchQueue(label: "com.splatkit.loader", qos: .userInitiated)
    // Created on the render thread; read by the any-thread getters (stats, camera pose).
    private(set) var engine: SKSplatEngine?
    private var rendering = false
    private var maxFramesPerSecond: Float?

    /// False when Metal could not be brought up; every call is then a no-op.
    var isAvailable: Bool { engine != nil }

    /// Loading outcomes, delivered on the main thread.
    var onEvent: ((SKSplatEvent, String, UInt32) -> Void)?

    init() {
        let started = DispatchSemaphore(value: 0)
        var engine: SKSplatEngine?
        var loop: CFRunLoop!
        thread = Thread {
            loop = CFRunLoopGetCurrent()
            // Everything that must live on the render thread is created there.
            engine = SKSplatEngine.create()
            started.signal()
            // The loop stays alive on a timer that never fires; work arrives as blocks.
            let keepAlive = Timer(timeInterval: .greatestFiniteMagnitude, repeats: true) { _ in }
            RunLoop.current.add(keepAlive, forMode: .default)
            RunLoop.current.run()
        }
        thread.name = "SplatKitRender"
        thread.qualityOfService = .userInteractive
        thread.start()
        started.wait()
        runLoop = loop
        self.engine = engine
        engine?.eventHandler = { [weak self] event, message, count in
            DispatchQueue.main.async { self?.onEvent?(event, message, count) }
        }
    }

    // Posting.

    /// Runs `block` on the render thread, later.
    func post(_ block: @escaping () -> Void) {
        CFRunLoopPerformBlock(runLoop, CFRunLoopMode.defaultMode.rawValue, block)
        CFRunLoopWakeUp(runLoop)
    }

    /// Runs `block` on the render thread and waits for it.
    func sync(_ block: @escaping () -> Void) {
        if Thread.current == thread {
            block()
            return
        }
        let done = DispatchSemaphore(value: 0)
        post {
            block()
            done.signal()
        }
        done.wait()
    }

    // Layer and lifecycle.

    /// Blocks: the engine draws on the layer as soon as this returns.
    func layerAttached(_ layer: CAMetalLayer, size: CGSize) {
        sync { [self] in
            engine?.setLayer(layer)
            engine?.setDrawableSize(size)
        }
    }

    func layerResized(_ size: CGSize) {
        post { [self] in engine?.setDrawableSize(size) }
    }

    /// Blocks: after this returns the layer may be released.
    func layerDetached() {
        sync { [self] in engine?.setLayer(nil) }
    }

    func resume() {
        post { [self] in
            guard !rendering else { return }
            rendering = true
            let link = CADisplayLink(target: self, selector: #selector(frame(_:)))
            link.preferredFrameRateRange =
                Self.frameRateRange(maxFramesPerSecond: maxFramesPerSecond)
            link.add(to: RunLoop.current, forMode: .default)
            displayLink = link
        }
    }

    func setMaxFramesPerSecond(_ fps: Float?) {
        post { [self] in
            maxFramesPerSecond = fps
            displayLink?.preferredFrameRateRange = Self.frameRateRange(maxFramesPerSecond: fps)
        }
    }

    func pause() {
        post { [self] in
            rendering = false
            displayLink?.invalidate()
            displayLink = nil
        }
    }

    func release() {
        sync { [self] in
            rendering = false
            displayLink?.invalidate()
            displayLink = nil
            engine?.setLayer(nil)
            engine = nil
            CFRunLoopStop(CFRunLoopGetCurrent())
        }
    }

    @objc private func frame(_ link: CADisplayLink) {
        guard rendering else { return }
        engine?.render(Int64(link.timestamp * 1_000_000_000))
    }

    // Loading, on the loader queue.

    func loadWorldFile(_ path: String) {
        loader.async { [self] in engine?.loadWorldFile(path) }
    }

    func loadTiledWorldFile(_ path: String) {
        loader.async { [self] in engine?.loadTiledWorldFile(path) }
    }

    func loadColliderFile(_ path: String) {
        loader.async { [self] in engine?.loadColliderFile(path) }
    }

    // Camera and input.

    func look(_ deltaYaw: Float, _ deltaPitch: Float) {
        post { [self] in engine?.look(withDeltaYaw: deltaYaw, deltaPitch: deltaPitch) }
    }

    func setVelocity(_ forward: Float, _ right: Float) {
        post { [self] in engine?.setVelocityForward(forward, right: right) }
    }

    func walk(_ forward: Float, _ right: Float) {
        post { [self] in engine?.walkForward(forward, right: right) }
    }

    /// Waits: the caller learns whether the settings were walkable.
    func setCharacter(_ settings: SKCharacterSettings) -> Bool {
        var accepted = false
        sync { [self] in accepted = engine?.setCharacter(settings) ?? false }
        return accepted
    }

    /// Waits: the caller learns whether the lens was in range.
    func setLens(_ settings: SKLensSettings) -> Bool {
        var accepted = false
        sync { [self] in accepted = engine?.setLens(settings) ?? false }
        return accepted
    }

    func setAttitude(_ rowMajor: [Float]) {
        post { [self] in rowMajor.withUnsafeBufferPointer { engine?.setAttitude($0.baseAddress!) } }
    }

    func setMotionEnabled(_ enabled: Bool) {
        post { [self] in engine?.setMotionEnabled(enabled) }
    }

    func lookAt(from position: SKVec3, target: SKVec3, up: SKVec3) {
        post { [self] in engine?.lookAt(from: position, target: target, up: up) }
    }

    func setAnchor(_ point: SKVec3) {
        post { [self] in engine?.setAnchor(point) }
    }

    func orbit(_ deltaAzimuth: Float, _ deltaElevation: Float) -> Bool {
        var accepted = false
        sync { [self] in
            accepted = engine?.orbit(withDeltaAzimuth: deltaAzimuth,
                                     deltaElevation: deltaElevation) ?? false
        }
        return accepted
    }

    func dolly(_ deltaRadius: Float) -> Bool {
        var accepted = false
        sync { [self] in accepted = engine?.dolly(deltaRadius) ?? false }
        return accepted
    }

    func focus(_ x: Float, _ y: Float) -> Bool {
        var hit = false
        sync { [self] in hit = engine?.focusX(x, y: y) ?? false }
        return hit
    }

    func animateOrbit(_ degrees: Float, _ degreesPerSecond: Float, _ easeInOut: Bool) -> Bool {
        var accepted = false
        sync { [self] in
            accepted = engine?.startOrbitAnimationDegrees(
                degrees, degreesPerSecond: degreesPerSecond, easeInOut: easeInOut) ?? false
        }
        return accepted
    }

    func setCameraPose(_ pose: SKCameraPose) {
        post { [self] in engine?.cameraPose = pose }
    }

    func cameraPose() -> SKCameraPose? { engine?.cameraPose }

    // Settings.

    func setRenderScale(_ scale: Float) { post { [self] in engine?.setRenderScale(scale) } }
    func setSpatialUpscaling(_ enabled: Bool) {
        post { [self] in engine?.setSpatialUpscaling(enabled) }
    }
    func setCullMargin(_ degrees: Float) { post { [self] in engine?.setCullMargin(degrees) } }
    func setLinearBlending(_ linear: Bool) { post { [self] in engine?.setLinearBlending(linear) } }
    func setSplatBudget(_ budget: Int) { post { [self] in engine?.setSplatBudget(Int32(budget)) } }
    func setResidencyBudget(_ splats: Int) {
        post { [self] in engine?.setResidencyBudget(Int32(splats)) }
    }
    // These two settings control decoding, so apply them before a following load can begin on
    // the loader queue.
    func setMaxShDegree(_ degree: Int) { sync { [self] in engine?.setMaxShDegree(Int32(degree)) } }
    func setSourceFrame(_ frame: CoordinateFrame?) {
        sync { [self] in _ = engine?.setSourceFrame(frame?.letters) }
    }
    func setShDegree(_ degree: Int) { post { [self] in engine?.setShDegree(Int32(degree)) } }
    func startBenchmark(_ seconds: Float) { post { [self] in engine?.startBenchmark(seconds) } }

    // Policy and capabilities.

    /// The policy applied to the engine, cached for cheap reads off the render thread. It
    /// starts as the engine's own, so the fixed fields never drift from the backend.
    private lazy var appliedPolicy: SKRenderPolicy = engine?.renderPolicy ?? SKRenderPolicy()
    var renderPolicy: SKRenderPolicy { appliedPolicy }

    /// Re-validates and applies a policy on the render thread. Keeps the previous policy
    /// and returns false when the request is invalid or preparation fails.
    @discardableResult
    func applyRenderPolicy(_ policy: SKRenderPolicy) -> Bool {
        var accepted = false
        var reason: NSString?
        var warnings: NSArray?
        sync { [self] in
            guard let engine else { return }
            let outcome = engine.applyRenderPolicy(policy, reason: &reason, warnings: &warnings)
            accepted = outcome == .applied
            if accepted { appliedPolicy = engine.renderPolicy }
        }
        if !accepted {
            NSLog("SplatKit policy rejected: %@", reason ?? "unknown")
        } else if let list = warnings as? [String] {
            for message in list { NSLog("SplatKit policy: %@", message) }
        }
        return accepted
    }

    /// Read-only; the engine has no setters for these after creation.
    var deviceCapabilities: SKDeviceCapabilities {
        engine?.deviceCapabilities ?? SKDeviceCapabilities()
    }

    var gpuDescription: String { engine?.gpuDescription ?? "" }
    func stats() -> SKSplatStats? { engine?.stats }
}

extension RenderThread {
    func captureFrame(_ path: String, completion: @escaping (Bool) -> Void) {
        post { [self] in
            guard let engine else { return completion(false) }
            engine.captureFrame(toFile: path, completion: completion)
        }
    }
}
