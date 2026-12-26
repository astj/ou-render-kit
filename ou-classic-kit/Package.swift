// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "ou-classic-kit",
    products: [
        .library(name: "COuWavtool", targets: ["COuWavtool"]),
        // Under the Apache License 2.0, so that it can be left out.
        .library(name: "COuHifisampler", targets: ["COuHifisampler"]),
    ],
    targets: [
        .target(name: "COuWavtool", cxxSettings: [.headerSearchPath("../Shared")]),
        .target(name: "COuHifisampler", exclude: ["LICENSE"], cxxSettings: [.headerSearchPath("../Shared")]),
        .testTarget(name: "OuWavtoolTests", dependencies: ["COuWavtool"], resources: [.copy("Fixtures")]),
        .testTarget(name: "OuHifisamplerTests", dependencies: ["COuHifisampler"], resources: [.copy("Fixtures")]),
    ],
    cxxLanguageStandard: .cxx17
)
