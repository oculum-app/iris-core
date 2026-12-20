// swift-tools-version:5.9
// IrisMandala — turns an iris photo into a stylised mandala made of the eye's own colours and features.
// The algorithm lives in the shared C++ core (Sources/CIrisMandala, no OpenCV) that Android uses too;
// this package is the Swift API around it.
import PackageDescription

let package = Package(
    name: "IrisMandala",
    platforms: [.iOS(.v15), .macOS(.v12)],
    products: [
        .library(name: "IrisMandala", targets: ["IrisMandala"]),
        .executable(name: "mandala-cli", targets: ["mandala-cli"]),
    ],
    targets: [
        .target(
            name: "CIrisMandala",
            path: "Sources/CIrisMandala",
            exclude: ["CMakeLists.txt"],
            sources: ["src"],
            publicHeadersPath: "include",
            cxxSettings: [.headerSearchPath("src")]
        ),
        .target(name: "IrisMandala", dependencies: ["CIrisMandala"]),
        .executableTarget(name: "mandala-cli", dependencies: ["IrisMandala"]),
        .testTarget(name: "IrisMandalaTests", dependencies: ["IrisMandala"]),
    ],
    cxxLanguageStandard: .cxx17
)
