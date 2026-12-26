// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "worldline-kit",
    products: [
        .library(name: "CWorldline", targets: ["CWorldline"]),
        .library(name: "CSeparation", targets: ["CSeparation"]),
        .library(name: "CPhrase", targets: ["CPhrase"]),
    ],
    targets: [
        .target(
            name: "CWorld",
            exclude: ["LICENSE.txt"]
        ),
        .target(
            name: "CPyin",
            exclude: ["libgvps/LICENSE"],
            cSettings: [.define("FP_TYPE", to: "double"), .headerSearchPath(".")]
        ),
        .target(
            name: "CWorldline",
            dependencies: ["CWorld", "CPyin"],
            exclude: ["LICENSE.txt"],
            cxxSettings: [.define("FP_TYPE", to: "double"), .headerSearchPath(".")]
        ),
        .target(name: "CSeparation", dependencies: ["CWorld"], cxxSettings: [.headerSearchPath("../Shared")]),
        .target(name: "CPhrase", dependencies: ["CWorldline"], cxxSettings: [.headerSearchPath("../Shared")]),
        .testTarget(name: "SeparationTests", dependencies: ["CSeparation"]),
        .testTarget(name: "PhraseTests", dependencies: ["CPhrase"]),
    ],
    cxxLanguageStandard: .cxx17
)
