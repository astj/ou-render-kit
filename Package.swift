// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "ou-classic-kit",
    products: [
        .library(name: "COuWavtool", targets: ["COuWavtool"]),
    ],
    targets: [
        .target(name: "COuWavtool"),
        .testTarget(name: "OuWavtoolTests", dependencies: ["COuWavtool"], resources: [.copy("Fixtures")]),
    ],
    cxxLanguageStandard: .cxx17
)
