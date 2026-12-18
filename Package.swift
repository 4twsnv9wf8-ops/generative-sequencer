// swift-tools-version:5.10
// Numerus, the Apple layer (docs/APPLE.md): the C++ core, GenSeqKit (CoreMIDI and the real-time thread) and a
// command-line player for the Mac. The iPad app (apple/App) depends on GenSeqKit.
import PackageDescription

let package = Package(
    name: "Numerus",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "GenSeqKit", targets: ["GenSeqKit"]),
        .executable(name: "numerus-play", targets: ["numerus-play"]),
    ],
    targets: [
        .target(
            name: "GenSeqCore",
            path: "core",
            sources: ["src"],
            publicHeadersPath: "include",
            cxxSettings: [.unsafeFlags(["-fno-exceptions", "-fno-rtti"])]
        ),
        .target(name: "GenSeqKit", dependencies: ["GenSeqCore"], path: "apple/GenSeqKit"),
        .executableTarget(name: "numerus-play", dependencies: ["GenSeqKit"], path: "apple/numerus-play"),
        .testTarget(name: "GenSeqKitTests", dependencies: ["GenSeqKit", "GenSeqCore"], path: "apple/GenSeqKitTests"),
    ],
    cxxLanguageStandard: .cxx20
)
