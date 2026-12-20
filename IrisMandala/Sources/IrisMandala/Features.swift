import Foundation

/// A blob found in the iris: lacuna (dark gap) or pigment spot (warm freckle).
public struct IrisBlob: Equatable, Codable, Sendable {
    public var angleDeg: Float      // 0 = 12 o'clock, clockwise
    public var rho: Float           // 0 pupil edge ... 1 limbus
    public var widthDeg: Float
    public var heightRho: Float
    public var strength: Float      // 0...1 contrast against surroundings
    public var color: RGB
}

/// A thin radial fibre inside a petal (a real bright streak of the iris stroma).
public struct IrisFiber: Equatable, Codable, Sendable {
    public var offset: Float        // -1 ... 1 across the petal
    public var length: Float        // 0...1 (fraction of the petal)
    public var strength: Float      // 0...1
}

/// A concentric contraction furrow ("nerve ring"): an arc at constant radius.
public struct IrisArc: Equatable, Codable, Sendable {
    public var rho: Float
    public var fromDeg: Float
    public var toDeg: Float         // may exceed 360 when the arc wraps past 12 o'clock
    public var strength: Float
}

/// Everything the mandala needs — a few kilobytes, no pixels of the original photo.
/// It is `Codable`, so it can be stored or shared instead of the photo.
public struct MandalaFeatures: Equatable, Codable, Sendable {
    public var version = 1
    public var petals: Int
    public var pupilRatio: Float
    public var baseColor: RGB
    public var innerColor: RGB
    public var outerColor: RGB
    public var limbusColor: RGB
    public var collaretteRho: Float
    /// Radial band edges (rho), `bands + 1` values from 0 to 1.
    public var bandEdges: [Float]
    /// [petal][band] mean colours, band 0 at the pupil.
    public var petalBands: [[RGB]]
    public var fibers: [[IrisFiber]]
    /// Collarette radius at 2 × petals angles (starting at the first petal's left edge).
    public var collaretteProfile: [Float]
    public var lacunae: [IrisBlob]
    public var pigmentSpots: [IrisBlob]
    public var nerveRings: [IrisArc]
}

public enum MandalaError: Error { case imageTooSmall, badGeometry }

enum FeatureExtractor {
    static func extract(_ m: PolarMap, pupilRatio: Float, petals P: Int) -> MandalaFeatures {
        let R = m.rings, A = m.angles
        let luma = m.pixels.map { $0.luma }
        let medians = (0..<R).map { m.ringMedian($0) }

        // ---- collarette (global): biggest colour step between neighbouring rings in the ring medians
        var cRho: Float = 0.35, best: Float = 0
        for r in Int(0.15 * Float(R))...Int(0.55 * Float(R)) {
            let d = medians[min(R - 1, r + 2)].distance(to: medians[max(0, r - 2)])
            if d > best { best = d; cRho = (Float(r) + 0.5) / Float(R) }
        }
        // ---- collarette per angle
        var perAngle = [Float](repeating: cRho, count: A)
        let lo = max(2, Int((cRho - 0.12) * Float(R))), hi = min(R - 3, Int((cRho + 0.12) * Float(R)))
        for a in 0..<A {
            var bestD: Float = -1, bestR = Int(cRho * Float(R))
            if lo < hi {
                for r in lo...hi {
                    var d: Float = 0
                    for k in -3...3 { d += m.at(r + 2, a + k).distance(to: m.at(r - 2, a + k)) }
                    if d > bestD { bestD = d; bestR = r }
                }
            }
            perAngle[a] = (Float(bestR) + 0.5) / Float(R)
        }
        perAngle = circularMedian(perAngle, window: 15)
        var profile = [Float]()
        for h in 0..<(2 * P) {
            let a = min(A - 1, Int((Float(h) + 0.5) * Float(A) / Float(2 * P)))
            profile.append(perAngle[a])
        }

        // ---- band edges and petal colours
        let c = cRho
        let edges: [Float] = [0, c, c + (1 - c) * 0.38, c + (1 - c) * 0.72, 1]
        let B = edges.count - 1
        var petalBands = [[RGB]]()
        for p in 0..<P {
            let a0 = p * A / P - A / (2 * P), a1 = a0 + A / P   // petal centred on its angle
            var row = [RGB]()
            for b in 0..<B {
                let r0 = Int(edges[b] * Float(R)), r1 = max(r0 + 1, Int(edges[b + 1] * Float(R)))
                var rs = [Float](), gs = [Float](), bs = [Float]()
                for r in r0..<min(R, r1) { for a in a0..<a1 {
                    let col = m.at(r, a); rs.append(col.r); gs.append(col.g); bs.append(col.b) } }
                row.append(RGB(median(rs), median(gs), median(bs)))
            }
            petalBands.append(row)
        }
        func zoneColor(_ r0: Float, _ r1: Float) -> RGB {
            var rs = [Float](), gs = [Float](), bs = [Float]()
            for r in Int(r0 * Float(R))..<max(Int(r0 * Float(R)) + 1, Int(r1 * Float(R))) {
                let col = medians[min(R - 1, r)]; rs.append(col.r); gs.append(col.g); bs.append(col.b) }
            return RGB(median(rs), median(gs), median(bs))
        }
        let base = zoneColor(0.25, 0.9), inner = zoneColor(0.03, max(0.1, c - 0.03)), outer = zoneColor(0.7, 0.92)
        let limbus = zoneColor(0.9, 1.0)

        // ---- smoothed luma / colour residuals for blob detection
        let sm = boxBlur(luma, R, A, 1, 1)
        var lumaRes = [Float](repeating: 0, count: R * A)
        var warmRes = [Float](repeating: 0, count: R * A)
        let warmMed = medians.map { $0.warmth }
        let warmSm = boxBlur(m.pixels.map { $0.warmth }, R, A, 1, 1)
        for r in 0..<R { for a in 0..<A {
            lumaRes[r * A + a] = sm[r * A + a] - medians[r].luma
            warmRes[r * A + a] = warmSm[r * A + a] - warmMed[r]
        } }
        let rMin = Int(0.14 * Float(R)), rMax = Int(0.94 * Float(R))
        var lacMask = [Bool](repeating: false, count: R * A)
        var spotMask = [Bool](repeating: false, count: R * A)
        for r in rMin..<rMax { for a in 0..<A {
            let i = r * A + a
            if !m.valid[i] { continue }
            if lumaRes[i] < -0.10 && warmRes[i] < 0.10 { lacMask[i] = true }
            else if warmRes[i] > 0.12 && lumaRes[i] > -0.20 { spotMask[i] = true }
        } }
        func blobs(_ mask: [Bool], minCells: Int, maxCells: Int, maxCount: Int, strength: (Int) -> Float) -> [IrisBlob] {
            var seen = [Bool](repeating: false, count: R * A)
            var out = [(cells: Int, blob: IrisBlob)]()
            for start in 0..<(R * A) where mask[start] && !seen[start] {
                var stack = [start]; seen[start] = true
                var cells = [Int]()
                while let i = stack.popLast() {
                    cells.append(i)
                    let r = i / A, a = i % A
                    for (dr, da) in [(1, 0), (-1, 0), (0, 1), (0, -1)] {
                        let nr = r + dr; if nr < 0 || nr >= R { continue }
                        let j = nr * A + (a + da + A) % A
                        if mask[j] && !seen[j] { seen[j] = true; stack.append(j) }
                    }
                }
                if cells.count < minCells || cells.count > maxCells { continue }
                let a0 = cells[0] % A
                var sumA: Float = 0, sumR: Float = 0
                var minA = 0, maxA = 0, minR = R, maxR = 0
                var cr: Float = 0, cg: Float = 0, cb: Float = 0, st: Float = 0
                for i in cells {
                    var da = i % A - a0; if da > A / 2 { da -= A }; if da < -A / 2 { da += A }
                    sumA += Float(da); sumR += Float(i / A)
                    minA = min(minA, da); maxA = max(maxA, da)
                    minR = min(minR, i / A); maxR = max(maxR, i / A)
                    let col = m.pixels[i]; cr += col.r; cg += col.g; cb += col.b; st += strength(i)
                }
                let n = Float(cells.count)
                var ang = (Float(a0) + sumA / n + 0.5) * 360 / Float(A)
                ang = ang.truncatingRemainder(dividingBy: 360); if ang < 0 { ang += 360 }
                let b = IrisBlob(angleDeg: ang, rho: (sumR / n + 0.5) / Float(R),
                                 widthDeg: Float(maxA - minA + 1) * 360 / Float(A),
                                 heightRho: Float(maxR - minR + 1) / Float(R),
                                 strength: clamp01(st / n), color: RGB(cr / n, cg / n, cb / n))
                out.append((cells.count, b))
            }
            return out.sorted { $0.cells > $1.cells }.prefix(maxCount).map { $0.blob }
        }
        let lacunae = blobs(lacMask, minCells: 14, maxCells: 1600, maxCount: 8) { clamp01(-lumaRes[$0] / 0.3) }
        let spots = blobs(spotMask, minCells: 5, maxCells: 260, maxCount: 8) { clamp01(warmRes[$0] / 0.4) }

        // ---- nerve rings (concentric dark arcs)
        var arcs = [IrisArc]()
        let angSm = boxBlur(luma, R, A, 0, 3)
        for r in Int(0.22 * Float(R))..<Int(0.92 * Float(R)) {
            var flags = [Bool](repeating: false, count: A)
            for a in 0..<A {
                var ctx: Float = 0, n: Float = 0
                for k in [-5, -4, -3, 3, 4, 5] where r + k >= 0 && r + k < R { ctx += angSm[(r + k) * A + a]; n += 1 }
                flags[a] = n > 0 && angSm[r * A + a] - ctx / n < -0.03
            }
            for run in circularRuns(flags) where run.len >= 35 {
                let cand = IrisArc(rho: (Float(r) + 0.5) / Float(R), fromDeg: Float(run.start) * 360 / Float(A),
                                   toDeg: Float(run.start + run.len) * 360 / Float(A), strength: 0.6)
                if let k = arcs.firstIndex(where: { abs($0.rho - cand.rho) < 3.5 / Float(R) && overlap($0, cand) }) {
                    if cand.toDeg - cand.fromDeg > arcs[k].toDeg - arcs[k].fromDeg { arcs[k] = cand }
                } else { arcs.append(cand) }
            }
        }
        arcs = Array(arcs.sorted { ($0.toDeg - $0.fromDeg) > ($1.toDeg - $1.fromDeg) }.prefix(5))

        // ---- fibres per petal
        var fibers = [[IrisFiber]]()
        let r0 = Int((c + 0.08) * Float(R)), r1 = Int(0.9 * Float(R))
        for p in 0..<P {
            let a0 = p * A / P - A / (2 * P), n = A / P
            var prof = [Float](repeating: 0, count: n)
            for k in 0..<n { var s: Float = 0
                for r in r0..<r1 { s += luma[r * A + ((a0 + k) % A + A) % A] }
                prof[k] = s / Float(r1 - r0) }
            let mean = prof.reduce(0, +) / Float(n)
            var sp = [Float](repeating: 0, count: n)
            for k in 0..<n {
                let l: Float = prof[max(0, k - 1)], mid: Float = prof[k], rt: Float = prof[min(n - 1, k + 1)]
                sp[k] = (l + 2 * mid + rt) / 4 - mean
            }
            var peaks = [(k: Int, v: Float)]()
            for k in 1..<(n - 1) where sp[k] > sp[k - 1] && sp[k] >= sp[k + 1] && sp[k] > 0.012 { peaks.append((k, sp[k])) }
            peaks = Array(peaks.sorted { $0.v > $1.v }.prefix(4))
            fibers.append(peaks.map { pk in
                var good = 0
                for r in r0..<r1 where luma[r * A + ((a0 + pk.k) % A + A) % A] > medians[r].luma { good += 1 }
                let frac = Float(good) / Float(r1 - r0)
                return IrisFiber(offset: (Float(pk.k) + 0.5) / Float(n) * 2 - 1, length: 0.35 + 0.6 * frac,
                                 strength: clamp01(pk.v / 0.07))
            }.sorted { $0.offset < $1.offset })
        }

        return MandalaFeatures(petals: P, pupilRatio: pupilRatio, baseColor: base, innerColor: inner,
                               outerColor: outer, limbusColor: limbus, collaretteRho: cRho, bandEdges: edges,
                               petalBands: petalBands, fibers: fibers, collaretteProfile: profile,
                               lacunae: lacunae, pigmentSpots: spots, nerveRings: arcs)
    }

    private static func overlap(_ a: IrisArc, _ b: IrisArc) -> Bool {
        max(a.fromDeg, b.fromDeg) < min(a.toDeg, b.toDeg) - 0.5 * min(a.toDeg - a.fromDeg, b.toDeg - b.fromDeg)
    }

    /// Circular runs of `true`; `start` may be negative-free (0..<n), `len` may wrap past the end.
    static func circularRuns(_ f: [Bool]) -> [(start: Int, len: Int)] {
        let n = f.count
        guard let s0 = f.firstIndex(of: false) else { return [(0, n)] }
        var out = [(Int, Int)](), i = 0
        while i < n {
            if f[(s0 + i) % n] {
                var l = 0
                while i + l < n, f[(s0 + i + l) % n] { l += 1 }
                out.append(((s0 + i) % n, l)); i += l
            } else { i += 1 }
        }
        return out
    }

    static func circularMedian(_ v: [Float], window: Int) -> [Float] {
        let n = v.count, h = window / 2
        return (0..<n).map { i in median((-h...h).map { v[(i + $0 + n) % n] }) }
    }

    /// Box blur on the (ring, angle) grid: `rr` rings, `ra` columns radius; angle wraps around.
    static func boxBlur(_ v: [Float], _ R: Int, _ A: Int, _ rr: Int, _ ra: Int) -> [Float] {
        var out = [Float](repeating: 0, count: v.count)
        for r in 0..<R { for a in 0..<A {
            var s: Float = 0, n: Float = 0
            for dr in -rr...rr { let y = r + dr; if y < 0 || y >= R { continue }
                for da in -ra...ra { s += v[y * A + (a + da + A) % A]; n += 1 } }
            out[r * A + a] = s / n
        } }
        return out
    }
}
