import Foundation

public struct MandalaOptions: Sendable {
    /// Number of petals (sectors). 32 looks like the reference; 24–48 are sensible.
    public var petals = 32
    public var polarRings = 48
    public var polarAngles = 360
    public var style = MandalaStyle()
    public init() {}
}

/// Photo (or stored features) → mandala.
///
///     let gen = MandalaGenerator()
///     let features = try gen.features(from: image, geometry: geometry)   // keep this, drop the photo
///     let svg = gen.scene(from: features).svg(size: 1024)
public struct MandalaGenerator: Sendable {
    public var options: MandalaOptions
    public init(options: MandalaOptions = MandalaOptions()) { self.options = options }

    public func features(from image: RGBAImage, geometry: IrisGeometry) throws -> MandalaFeatures {
        guard geometry.irisRadius > 0, geometry.pupilRadius > 0, geometry.pupilRadius < geometry.irisRadius * 0.8 else {
            throw MandalaError.badGeometry }
        guard geometry.irisRadius >= 40 else { throw MandalaError.imageTooSmall }
        let map = PolarMap.unwrap(image, geometry: geometry, rings: options.polarRings, angles: options.polarAngles)
        return FeatureExtractor.extract(map, pupilRatio: Float(geometry.pupilRatio), petals: options.petals)
    }

    public func scene(from features: MandalaFeatures) -> MandalaScene {
        SceneBuilder.build(features, style: options.style)
    }

    public func scene(from image: RGBAImage, geometry: IrisGeometry) throws -> MandalaScene {
        scene(from: try features(from: image, geometry: geometry))
    }
}
