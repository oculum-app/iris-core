// swift-tools-version:5.9
// IrisMandala — turns an iris photo into a stylised mandala made of the eye's own colours and features.
// Pure Swift, no dependencies (no OpenCV): works on iOS, macOS and Linux (SVG output).
import PackageDescription

let package = Package(
    name: "IrisMandala",
    platforms: [.iOS(.v15), .macOS(.v12)],
    products: [
        .library(name: "IrisMandala", targets: ["IrisMandala"]),
        .executable(name: "mandala-cli", targets: ["mandala-cli"]),
    ],
    targets: [
        .target(name: "IrisMandala"),
        .executableTarget(name: "mandala-cli", dependencies: ["IrisMandala"]),
        .testTarget(name: "IrisMandalaTests", dependencies: ["IrisMandala"]),
    ]
)
