// swift-tools-version:5.10
// The Apple layer (docs/APPLE.md): the C++ core, GenSeqKit (CoreMIDI and the real-time thread) and a
// command-line player for the Mac. The iPad app (apple/App) depends on GenSeqKit.
import PackageDescription

let package = Package(
    name: "GenSeq",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "GenSeqKit", targets: ["GenSeqKit"]),
        .executable(name: "genseq-play", targets: ["genseq-play"]),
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
        .executableTarget(name: "genseq-play", dependencies: ["GenSeqKit"], path: "apple/genseq-play"),
    ],
    cxxLanguageStandard: .cxx20
)
