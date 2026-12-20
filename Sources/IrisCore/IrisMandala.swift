// IrisCore — mandala art from an iris photo. Thin wrapper over iris_mandala_from_photo (C++ core, shared with Android).
import CoreGraphics
import CoreVideo
import Foundation
import IrisCoreC
#if canImport(ImageIO)
import ImageIO
import UniformTypeIdentifiers
#endif

public enum IrisMandalaError: Error, Equatable {
    case badArguments, badGeometry, irisTooSmall, badFeatures, irisNotFound, renderFailed
    init(code: Int32) {
        switch code {
        case 2: self = .badGeometry
        case 3: self = .irisTooSmall
        case 4: self = .badFeatures
        case 5: self = .irisNotFound
        default: self = .badArguments
        }
    }
}

/// Stylised mandala made of the colours and features of ONE eye photo (dark night + gold, petals, collarette,
/// fibres, rings, lacunae, pigment spots).
///
///     let mandala = try IrisMandala(pixelBuffer: buffer, eye: .right, landmarks: mediapipePoints)
///     let stored = mandala.featuresJSON        // ~8 KB, no pixels of the photo: keep it, drop the photo
///     let png = mandala.pngData(size: 2048)    // share in stories
///     let svg = mandala.svg(size: 1024)
///     let again = try IrisMandala(featuresJSON: stored)
///
/// The iris is found by the same pipeline as `IrisAnalyzer` (landmarks optional). Use one object from one
/// thread at a time. The picture is drawn by the C++ core, so it is identical to Android's.
public final class IrisMandala {
    private var handle: OpaquePointer?

    /// - pixelBuffer: kCVPixelFormatType_32BGRA frame or photo.
    /// - landmarks: as for `IrisAnalyzer.addFrame` (5 iris points, optionally + 16 eyelid points), or nil.
    /// - mirrored: true for the front (selfie) camera.
    /// - petals: 8...96; 32 matches the reference look.
    public convenience init(pixelBuffer: CVPixelBuffer, eye: IrisEye = .right, landmarks: [CGPoint]? = nil,
                            mirrored: Bool = false, petals: Int = 32) throws {
        precondition(CVPixelBufferGetPixelFormatType(pixelBuffer) == kCVPixelFormatType_32BGRA,
                     "use kCVPixelFormatType_32BGRA")
        CVPixelBufferLockBaseAddress(pixelBuffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pixelBuffer, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(pixelBuffer) else { throw IrisError.noPixels }
        var img = IrisImage(data: base.assumingMemoryBound(to: UInt8.self),
                            width: Int32(CVPixelBufferGetWidth(pixelBuffer)),
                            height: Int32(CVPixelBufferGetHeight(pixelBuffer)),
                            row_stride: Int32(CVPixelBufferGetBytesPerRow(pixelBuffer)),
                            format: Int32(IRIS_FMT_BGRA.rawValue))
        let made = try Self.make(image: &img, eye: eye, landmarks: landmarks, mirrored: mirrored, petals: petals)
        self.init(handle: made)
    }

    /// From a CGImage (e.g. a photo picked from the library).
    public convenience init(cgImage: CGImage, eye: IrisEye = .right, landmarks: [CGPoint]? = nil,
                            mirrored: Bool = false, petals: Int = 32) throws {
        let w = cgImage.width, h = cgImage.height
        var buf = [UInt8](repeating: 0, count: w * h * 4)
        let drawn = buf.withUnsafeMutableBytes { raw -> Bool in
            guard let ctx = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            ctx.draw(cgImage, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard drawn else { throw IrisError.noPixels }
        let made: OpaquePointer = try buf.withUnsafeBufferPointer { p in
            var img = IrisImage(data: p.baseAddress, width: Int32(w), height: Int32(h), row_stride: Int32(w * 4),
                                format: Int32(IRIS_FMT_RGBA.rawValue))
            return try Self.make(image: &img, eye: eye, landmarks: landmarks, mirrored: mirrored, petals: petals)
        }
        self.init(handle: made)
    }

    /// Re-creates the mandala from `featuresJSON` saved earlier (no photo needed).
    public init(featuresJSON: String) throws {
        var err: Int32 = 0
        guard let h = iris_mandala_from_features(featuresJSON, &err) else { throw IrisMandalaError(code: err) }
        handle = h
    }

    private init(handle: OpaquePointer) { self.handle = handle }

    private static func make(image img: inout IrisImage, eye: IrisEye, landmarks: [CGPoint]?, mirrored: Bool,
                             petals: Int) throws -> OpaquePointer {
        var err: Int32 = 0
        var made: OpaquePointer?
        if let pts = landmarks, pts.count >= 5 {
            var lm = IrisLandmarks()
            withUnsafeMutableBytes(of: &lm.iris_xy) { raw in
                let f = raw.bindMemory(to: Float.self)
                for i in 0..<5 { f[2 * i] = Float(pts[i].x); f[2 * i + 1] = Float(pts[i].y) }
            }
            if pts.count >= 21 {
                withUnsafeMutableBytes(of: &lm.eyelid_xy) { raw in
                    let f = raw.bindMemory(to: Float.self)
                    for i in 0..<16 { f[2 * i] = Float(pts[5 + i].x); f[2 * i + 1] = Float(pts[5 + i].y) }
                }
                lm.eyelid_count = 16
            }
            made = iris_mandala_from_photo(&img, eye.rawValue, &lm, mirrored ? 1 : 0, Int32(petals), &err)
        } else {
            made = iris_mandala_from_photo(&img, eye.rawValue, nil, mirrored ? 1 : 0, Int32(petals), &err)
        }
        guard let h = made else { throw IrisMandalaError(code: err) }
        return h
    }

    deinit { iris_mandala_destroy(handle) }

    /// Compact JSON of the eye's features (colours per sector, fibres, collarette, lacunae, spots, rings).
    public var featuresJSON: String { String(cString: iris_mandala_features_json(handle)) }

    /// Self-contained SVG, scales without loss.
    public func svg(size: Int = 1024) -> String { String(cString: iris_mandala_svg(handle, Int32(size))) }

    /// size × size × 4 bytes, RGBA, non-premultiplied (size 64...4096).
    public func rgba(size: Int = 1024, transparent: Bool = false) throws -> [UInt8] {
        var out = [UInt8](repeating: 0, count: size * size * 4)
        let rc = out.withUnsafeMutableBufferPointer { iris_mandala_render_rgba(handle, Int32(size), transparent ? 1 : 0, $0.baseAddress) }
        if rc != 0 { throw IrisMandalaError.renderFailed }
        return out
    }

    public func cgImage(size: Int = 1024, transparent: Bool = false) -> CGImage? {
        guard var px = try? rgba(size: size, transparent: transparent) else { return nil }
        var i = 0
        while i < px.count {   // CoreGraphics wants premultiplied alpha
            let a = UInt32(px[i + 3])
            if a != 255 { for k in 0..<3 { px[i + k] = UInt8((UInt32(px[i + k]) * a + 127) / 255) } }
            i += 4
        }
        guard let provider = CGDataProvider(data: Data(px) as CFData) else { return nil }
        return CGImage(width: size, height: size, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: size * 4,
                       space: CGColorSpace(name: CGColorSpace.sRGB)!,
                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                       provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
    }

    #if canImport(ImageIO)
    /// PNG bytes, ready to share (contains no photo data).
    public func pngData(size: Int = 1024, transparent: Bool = false) -> Data? {
        guard let img = cgImage(size: size, transparent: transparent) else { return nil }
        let data = NSMutableData()
        guard let dest = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil) else { return nil }
        CGImageDestinationAddImage(dest, img, nil)
        return CGImageDestinationFinalize(dest) ? data as Data : nil
    }
    #endif
}

extension IrisAnalyzer {
    /// Second function of the package next to `buildPassport()`: mandala art from one photo of one eye.
    public static func makeMandala(pixelBuffer: CVPixelBuffer, eye: IrisEye = .right, landmarks: [CGPoint]? = nil,
                                   mirrored: Bool = false, petals: Int = 32) throws -> IrisMandala {
        try IrisMandala(pixelBuffer: pixelBuffer, eye: eye, landmarks: landmarks, mirrored: mirrored, petals: petals)
    }
}
