import Foundation

public struct Pt: Equatable, Sendable { public var x: Double, y: Double
    public init(_ x: Double, _ y: Double) { self.x = x; self.y = y } }

/// Vector drawing in a unit square: centre (0,0), mandala radius 1, y grows downwards.
public enum Primitive: Sendable {
    case polygon([Pt], fill: RGB?, stroke: RGB?, strokeWidth: Double, opacity: Double)
    case polyline([Pt], color: RGB, width: Double, opacity: Double)
    case circle(center: Pt, radius: Double, fill: RGB?, stroke: RGB?, strokeWidth: Double, opacity: Double)
}

public struct MandalaScene: Sendable {
    public var background: RGB?          // nil = transparent
    public var primitives: [Primitive]
}

public struct MandalaStyle: Sendable {
    public var background: RGB? = RGB.hex(0x0C0A1A)
    public var accent: RGB = RGB.hex(0xC9B27C)       // gold line work
    public var night: RGB = RGB.hex(0x0C0A1A)        // gaps / pupil
    public var vividness: Float = 1.25
    public var contrast: Float = 1.15
    public init() {}
}

enum SceneBuilder {
    static func pt(_ r: Double, _ deg: Double) -> Pt {
        let t = deg * .pi / 180
        return Pt(r * sin(t), -r * cos(t))
    }

    static func build(_ f: MandalaFeatures, style s: MandalaStyle) -> MandalaScene {
        var out = [Primitive]()
        let P = f.petals
        let pitch = 360.0 / Double(P)
        let rPupil = min(0.34, max(0.16, 0.12 + 0.35 * Double(f.pupilRatio)))
        let rOut = 0.80
        func rad(_ rho: Float) -> Double { rPupil + Double(rho) * (rOut - rPupil) }
        let gold = s.accent
        let baseL = f.baseColor.luma
        let lift = min(2.2, max(1.0, 0.42 / max(baseL, 0.05)))   // dark eyes get brighter so the pattern stays readable
        let pivot = min(1, baseL * lift)
        func tone(_ c: RGB) -> RGB {   // keep hue, push saturation and contrast around the eye's own base tone
            let v = c.scaled(lift).vivid(s.vividness)
            return RGB(clamp01(pivot + (v.r - pivot) * s.contrast), clamp01(pivot + (v.g - pivot) * s.contrast),
                       clamp01(pivot + (v.b - pivot) * s.contrast))
        }

        // -- frame: outer rings and ticks
        out.append(.circle(center: Pt(0, 0), radius: 0.985, fill: nil, stroke: gold, strokeWidth: 0.006, opacity: 0.9))
        out.append(.circle(center: Pt(0, 0), radius: 0.955, fill: nil, stroke: gold, strokeWidth: 0.003, opacity: 0.7))
        out.append(.circle(center: Pt(0, 0), radius: 0.90, fill: nil, stroke: gold, strokeWidth: 0.004, opacity: 0.8))
        for i in 0..<120 {
            let major = i % 10 == 0, mid = i % 5 == 0
            let r0 = 0.925, r1 = major ? 0.972 : (mid ? 0.958 : 0.945)
            out.append(.polyline([pt(r0, Double(i) * 3), pt(r1, Double(i) * 3)], color: gold, width: major ? 0.004 : 0.0025,
                                 opacity: major ? 0.95 : 0.55))
        }
        // -- limbal band tinted with the eye's own limbus colour
        let limbal = RGB.mix(f.limbusColor, s.night, 0.55)
        out.append(.circle(center: Pt(0, 0), radius: 0.90, fill: RGB.mix(limbal, s.night, 0.25), stroke: nil, strokeWidth: 0, opacity: 1))
        out.append(.circle(center: Pt(0, 0), radius: 0.865, fill: limbal, stroke: gold, strokeWidth: 0.002, opacity: 1))
        out.append(.circle(center: Pt(0, 0), radius: rOut + 0.012, fill: RGB.mix(f.outerColor, s.night, 0.72), stroke: nil, strokeWidth: 0, opacity: 1))

        // -- petals
        func halfWidth(_ rho: Double, _ c: Double, _ hw: Double) -> Double {
            if rho <= c { return hw * (0.72 + 0.28 * rho / max(c, 0.05)) }
            let t = (rho - c) / max(1 - c, 0.05)
            return hw * max(0.04, 1 - pow(t, 2.4))
        }
        let hw = pitch / 2 * 1.06
        let c = Double(f.collaretteRho)
        for p in 0..<P {
            let center = Double(p) * pitch
            let bands = f.petalBands[p]
            for b in 0..<bands.count {
                let ρ0 = Double(f.bandEdges[b]), ρ1 = Double(f.bandEdges[b + 1])
                let col = tone(bands[b])
                let w0 = halfWidth(ρ0, c, hw), w1 = halfWidth(ρ1, c, hw)
                let r0 = rad(Float(ρ0)), r1 = rad(Float(ρ1))
                let lightSide = col.scaled(1.10), darkSide = col.scaled(0.80)
                out.append(.polygon([pt(r0, center - w0), pt(r0, center), pt(r1, center), pt(r1, center - w1)],
                                    fill: lightSide, stroke: gold, strokeWidth: 0.0015, opacity: 1))
                out.append(.polygon([pt(r0, center), pt(r0, center + w0), pt(r1, center + w1), pt(r1, center)],
                                    fill: darkSide, stroke: gold, strokeWidth: 0.0015, opacity: 1))
            }
            // the eye's real bright fibres
            let bright = tone(bands[min(bands.count - 1, 1)]).scaled(1.35).vivid(0.8)
            for fb in f.fibers[p] {
                let a = center + Double(fb.offset) * hw * 0.6
                let from = 0.04, to = 0.25 + Double(fb.length) * 0.7
                out.append(.polyline([pt(rad(Float(from)), a), pt(rad(Float(to)), a)], color: bright,
                                     width: 0.002 + 0.0035 * Double(fb.strength), opacity: 0.35 + 0.5 * Double(fb.strength)))
            }
            // petal tip ornament
            out.append(.polygon([pt(rOut + 0.012, center - 1.6), pt(rOut + 0.032, center), pt(rOut + 0.012, center + 1.6), pt(rOut - 0.004, center)],
                                fill: gold, stroke: nil, strokeWidth: 0, opacity: 0.9))
            out.append(.polyline([pt(0.865, center + pitch / 2), pt(0.90, center + pitch / 2)], color: gold, width: 0.002, opacity: 0.5))
        }

        // -- collarette: jagged line following the eye's own collarette
        var jag = [Pt]()
        let prof = f.collaretteProfile
        for h in 0..<prof.count {
            let deg = (Double(h) + 0.5) * pitch / 2 - pitch / 2
            let r = rad(prof[h]) + (h % 2 == 0 ? 0.012 : -0.012)
            jag.append(pt(r, deg))
        }
        if let first = jag.first { jag.append(first) }
        out.append(.polyline(jag, color: gold, width: 0.003, opacity: 0.85))

        // -- nerve rings
        for arc in f.nerveRings {
            var pts = [Pt](); var d = Double(arc.fromDeg)
            let r = rad(arc.rho)
            while d < Double(arc.toDeg) { pts.append(pt(r, d)); d += 2 }
            pts.append(pt(r, Double(arc.toDeg)))
            out.append(.polyline(pts, color: gold, width: 0.0035, opacity: 0.75))
        }

        // -- lacunae: dark crystal facets
        for l in f.lacunae {
            let r = rad(l.rho), dr = max(0.02, Double(l.heightRho) * (rOut - rPupil) * 0.6)
            let da = max(1.2, Double(l.widthDeg) * 0.5 * 0.9)
            let p = [pt(r - dr, Double(l.angleDeg)), pt(r, Double(l.angleDeg) - da), pt(r + dr, Double(l.angleDeg)), pt(r, Double(l.angleDeg) + da)]
            out.append(.polygon(p, fill: s.night, stroke: gold, strokeWidth: 0.002, opacity: 0.55 + 0.35 * Double(l.strength)))
        }

        // -- pigment spots: warm jewels in the eye's actual pigment colour
        for sp in f.pigmentSpots where sp.color.luma < 0.8 {
            let r = rad(sp.rho), a = Double(sp.angleDeg)
            let size = max(0.012, min(0.04, Double(sp.widthDeg) * 0.0022))
            let col = sp.color.vivid(1.5)
            var ring = [Pt]()
            let centre = pt(r, a)
            for k in 0..<6 { let t = Double(k) * .pi / 3; ring.append(Pt(centre.x + size * cos(t), centre.y + size * sin(t))) }
            out.append(.polygon(ring, fill: col, stroke: gold, strokeWidth: 0.002, opacity: 0.95))
            out.append(.circle(center: centre, radius: size * 0.35, fill: col.scaled(1.4), stroke: nil, strokeWidth: 0, opacity: 0.9))
        }

        // -- pupil
        out.append(.circle(center: Pt(0, 0), radius: rPupil * 1.07, fill: s.night, stroke: gold, strokeWidth: 0.004, opacity: 1))
        out.append(.circle(center: Pt(0, 0), radius: rPupil * 0.92, fill: RGB.mix(s.night, f.innerColor, 0.06), stroke: gold, strokeWidth: 0.0025, opacity: 0.9))
        return MandalaScene(background: s.background, primitives: out)
    }
}

