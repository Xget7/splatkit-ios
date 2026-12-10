#pragma once

#import <Foundation/Foundation.h>
#import <QuartzCore/CAMetalLayer.h>

NS_ASSUME_NONNULL_BEGIN

/// Where the camera is and where it looks: position in the world's frame in meters, yaw
/// about the up axis and pitch, both in radians. Pitch is clamped to 85 degrees.
typedef struct {
  float x;
  float y;
  float z;
  float yaw;
  float pitch;
} SKCameraPose;

typedef struct {
  float x;
  float y;
  float z;
} SKVec3;

typedef NS_ENUM(int32_t, SKCameraMode) {
  SKCameraModeFirstPerson = 0,
  SKCameraModeOrbit = 1,
};

/// Atomic camera configuration. Mode 0 preserves the pose in first person; 1 orbits.
/// Distances are metres, angles radians, and rate signed radians per second.
typedef struct {
  int32_t mode;
  SKVec3 anchor;
  float radius;
  float azimuth;
  float elevation;
  float orbitRadiansPerSecond;
} SKCameraRequest;

typedef struct {
  int32_t mode;
  BOOL hasAnchor;
  SKVec3 anchor;
  float radius;
  float azimuth;
  float elevation;
  float orbitRadiansPerSecond;
} SKCameraState;

/// The walker in walk mode, in meters. Defaults: 1.5 m eye, 0.35 m body, 0.35 m step,
/// which climbs stairs and doorsteps but not chairs or counters.
typedef struct {
  float eyeHeight;
  float bodyRadius;
  /// The highest rise walked onto. Above it the step is refused and the walker slides.
  float stepHeight;
} SKCharacterSettings;

/// The lens the view draws, picks and frames through. A field whose flag is NO keeps the
/// engine default: a 65 degree vertical field of view, a near plane at 0.05 and no far plane.
typedef struct {
  BOOL hasFieldOfView;
  /// Vertical, 10 to 120.
  float fieldOfViewDegrees;
  BOOL hasDepthRange;
  /// Positive and under the far plane, at most 100,000 times nearer.
  float nearPlane;
  float farPlane;
} SKLensSettings;

/// A snapshot of what the engine is doing, refreshed twice a second.
typedef struct {
  /// Frames per second over the last half second.
  float fps;
  float frameMillis;
  float gpuMillis;
  float sortMillis;
  uint32_t splatCount;
  BOOL walking;
  BOOL motion;
  uint32_t drawnSplatCount;
  /// fps counts frames the display showed; without it, frames submitted.
  BOOL presentTiming;
  /// 95th percentile display interval over the last 5 seconds; zero without presentTiming.
  float frameMillisP95;
  /// 1% low frame rate over the last 5 seconds; zero without presentTiming.
  float lowFps;
  /// Submitted frames never shown in the last half second.
  uint32_t droppedFrames;
  /// Spherical harmonics degree the loaded world holds on the GPU; zero without a world.
  uint32_t loadedShDegree;
} SKSplatStats;

/// The renderer-applicable policy. Mirror of the host contract: sortDepth 16/32.
typedef struct {
  float lodErrorPixels;
  float alphaThreshold;
  float subpixelThreshold;
  BOOL enableFrustumCulling;
  BOOL enableHiZOcclusion;
  BOOL enableEarlyTermination;
  uint32_t sortDepth;
  /// Most hierarchy splats one frame selects, 0 for the loaded capacity. Changes live; when
  /// the error threshold would select more, detail thins evenly across the view.
  uint32_t lodSplatLimit;
} SKRenderPolicy;

/// Which policy fields this backend can apply. A false field resolves to `fallback`.
typedef struct {
  BOOL lodErrorPixels;
  BOOL alphaThreshold;
  BOOL subpixelThreshold;
  BOOL enableFrustumCulling;
  BOOL enableHiZOcclusion;
  BOOL enableEarlyTermination;
  BOOL sortDepth;
  float minLodErrorPixels;
  float maxLodErrorPixels;
  float minSubpixelThreshold;
  float maxSubpixelThreshold;
  BOOL lodSplatLimit;
} SKRenderPolicySupport;

/// Resource ceilings and device features. Values come from the native adapter.
typedef struct {
  uint32_t maxLodCapacitySplats;
  uint32_t minResidencyCapacitySplats;
  uint32_t maxResidencyCapacitySplats;
  BOOL supportsHiZOcclusion;
  BOOL supportsSubgroups;
  uint32_t maxTextureDimension;
  SKRenderPolicySupport policy;
  SKRenderPolicy fallback;
} SKDeviceCapabilities;

/// How `applyRenderPolicy:` ended. Anything but applied keeps the previous policy.
typedef NS_ENUM(NSInteger, SKRenderPolicyOutcome) {
  /// Applied; `warnings` lists each unsupported choice that fell back.
  SKRenderPolicyOutcomeApplied = 0,
  /// The request was invalid.
  SKRenderPolicyOutcomeInvalid = 1,
  /// The request was valid but the backend could not prepare it.
  SKRenderPolicyOutcomePreparationFailed = 2,
};

typedef NS_ENUM(NSInteger, SKSplatEvent) {
  SKSplatEventWorldReady = 0,
  SKSplatEventWorldFailed = 1,
  SKSplatEventColliderReady = 2,
  SKSplatEventColliderFailed = 3,
  /// First successful GPU frame after this world's upload, not merely upload completion.
  SKSplatEventWorldFrameReady = 4,
  SKSplatEventGpuFailed = 5,
};

/// The native engine behind one view: the shared C++ engine over the Metal renderer.
///
/// Rendering, input and settings belong to one thread, the view's render thread. The
/// load methods may be called from any thread: they decode there and the next frame
/// uploads. Stats and the camera pose are readable from any thread.
@interface SKSplatEngine : NSObject

/// Nil when the device has no Metal.
+ (nullable instancetype)create;
- (instancetype)init NS_UNAVAILABLE;

/// The layer to draw on, or nil when the view is going away. Render thread.
- (void)setLayer:(nullable CAMetalLayer*)layer;
/// The layer's size in pixels. Render thread.
- (void)setDrawableSize:(CGSize)size;
/// One frame, at the display link's timestamp. Render thread.
- (void)render:(int64_t)frameTimeNanos;

/// Loading outcomes, on whichever thread found them.
@property(nonatomic, copy, nullable) void (^eventHandler)
    (SKSplatEvent event, NSString* message, uint32_t splatCount);

- (void)loadWorldFile:(NSString*)path;
- (void)loadTiledWorldFile:(NSString*)path;
- (void)loadColliderFile:(NSString*)path;
/// The frame worlds, tiles and colliders loaded from now on were written in, as three letters
/// naming where +X, +Y and +Z point (`rub` glTF, `rdf` OpenCV and World Labs Marble). Nil
/// leaves each file to the frame it declares or its format's default; a `.lodsplat` ignores
/// it. NO when the letters name no frame, and then the previous setting stays. Any thread.
- (BOOL)setSourceFrame:(nullable NSString*)letters;
/// The lower case letters of the frame `letters` names in either case; nil unless they name
/// three distinct axes from r, l, u, d, b and f. Any thread.
+ (nullable NSString*)canonicalSourceFrame:(NSString*)letters;

@property(nonatomic) SKCameraPose cameraPose;
@property(nonatomic, readonly) SKSplatStats stats;
@property(nonatomic, readonly) NSString* gpuDescription;

/// The policy currently applied to this instance.
@property(nonatomic, readonly) SKRenderPolicy renderPolicy;
/// One capability query for this adapter: limits, features and accepted policy.
@property(nonatomic, readonly) SKDeviceCapabilities deviceCapabilities;

/// Re-validates and applies a policy to this instance only. An invalid request, or one
/// the backend cannot prepare, keeps the previous policy and sets `reason`; otherwise
/// `warnings` lists any unsupported choice that fell back. Render thread.
- (SKRenderPolicyOutcome)applyRenderPolicy:(SKRenderPolicy)policy
                                    reason:(NSString* _Nullable* _Nullable)reason
                                  warnings:(NSArray<NSString*>* _Nullable* _Nullable)warnings;

/// Render thread. Invalid requests preserve the previous state and return NO.
- (BOOL)applyCameraRequest:(SKCameraRequest)request reason:(NSString* _Nullable* _Nullable)reason;
/// Effective state, read on the render thread.
@property(nonatomic, readonly) SKCameraState cameraState;

- (void)lookWithDeltaYaw:(float)deltaYaw deltaPitch:(float)deltaPitch;
/// Scripted camera: from `position` looking at `target` with `up` at the top of the frame.
- (void)lookAtFrom:(SKVec3)position target:(SKVec3)target up:(SKVec3)up;
/// Starts orbiting this world point from the current camera pose.
- (void)setAnchor:(SKVec3)point;
/// Radians around the anchor. NO until an anchor is available.
- (BOOL)orbitWithDeltaAzimuth:(float)deltaAzimuth deltaElevation:(float)deltaElevation;
/// Metres added to the radius; positive moves away. NO until an anchor is available.
- (BOOL)dolly:(float)deltaRadius;
/// Normalized view coordinates. A miss returns NO and leaves the anchor unchanged.
- (BOOL)focusX:(float)x y:(float)y;
/// A finite azimuth turn in degrees at the average degrees per second.
- (BOOL)startOrbitAnimationDegrees:(float)degrees
                  degreesPerSecond:(float)degreesPerSecond
                         easeInOut:(BOOL)easeInOut;
- (void)walkForward:(float)forward right:(float)right;
- (void)setVelocityForward:(float)forward right:(float)right;
/// The walker's shape, applied at once in walk mode and to a collider loaded later.
/// NO when a value is not a walkable one; the previous settings stay. Render thread.
- (BOOL)setCharacter:(SKCharacterSettings)settings;
@property(nonatomic, readonly) SKCharacterSettings character;
/// Applies at once and reframes the default orbit. NO when a value is out of range; the
/// previous lens stays. Render thread.
- (BOOL)setLens:(SKLensSettings)settings;
/// Whether `setLens:` would take these settings. Any thread.
+ (BOOL)acceptsLens:(SKLensSettings)settings;
/// Device to reference rotation, row major 3x3, device axes x right, y up, z out of the
/// screen, reference z up.
- (void)setAttitude:(const float*)rowMajor;
- (void)setMotionEnabled:(BOOL)enabled;

- (void)setRenderScale:(float)scale;
/// Rescale a frame drawn below the view's resolution with MetalFX instead of a linear
/// blit. On by default; the blit remains where the device has no scaler.
- (void)setSpatialUpscaling:(BOOL)enabled;
- (void)setCullMargin:(float)degrees;
- (void)setLinearBlending:(BOOL)linear;
- (void)setSplatBudget:(int)budget;
- (void)setResidencyBudget:(int)splats;
- (void)setMaxShDegree:(int)degree;
- (void)setShDegree:(int)degree;
- (void)startBenchmark:(float)seconds;

/// Writes the next presented frame to `path` as a PNG, at the layer's resolution.
/// `completion` runs on an arbitrary thread with the outcome. Render thread.
- (void)captureFrameToFile:(NSString*)path completion:(void (^)(BOOL ok))completion;

@end

NS_ASSUME_NONNULL_END
