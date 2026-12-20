#if canImport(CoreGraphics)
import CoreGraphics
import Foundation
#if canImport(ImageIO)
import ImageIO
import UniformTypeIdentifiers
#endif
#if canImport(CoreVideo)
import CoreVideo
#endif

extension Mandala {
    /// Bitmap (sRGB). Same pixels as on Android: the picture is rasterised by the shared C++ core.
    public func cgImage(size: Int = 1024, transparent: Bool = false) -> CGImage? {
        guard let bytes = try? rgba(size: size, transparent: transparent) else { return nil }
        // premultiply for CoreGraphics
        var pm = bytes
        var i = 0
        while i < pm.count {
            let a = UInt32(pm[i + 3])
            if a != 255 { for k in 0..<3 { pm[i + k] = UInt8((UInt32(pm[i + k]) * a + 127) / 255) } }
            i += 4
        }
        guard let provider = CGDataProvider(data: Data(pm) as CFData) else { return nil }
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

extension RGBAImage {
    /// From a CGImage (any pixel format; redrawn into RGBA8).
    public init?(cgImage: CGImage) {
        let w = cgImage.width, h = cgImage.height
        var buf = [UInt8](repeating: 0, count: w * h * 4)
        let ok = buf.withUnsafeMutableBytes { raw -> Bool in
            guard let ctx = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            ctx.draw(cgImage, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard ok else { return nil }
        self.init(width: w, height: h, order: .rgba, data: buf)
    }

    #if canImport(CoreVideo)
    /// From a camera frame in kCVPixelFormatType_32BGRA (same as IrisAnalyzer.addFrame).
    public init?(pixelBuffer pb: CVPixelBuffer) {
        guard CVPixelBufferGetPixelFormatType(pb) == kCVPixelFormatType_32BGRA else { return nil }
        CVPixelBufferLockBaseAddress(pb, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pb, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(pb) else { return nil }
        let h = CVPixelBufferGetHeight(pb), bpr = CVPixelBufferGetBytesPerRow(pb)
        let bytes = [UInt8](UnsafeBufferPointer(start: base.assumingMemoryBound(to: UInt8.self), count: h * bpr))
        self.init(width: CVPixelBufferGetWidth(pb), height: h, bytesPerRow: bpr, order: .bgra, data: bytes)
    }
    #endif
}
#endif
