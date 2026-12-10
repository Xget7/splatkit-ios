/// The distances the view draws between, in world units. Both bound one range, so they are
/// set together.
public struct DepthRange: Equatable {
    public var nearPlane: Float
    public var farPlane: Float

    public init(nearPlane: Float, farPlane: Float) {
        self.nearPlane = nearPlane
        self.farPlane = farPlane
    }
}

/// The lens the view draws, picks and frames through. A nil field keeps the engine default:
/// a 65 degree vertical field of view, a near plane at 0.05 and no far plane.
///
/// `fieldOfViewDegrees` is vertical, 10 to 120. `depthRange` needs a positive near plane under
/// the far one, at most 100,000 times nearer: wider, the float projection loses the far plane.
/// 16-bit sort keys tie every depth past 65,536 times the near plane; a deeper world needs a
/// render policy `sortDepth` of 32.
public struct LensSettings: Equatable {
    public var fieldOfViewDegrees: Float?
    public var depthRange: DepthRange?

    public init(fieldOfViewDegrees: Float? = nil, depthRange: DepthRange? = nil) {
        self.fieldOfViewDegrees = fieldOfViewDegrees
        self.depthRange = depthRange
    }
}
