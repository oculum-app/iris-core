// IrisCore — Swift API of the on-device iris pipeline.
// Thin wrapper over the C API in core/include/iris/iris_passport.h (Swift Package target IrisCoreC).
import CoreGraphics
import CoreVideo
import Foundation
import IrisCoreC

public enum IrisEye: Int32 { case left = 0, right = 1 }

public struct IrisFrameReport {
    public let accepted: Bool
    public let hints: Set<String>   // "closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found"
    public let irisCenter: CGPoint  // for the green circle overlay, in frame pixels
    public let irisRadius: CGFloat
    public let irisDiameterPx: Float
    public let sharpness: Float
    public let level: Int           // 0 none, 1 color_only, 2 basic, 3 detailed
}

/// One analysis (both eyes, several frames each). Use from one queue at a time.
public final class IrisAnalyzer {
    private let session: OpaquePointer

    public static var version: String { String(cString: iris_version()) }

    public init() {
        guard let s = iris_session_create() else { fatalError("iris_session_create failed") }
        session = s
    }

    deinit { iris_session_destroy(session) }

    public func reset() { iris_session_reset(session) }

    /// - pixelBuffer: a camera frame in kCVPixelFormatType_32BGRA
    ///   (AVCaptureVideoDataOutput.videoSettings or AVCapturePhoto.pixelBuffer).
    /// - landmarks: MediaPipe points in pixels: 5 iris points (468…472 or 473…477), optionally
    ///   followed by 16 eyelid points. Pass nil for macro close-ups without a face.
    /// - mirrored: true for the front (selfie) camera.
    @discardableResult
    public func addFrame(_ pixelBuffer: CVPixelBuffer, eye: IrisEye,
                         landmarks: [CGPoint]? = nil, mirrored: Bool = false) throws -> IrisFrameReport {
        precondition(CVPixelBufferGetPixelFormatType(pixelBuffer) == kCVPixelFormatType_32BGRA,
                     "use kCVPixelFormatType_32BGRA")
        CVPixelBufferLockBaseAddress(pixelBuffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pixelBuffer, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(pixelBuffer) else { throw IrisError.noPixels }

        var img = IrisImage(data: base.assumingMemoryBound(to: UInt8.self),
                            width: Int32(CVPixelBufferGetWidth(pixelBuffer)),
                            height: Int32(CVPixelBufferGetHeight(pixelBuffer)),
                            row_stride: Int32(CVPixelBufferGetBytesPerRow(pixelBuffer)),
                            format: Int32(IRIS_FMT_BGRA.rawValue))
        var result = IrisFrameResult()
        var rc: Int32
        if let pts = landmarks, pts.count >= 5 {
            var lm = IrisLandmarks()
            withUnsafeMutableBytes(of: &lm.iris_xy) { raw in
                let f = raw.bindMemory(to: Float.self)
                for i in 0..<5 { f[2 * i] = Float(pts[i].x); f[2 * i + 1] = Float(pts[i].y) }
            }
            if pts.count >= 21 {
                withUnsafeMutableBytes(of: &lm.eyelid_xy) { raw in
                    let f = raw.bindMemory(to: Float.self)
                    for i in 0..<16 { f[2 * i] = Float(pts[5 + i].x); f[2 * i + 1] = Float(pts[5 + i].y) }
                }
                lm.eyelid_count = 16
            }
            rc = iris_session_add_frame(session, &img, eye.rawValue, &lm, mirrored ? 1 : 0, &result)
        } else {
            rc = iris_session_add_frame(session, &img, eye.rawValue, nil, mirrored ? 1 : 0, &result)
        }
        if rc != 0 { throw IrisError.native(String(cString: iris_last_error(session))) }

        let names = ["closer", "hold_still", "less_light", "open_eye_wider", "iris_not_found"]
        let hints = Set(names.enumerated().filter { Int(result.hints) & (1 << $0.offset) != 0 }.map { $0.element })
        return IrisFrameReport(accepted: result.accepted != 0, hints: hints,
                               irisCenter: CGPoint(x: CGFloat(result.iris_cx), y: CGFloat(result.iris_cy)),
                               irisRadius: CGFloat(result.iris_r), irisDiameterPx: result.iris_diameter_px,
                               sharpness: result.sharpness, level: Int(result.level))
    }

    /// iris-passport/1 JSON — the only thing that is sent to the server.
    public func buildPassport() -> String { String(cString: iris_session_build_passport(session)) }
}

public enum IrisError: Error { case noPixels, native(String) }

/// MediaPipe landmark indices to pass into `addFrame(landmarks:)` (iris first, then eyelid).
public enum IrisLandmarkIndices {
    public static let right = [468, 469, 470, 471, 472, 33, 246, 161, 160, 159, 158, 157, 173, 133, 155, 154, 153, 145, 144, 163, 7]
    public static let left = [473, 474, 475, 476, 477, 263, 466, 388, 387, 386, 385, 384, 398, 362, 382, 381, 380, 374, 373, 390, 249]
}
