import Foundation

/// Linear-free sRGB colour, components 0...1.
public struct RGB: Equatable, Codable, Sendable {
    public var r: Float, g: Float, b: Float
    public init(_ r: Float, _ g: Float, _ b: Float) { self.r = r; self.g = g; self.b = b }

    public static func hex(_ v: UInt32) -> RGB {
        RGB(Float((v >> 16) & 255) / 255, Float((v >> 8) & 255) / 255, Float(v & 255) / 255)
    }

    public var luma: Float { 0.2126 * r + 0.7152 * g + 0.0722 * b }
    public var maxC: Float { max(r, g, b) }
    public var minC: Float { min(r, g, b) }
    public var saturation: Float { maxC <= 0 ? 0 : (maxC - minC) / maxC }
    /// "Warmth": how orange/brown the colour is compared to blue.
    public var warmth: Float { r - b }

    public static func mix(_ a: RGB, _ b: RGB, _ t: Float) -> RGB {
        RGB(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t)
    }

    public func distance(to o: RGB) -> Float {
        let dr = r - o.r, dg = g - o.g, db = b - o.b
        return (dr * dr + dg * dg + db * db).squareRoot()
    }

    public func scaled(_ k: Float) -> RGB { RGB(clamp01(r * k), clamp01(g * k), clamp01(b * k)) }

    /// Pushes the colour away from its own grey (keeps the hue). k > 1 = more vivid.
    public func vivid(_ k: Float) -> RGB {
        let l = luma
        return RGB(clamp01(l + (r - l) * k), clamp01(l + (g - l) * k), clamp01(l + (b - l) * k))
    }

    public var hexString: String {
        func h(_ x: Float) -> String { String(format: "%02x", Int((clamp01(x) * 255).rounded())) }
        return "#" + h(r) + h(g) + h(b)
    }
}

@inline(__always) func clamp01(_ x: Float) -> Float { min(1, max(0, x)) }
