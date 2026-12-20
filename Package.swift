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
            exclude: ["cli", "CMakeLists.txt", "mandala/CMakeLists.txt", "mandala/tests", "mandala/README.md", "mandala/docs"],
            sources: ["src", "mandala"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("src"), .headerSearchPath("mandala")],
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
        .binaryTarget(name: "opencv2", path: "Frameworks/opencv2.xcframework"),
    ],
    cxxLanguageStandard: .cxx17
)
