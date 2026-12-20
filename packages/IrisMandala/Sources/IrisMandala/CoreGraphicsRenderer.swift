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

extension MandalaScene {
    /// Renders to a bitmap (sRGB, premultiplied). Transparent where `background == nil`.
    public func cgImage(size: Int = 1024) -> CGImage? {
        let cs = CGColorSpace(name: CGColorSpace.sRGB)!
        guard let ctx = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
                                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        ctx.setAllowsAntialiasing(true); ctx.setShouldAntialias(true)
        let s = CGFloat(size) / 2.04
        ctx.translateBy(x: CGFloat(size) / 2, y: CGFloat(size) / 2)
        ctx.scaleBy(x: s, y: -s)   // unit scene is y-down
        func cg(_ c: RGB, _ a: Double = 1) -> CGColor { CGColor(red: CGFloat(c.r), green: CGFloat(c.g), blue: CGFloat(c.b), alpha: CGFloat(a)) }
        if let bg = background { ctx.setFillColor(cg(bg)); ctx.fill(CGRect(x: -1.02, y: -1.02, width: 2.04, height: 2.04)) }
        ctx.setLineJoin(.round); ctx.setLineCap(.round)
        for p in primitives {
            switch p {
            case let .polygon(pts, f, st, w, o):
                guard let first = pts.first else { continue }
                ctx.beginPath(); ctx.move(to: CGPoint(x: first.x, y: first.y))
                for q in pts.dropFirst() { ctx.addLine(to: CGPoint(x: q.x, y: q.y)) }
                ctx.closePath()
                paint(ctx, fill: f.map { cg($0, o) }, stroke: st.map { cg($0, o) }, width: w)
            case let .polyline(pts, c, w, o):
                guard let first = pts.first else { continue }
                ctx.beginPath(); ctx.move(to: CGPoint(x: first.x, y: first.y))
                for q in pts.dropFirst() { ctx.addLine(to: CGPoint(x: q.x, y: q.y)) }
                ctx.setStrokeColor(cg(c, o)); ctx.setLineWidth(w); ctx.strokePath()
            case let .circle(c, r, f, st, w, o):
                ctx.beginPath()
                ctx.addEllipse(in: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
                paint(ctx, fill: f.map { cg($0, o) }, stroke: st.map { cg($0, o) }, width: w)
            }
        }
        return ctx.makeImage()
    }

    private func paint(_ ctx: CGContext, fill: CGColor?, stroke: CGColor?, width: Double) {
        if let f = fill { ctx.setFillColor(f) }
        if let s = stroke { ctx.setStrokeColor(s); ctx.setLineWidth(width) }
        switch (fill != nil, stroke != nil) {
        case (true, true): ctx.drawPath(using: .fillStroke)
        case (true, false): ctx.fillPath()
        case (false, true): ctx.strokePath()
        default: break
        }
    }

    #if canImport(ImageIO)
    /// PNG bytes, ready to share (contains no photo data).
    public func pngData(size: Int = 1024) -> Data? {
        guard let img = cgImage(size: size) else { return nil }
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
