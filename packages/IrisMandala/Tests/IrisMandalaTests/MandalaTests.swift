import XCTest
@testable import IrisMandala

/// Procedural eye: amber ring, blue-grey iris, dark lacuna at 3 o'clock, orange freckle at 9 o'clock,
/// skin-coloured eyelid over the top. (The algorithm itself is tested in Tests/cpp; these test the Swift API.)
private func syntheticEye(size: Int = 600, withLid: Bool = true) -> (RGBAImage, IrisGeometry) {
    let c = Double(size) / 2, ir = 240.0, pr = 75.0
    var d = [UInt8](repeating: 255, count: size * size * 4)
    for y in 0..<size { for x in 0..<size {
        let dx = Double(x) - c, dy = Double(y) - c, r = (dx * dx + dy * dy).squareRoot()
        var col: (Double, Double, Double) = (225, 190, 170)
        if r < ir {
            let rho = (r - pr) / (ir - pr)
            col = rho < 0.33 ? (190, 120, 50) : (100, 130, 160)
            let deg = (atan2(dx, -dy) * 180 / .pi + 360).truncatingRemainder(dividingBy: 360)
            if abs(deg - 90) < 8 && abs(rho - 0.55) < 0.07 { col = (35, 40, 50) }
            if abs(deg - 270) < 3 && abs(rho - 0.7) < 0.04 { col = (200, 90, 20) }
            if withLid && dy < -ir * 0.62 { col = (225, 190, 170) }
        }
        if r < pr { col = (15, 15, 20) }
        let i = (y * size + x) * 4
        d[i] = UInt8(col.0); d[i + 1] = UInt8(col.1); d[i + 2] = UInt8(col.2)
    } }
    return (RGBAImage(width: size, height: size, order: .rgba, data: d),
            IrisGeometry(centerX: c, centerY: c, irisRadius: ir, pupilRadius: pr))
}

private func parse(_ json: String) -> [String: Any] {
    (try? JSONSerialization.jsonObject(with: Data(json.utf8)) as? [String: Any]) ?? [:]
}

final class MandalaTests: XCTestCase {
    func testFindsPlantedFeatures() throws {
        let (img, geo) = syntheticEye()
        let f = parse(try Mandala(image: img, geometry: geo).featuresJSON)
        let lac = (f["lacunae"] as? [[Double]]) ?? []
        XCTAssertTrue(lac.contains { abs($0[0] - 90) < 8 && abs($0[1] - 0.55) < 0.1 }, "lacuna at 3 o'clock: \(lac)")
        let spots = (f["pigment_spots"] as? [[Double]]) ?? []
        XCTAssertTrue(spots.contains { abs($0[0] - 270) < 6 && abs($0[1] - 0.7) < 0.1 }, "freckle at 9 o'clock: \(spots)")
        XCTAssertEqual(f["collarette_rho"] as? Double ?? 0, 0.33, accuracy: 0.06)
    }

    func testFeaturesAreCompactAndRoundTrip() throws {
        let (img, geo) = syntheticEye()
        let m = try Mandala(image: img, geometry: geo)
        XCTAssertLessThan(m.featuresJSON.utf8.count, 20_000, "features must be tiny: no photo data")
        let again = try Mandala(featuresJSON: m.featuresJSON)
        XCTAssertEqual(m.svg(size: 512), again.svg(size: 512))
    }

    func testSVGAndRaster() throws {
        let (img, geo) = syntheticEye()
        let m = try Mandala(image: img, geometry: geo)
        let svg = m.svg(size: 512)
        XCTAssertTrue(svg.hasPrefix("<svg"))
        XCTAssertGreaterThan(svg.components(separatedBy: "<polygon").count, 32 * 8)
        let px = try m.rgba(size: 256)
        XCTAssertEqual(px.count, 256 * 256 * 4)
        XCTAssertLessThan(px[(128 * 256 + 128) * 4], 40)                 // dark pupil in the middle
        XCTAssertEqual(try m.rgba(size: 256, transparent: true)[3], 0)   // transparent corner
    }

    func testDeterministicAndDifferentEyesDiffer() throws {
        let (a, ga) = syntheticEye(), (b, gb) = syntheticEye(withLid: false)
        XCTAssertEqual(try Mandala(image: a, geometry: ga).featuresJSON, try Mandala(image: a, geometry: ga).featuresJSON)
        XCTAssertNotEqual(try Mandala(image: a, geometry: ga).featuresJSON, try Mandala(image: b, geometry: gb).featuresJSON)
    }

    func testErrors() {
        let (img, _) = syntheticEye()
        XCTAssertThrowsError(try Mandala(image: img, geometry: IrisGeometry(centerX: 300, centerY: 300, irisRadius: 100, pupilRadius: 95))) {
            XCTAssertEqual($0 as? MandalaError, .badGeometry) }
        XCTAssertThrowsError(try Mandala(featuresJSON: "nope")) { XCTAssertEqual($0 as? MandalaError, .badFeatures) }
    }
}
