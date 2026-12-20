import Foundation

/// An 8-bit raster in RGBA or BGRA byte order (what CGImage / CVPixelBuffer give you).
public struct RGBAImage: Sendable {
    public enum ByteOrder: Sendable { case rgba, bgra }
    public let width: Int, height: Int, bytesPerRow: Int
    public let order: ByteOrder
    public let data: [UInt8]

    public init(width: Int, height: Int, bytesPerRow: Int? = nil, order: ByteOrder = .rgba, data: [UInt8]) {
        self.width = width; self.height = height
        self.bytesPerRow = bytesPerRow ?? width * 4
        self.order = order; self.data = data
    }

    @inline(__always) func pixel(_ x: Int, _ y: Int) -> RGB {
        let x = min(max(x, 0), width - 1), y = min(max(y, 0), height - 1)
        let i = y * bytesPerRow + x * 4
        let a = Float(data[i]) / 255, g = Float(data[i + 1]) / 255, c = Float(data[i + 2]) / 255
        return order == .rgba ? RGB(a, g, c) : RGB(c, g, a)
    }

    func bilinear(_ x: Double, _ y: Double) -> RGB {
        let x0 = Int(x.rounded(.down)), y0 = Int(y.rounded(.down))
        let fx = Float(x - Double(x0)), fy = Float(y - Double(y0))
        let top = RGB.mix(pixel(x0, y0), pixel(x0 + 1, y0), fx)
        let bot = RGB.mix(pixel(x0, y0 + 1), pixel(x0 + 1, y0 + 1), fx)
        return RGB.mix(top, bot, fy)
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

/// The iris "unrolled": rows = rings from the pupil edge (0) to the limbus (1), columns = angle.
/// Angle 0 is 12 o'clock, growing clockwise (one column = 360/angles degrees).
public struct PolarMap: Sendable {
    public let rings: Int, angles: Int
    public var pixels: [RGB]       // ring-major
    public var valid: [Bool]       // false = eyelid / lash / glint, filled from neighbours

    @inline(__always) public func at(_ ring: Int, _ angle: Int) -> RGB {
        pixels[ring * angles + ((angle % angles) + angles) % angles]
    }

    /// Unrolls the photo. Outer 4 % of the radius is skipped (limbus edge bleeds sclera).
    public static func unwrap(_ img: RGBAImage, geometry g: IrisGeometry, rings: Int = 48, angles: Int = 360) -> PolarMap {
        var px = [RGB](repeating: RGB(0, 0, 0), count: rings * angles)
        var ok = [Bool](repeating: true, count: rings * angles)
        let outer = g.irisRadius * 0.96
        let inner = g.pupilRadius * 1.04
        for a in 0..<angles {
            let th = (Double(a) + 0.5) / Double(angles) * 2 * .pi
            for r in 0..<rings {
                let rho = (Double(r) + 0.5) / Double(rings)
                let rad = inner + rho * (outer - inner)
                var acc = RGB(0, 0, 0)
                var n: Float = 0
                for d in [-0.25, 0.25] {   // 2 taps across the cell
                    let t = th + d * 2 * .pi / Double(angles)
                    let c = img.bilinear(g.centerX + rad * sin(t), g.centerY - rad * cos(t))
                    acc.r += c.r; acc.g += c.g; acc.b += c.b; n += 1
                }
                let c = RGB(acc.r / n, acc.g / n, acc.b / n)
                px[r * angles + a] = c
                if c.minC > 0.88 { ok[r * angles + a] = false }   // specular glint
            }
        }
        var map = PolarMap(rings: rings, angles: angles, pixels: px, valid: ok)
        map.maskOcclusions()
        map.fillInvalid()
        return map
    }

    func ringMedian(_ ring: Int, validOnly: Bool = true) -> RGB {
        var rs = [Float](), gs = [Float](), bs = [Float]()
        for a in 0..<angles where !validOnly || valid[ring * angles + a] {
            let c = pixels[ring * angles + a]; rs.append(c.r); gs.append(c.g); bs.append(c.b)
        }
        if rs.isEmpty { return RGB(0.3, 0.3, 0.3) }
        return RGB(median(rs), median(gs), median(bs))
    }

    /// Eyelids and lashes: a wide angular run where the outer rings differ strongly from the typical
    /// iris colour. Pigment spots and lacunae are narrow (< 14°), so they survive.
    mutating func maskOcclusions() {
        let medians = (0..<rings).map { ringMedian($0) }
        func dev(_ r: Int, _ a: Int) -> Float { pixels[r * angles + a].distance(to: medians[r]) }
        let outer = Int(Float(rings) * 0.82)
        var bad = [Bool](repeating: false, count: angles)
        for a in 0..<angles {
            var d: Float = 0
            for r in outer..<rings { d += dev(r, a) }
            bad[a] = d / Float(rings - outer) > 0.20
        }
        // eyelids are wide (> 14°); pigment spots and lacunae are narrow and survive
        let minRun = max(5, Int(Double(angles) * 14 / 360))
        for run in FeatureExtractor.circularRuns(bad) where run.len >= minRun && run.len < angles {
            for k in 0..<run.len {
                let col = (run.start + k) % angles
                var r = rings - 1, miss = 0
                var first = rings
                while r >= rings / 3 && miss < 3 {          // walk inwards while the column still looks like skin
                    if dev(r, col) > 0.16 { first = r; miss = 0 } else { miss += 1 }
                    r -= 1
                }
                for rr in max(0, first - 2)..<rings { valid[rr * angles + col] = false }
            }
        }
    }

    /// Replaces invalid samples by linear interpolation along the ring (circular).
    mutating func fillInvalid() {
        for r in 0..<rings {
            let base = r * angles
            let validIdx = (0..<angles).filter { valid[base + $0] }
            if validIdx.count == angles { continue }
            if validIdx.isEmpty {
                let m = ringMedian(r, validOnly: false)
                for a in 0..<angles { pixels[base + a] = m }
                continue
            }
            for a in 0..<angles where !valid[base + a] {
                var l = a, lc = 0
                while !valid[base + (l + angles) % angles] && lc < angles { l -= 1; lc += 1 }
                var h = a, hc = 0
                while !valid[base + h % angles] && hc < angles { h += 1; hc += 1 }
                let lo = pixels[base + (l + angles) % angles], hi = pixels[base + h % angles]
                let t = Float(lc) / Float(max(1, lc + hc))
                pixels[base + a] = RGB.mix(lo, hi, t)
            }
        }
    }
}

func median(_ v: [Float]) -> Float {
    let s = v.sorted()
    return s[s.count / 2]
}
