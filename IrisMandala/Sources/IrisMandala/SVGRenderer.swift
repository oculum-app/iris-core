import Foundation

extension MandalaScene {
    /// Self-contained SVG (works on every platform, scales without loss).
    public func svg(size: Int = 1024) -> String {
        func n(_ v: Double) -> String { String(format: "%.4f", v) }
        func fill(_ c: RGB?) -> String { c.map { $0.hexString } ?? "none" }
        var s = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"\(size)\" height=\"\(size)\" viewBox=\"-1.02 -1.02 2.04 2.04\">\n"
        if let bg = background { s += "<rect x=\"-1.02\" y=\"-1.02\" width=\"2.04\" height=\"2.04\" fill=\"\(bg.hexString)\"/>\n" }
        s += "<g stroke-linejoin=\"round\" stroke-linecap=\"round\">\n"
        for p in primitives {
            switch p {
            case let .polygon(pts, f, st, w, o):
                s += "<polygon points=\"\(pts.map { n($0.x) + "," + n($0.y) }.joined(separator: " "))\" fill=\"\(fill(f))\" stroke=\"\(fill(st))\" stroke-width=\"\(n(w))\" opacity=\"\(n(o))\"/>\n"
            case let .polyline(pts, c, w, o):
                s += "<polyline points=\"\(pts.map { n($0.x) + "," + n($0.y) }.joined(separator: " "))\" fill=\"none\" stroke=\"\(c.hexString)\" stroke-width=\"\(n(w))\" opacity=\"\(n(o))\"/>\n"
            case let .circle(c, r, f, st, w, o):
                s += "<circle cx=\"\(n(c.x))\" cy=\"\(n(c.y))\" r=\"\(n(r))\" fill=\"\(fill(f))\" stroke=\"\(fill(st))\" stroke-width=\"\(n(w))\" opacity=\"\(n(o))\"/>\n"
            }
        }
        return s + "</g>\n</svg>\n"
    }
}
