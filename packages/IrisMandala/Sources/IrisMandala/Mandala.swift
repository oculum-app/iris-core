import CIrisMandala
import Foundation

/// An 8-bit raster in RGBA / BGRA / RGB / BGR byte order (what CGImage / CVPixelBuffer give you).
public struct RGBAImage: Sendable {
    public enum ByteOrder: Int32, Sendable { case bgr = 0, rgb = 1, bgra = 2, rgba = 3 }
    public let width: Int, height: Int, bytesPerRow: Int
    public let order: ByteOrder
    public let data: [UInt8]

    public init(width: Int, height: Int, bytesPerRow: Int? = nil, order: ByteOrder = .rgba, data: [UInt8]) {
        self.width = width; self.height = height
        let bpp = (order == .rgb || order == .bgr) ? 3 : 4
        self.bytesPerRow = bytesPerRow ?? width * bpp
        self.order = order; self.data = data
    }
}

/// Where the iris is in the photo (pixels). Comes from `IrisFrameReport` of IrisCore
/// (irisCenter / irisRadius) plus the pupil radius, or from any other detector.
public struct IrisGeometry: Equatable, Codable, Sendable {
    public var centerX: Double, centerY: Double
    public var irisRadius: Double
    public var pupilRadius: Double
    public init(centerX: Double, centerY: Double, irisRadius: Double, pupilRadius: Double) {
        self.centerX = centerX; self.centerY = centerY
        self.irisRadius = irisRadius; self.pupilRadius = pupilRadius
    }
    public var pupilRatio: Double { pupilRadius / irisRadius }
}

public enum MandalaError: Error, Equatable {
    case badArguments, badGeometry, imageTooSmall, badFeatures, renderFailed
    init(code: Int32) {
        switch code {
        case 2: self = .badGeometry
        case 3: self = .imageTooSmall
        case 4: self = .badFeatures
        default: self = .badArguments
        }
    }
}

/// A mandala made from one iris photo (or from stored features).
///
///     let mandala = try Mandala(image: image, geometry: geometry)
///     let stored = mandala.featuresJSON          // ~8 KB, no pixels of the photo — keep this, drop the photo
///     let png = mandala.pngData(size: 2048)      // share in stories
///     let svg = mandala.svg(size: 1024)          // any platform
///     let again = try Mandala(featuresJSON: stored)
///
/// Use one object from one thread at a time. The heavy work is done by the C++ core shared with Android.
public final class Mandala {
    private var handle: OpaquePointer?

    /// - petals: 8...96; 32 matches the reference look.
    public init(image: RGBAImage, geometry g: IrisGeometry, petals: Int = 32) throws {
        var err: Int32 = 0
        let made: OpaquePointer? = image.data.withUnsafeBufferPointer { buf in
            var img = IrisMandalaImage(data: buf.baseAddress, width: Int32(image.width), height: Int32(image.height),
                                       row_stride: Int32(image.bytesPerRow), format: image.order.rawValue)
            var geo = IrisMandalaGeometry(center_x: g.centerX, center_y: g.centerY,
                                          iris_radius: g.irisRadius, pupil_radius: g.pupilRadius)
            return iris_mandala_from_image(&img, &geo, Int32(petals), &err)
        }
        guard let h = made else { throw MandalaError(code: err) }
        handle = h
    }

    /// Re-creates the mandala from `featuresJSON` saved earlier.
    public init(featuresJSON: String) throws {
        var err: Int32 = 0
        guard let h = iris_mandala_from_features(featuresJSON, &err) else { throw MandalaError(code: err) }
        handle = h
    }

    deinit { iris_mandala_destroy(handle) }

    public static var version: String { String(cString: iris_mandala_version()) }

    /// Compact JSON of the eye's features (colours per sector, fibres, collarette, lacunae, spots, rings).
    public var featuresJSON: String { String(cString: iris_mandala_features_json(handle)) }

    /// Self-contained SVG, scales without loss.
    public func svg(size: Int = 1024) -> String { String(cString: iris_mandala_svg(handle, Int32(size))) }

    /// size × size × 4 bytes, RGBA, non-premultiplied. Transparent background if `transparent`.
    public func rgba(size: Int = 1024, transparent: Bool = false) throws -> [UInt8] {
        var out = [UInt8](repeating: 0, count: size * size * 4)
        let rc = out.withUnsafeMutableBufferPointer { iris_mandala_render_rgba(handle, Int32(size), transparent ? 1 : 0, $0.baseAddress) }
        if rc != 0 { throw MandalaError.renderFailed }
        return out
    }
}
