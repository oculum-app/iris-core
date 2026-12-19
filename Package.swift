// swift-tools-version:5.9
// IrisCore — on-device iris analysis: camera frames -> iris-passport/1 JSON.
//
// Before the first build run:  ./scripts/build_opencv_xcframework.sh
// (creates Frameworks/opencv2.xcframework with only the OpenCV modules the core needs).
import PackageDescription

let package = Package(
    name: "IrisCore",
    platforms: [.iOS(.v15)],
    products: [
        .library(name: "IrisCore", targets: ["IrisCore"]),
    ],
    targets: [
        // Shared C++ core (also used by Android). Exposes the plain C API iris_passport.h.
        .target(
            name: "IrisCoreC",
            dependencies: ["opencv2"],
            path: "core",
            exclude: ["cli", "CMakeLists.txt"],
            sources: ["src"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("src")],
            linkerSettings: [
                .linkedFramework("Accelerate"),
                .linkedLibrary("c++"),
            ]
        ),
        // Swift API: IrisAnalyzer
        .target(
            name: "IrisCore",
            dependencies: ["IrisCoreC"],
            path: "Sources/IrisCore"
        ),
        .binaryTarget(name: "opencv2", url: "https://github.com/oculum-app/iris-core/releases/download/v1.0.1/opencv2.xcframework.zip", checksum: "381931ff025fbb458772d41609e6b0d70d5faf941813bf9f5cf8276185b050f1"),
    ],
    cxxLanguageStandard: .cxx17
)
