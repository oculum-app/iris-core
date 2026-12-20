// mandala-cli eye.ppm out.svg centerX centerY irisRadius pupilRadius [petals]
// (PPM P6 so the tool has no image-library dependency; convert a JPEG with `convert eye.jpg eye.ppm`.)
import Foundation
import IrisMandala

func readPPM(_ path: String) -> RGBAImage? {
    guard let d = FileManager.default.contents(atPath: path), d.count > 10 else { return nil }
    let bytes = [UInt8](d)
    var i = 0
    func token() -> String {
        while i < bytes.count, bytes[i] == 32 || bytes[i] == 10 || bytes[i] == 13 || bytes[i] == 9 { i += 1 }
        let s = i
        while i < bytes.count, !(bytes[i] == 32 || bytes[i] == 10 || bytes[i] == 13 || bytes[i] == 9) { i += 1 }
        return String(decoding: bytes[s..<i], as: UTF8.self)
    }
    guard token() == "P6", let w = Int(token()), let h = Int(token()), token() == "255" else { return nil }
    i += 1
    guard bytes.count - i >= w * h * 3 else { return nil }
    var rgba = [UInt8](repeating: 255, count: w * h * 4)
    for p in 0..<(w * h) { rgba[p * 4] = bytes[i + p * 3]; rgba[p * 4 + 1] = bytes[i + p * 3 + 1]; rgba[p * 4 + 2] = bytes[i + p * 3 + 2] }
    return RGBAImage(width: w, height: h, order: .rgba, data: rgba)
}

let a = CommandLine.arguments
guard a.count >= 7, let cx = Double(a[3]), let cy = Double(a[4]), let ir = Double(a[5]), let pr = Double(a[6]),
      let img = readPPM(a[1]) else {
    FileHandle.standardError.write(Data("usage: mandala-cli eye.ppm out.svg cx cy irisR pupilR [petals]\n".utf8)); exit(2)
}
let petals = a.count > 7 ? (Int(a[7]) ?? 32) : 32
do {
    let m = try Mandala(image: img, geometry: IrisGeometry(centerX: cx, centerY: cy, irisRadius: ir, pupilRadius: pr), petals: petals)
    try m.svg(size: 1024).write(toFile: a[2], atomically: true, encoding: .utf8)
    try m.featuresJSON.write(toFile: a[2] + ".features.json", atomically: true, encoding: .utf8)
    print("features \(m.featuresJSON.utf8.count) bytes, svg written")
} catch { print("error: \(error)"); exit(1) }
