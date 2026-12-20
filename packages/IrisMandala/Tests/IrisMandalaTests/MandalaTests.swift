import XCTest
@testable import IrisMandala

/// Procedural eye: brown-amber ring around a dark pupil, blue-grey iris, a dark lacuna at 3 o'clock,
/// an orange freckle at 9 o'clock, skin-coloured eyelid covering the top.
private func syntheticEye(size: Int = 600, withLid: Bool = true) -> (RGBAImage, IrisGeometry) {
    let c = Double(size) / 2, ir = 240.0, pr = 75.0
    var d = [UInt8](repeating: 255, count: size * size * 4)
    for y in 0..<size { for x in 0..<size {
        let dx = Double(x) - c, dy = Double(y) - c, r = (dx * dx + dy * dy).squareRoot()
        var col: (Double, Double, Double) = (225, 190, 170)                 // skin / sclera
        if r < ir {
            let rho = (r - pr) / (ir - pr)
            col = rho < 0.33 ? (190, 120, 50) : (100, 130, 160)
            let deg = (atan2(dx, -dy) * 180 / .pi + 360).truncatingRemainder(dividingBy: 360)
            if abs(deg - 90) < 8 && abs(rho - 0.55) < 0.07 { col = (35, 40, 50) }        // lacuna, 3 o'clock
            if abs(deg - 270) < 3 && abs(rho - 0.7) < 0.04 { col = (200, 90, 20) }       // freckle, 9 o'clock
            if withLid && dy < -ir * 0.62 { col = (225, 190, 170) }                      // eyelid
        }
        if r < pr { col = (15, 15, 20) }
        let i = (y * size + x) * 4
        d[i] = UInt8(col.0); d[i + 1] = UInt8(col.1); d[i + 2] = UInt8(col.2)
    } }
    return (RGBAImage(width: size, height: size, order: .rgba, data: d),
            IrisGeometry(centerX: c, centerY: c, irisRadius: ir, pupilRadius: pr))
}

final class MandalaTests: XCTestCase {
    func testFindsPlantedFeatures() throws {
        let (img, geo) = syntheticEye()
        let f = try MandalaGenerator().features(from: img, geometry: geo)
        XCTAssertEqual(f.petals, 32)
        XCTAssertEqual(f.collaretteRho, 0.33, accuracy: 0.06)
        XCTAssertTrue(f.lacunae.contains { abs($0.angleDeg - 90) < 8 && abs($0.rho - 0.55) < 0.1 },
                      "lacuna at 3 o'clock not found: \(f.lacunae)")
        XCTAssertTrue(f.pigmentSpots.contains { abs($0.angleDeg - 270) < 6 && abs($0.rho - 0.7) < 0.1 },
                      "freckle at 9 o'clock not found: \(f.pigmentSpots)")
        // base colour is the blue-grey of the outer iris, inner colour is amber
        XCTAssertGreaterThan(f.outerColor.b, f.outerColor.r)
        XCTAssertGreaterThan(f.innerColor.r, f.innerColor.b)
    }

    func testEyelidIsNotReportedAsFeature() throws {
        let (img, geo) = syntheticEye()
        let f = try MandalaGenerator().features(from: img, geometry: geo)
        // the lid covers roughly 300°…60° (12 o'clock); nothing may be detected there
        for b in f.lacunae + f.pigmentSpots {
            let a = b.angleDeg > 180 ? b.angleDeg - 360 : b.angleDeg
            XCTAssertFalse(abs(a) < 25 && b.rho > 0.5, "feature inside the eyelid: \(b)")
        }
        // outer petal colours at 12 o'clock must stay iris-blue, not skin
        let top = f.petalBands[0].last!
        XCTAssertGreaterThan(top.b, top.r)
    }

    func testFeaturesAreCompactAndCodable() throws {
        let (img, geo) = syntheticEye()
        let f = try MandalaGenerator().features(from: img, geometry: geo)
        let data = try JSONEncoder().encode(f)
        XCTAssertLessThan(data.count, 20_000, "features must be tiny: no photo data")
        XCTAssertEqual(try JSONDecoder().decode(MandalaFeatures.self, from: data), f)
    }

    func testSceneAndSVG() throws {
        let (img, geo) = syntheticEye()
        let gen = MandalaGenerator()
        let svg = try gen.scene(from: img, geometry: geo).svg(size: 512)
        XCTAssertTrue(svg.hasPrefix("<svg"))
        XCTAssertTrue(svg.hasSuffix("</svg>\n"))
        XCTAssertGreaterThan(svg.components(separatedBy: "<polygon").count, 32 * 8)
        XCTAssertFalse(svg.contains("nan"))
    }

    func testSameInputSameOutput() throws {
        let (img, geo) = syntheticEye()
        let gen = MandalaGenerator()
        XCTAssertEqual(try gen.scene(from: img, geometry: geo).svg(), try gen.scene(from: img, geometry: geo).svg())
    }

    func testDifferentEyesGiveDifferentMandalas() throws {
        let (a, ga) = syntheticEye()
        let (b, gb) = syntheticEye(withLid: false)
        let gen = MandalaGenerator()
        XCTAssertNotEqual(try gen.features(from: a, geometry: ga), try gen.features(from: b, geometry: gb))
    }

    func testBadGeometryThrows() {
        let (img, _) = syntheticEye()
        XCTAssertThrowsError(try MandalaGenerator().features(
            from: img, geometry: IrisGeometry(centerX: 300, centerY: 300, irisRadius: 100, pupilRadius: 95)))
    }
}
