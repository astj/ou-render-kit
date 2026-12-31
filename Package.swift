// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "ou-render-kit",
    products: [
        .library(name: "COuWavtool", targets: ["COuWavtool"]),
        .library(name: "COuHifisampler", targets: ["COuHifisampler"]),
        .library(name: "CWorldline", targets: ["CWorldline"]),
        .library(name: "CSeparation", targets: ["CSeparation"]),
        .library(name: "CPhrase", targets: ["CPhrase"]),
    ],
    targets: [
        .target(name: "COuWavtool", path: "OpenUtau/COuWavtool", cxxSettings: [.headerSearchPath("../../Sources/Shared")]),
        .target(name: "COuGlottal", path: "OpenUtau/COuGlottal", cxxSettings: [.headerSearchPath("../../Sources/Shared")]),
        .target(name: "COuHifisampler", dependencies: ["COuGlottal"], path: "Hifisampler/COuHifisampler", cxxSettings: [.headerSearchPath("../../Sources/Shared")]),
        .target(
            name: "CWorld",
            path: "Vendor/WORLD",
            exclude: ["LICENSE.txt"]
        ),
        .target(
            name: "CPyin",
            path: "Vendor/libpyin",
            exclude: ["libgvps/LICENSE"],
            cSettings: [.define("FP_TYPE", to: "double"), .headerSearchPath(".")]
        ),
        .target(
            name: "CWorldline",
            dependencies: ["CWorld", "CPyin"],
            path: "OpenUtau/CWorldline",
            cxxSettings: [.define("FP_TYPE", to: "double"), .headerSearchPath(".")]
        ),
        .target(name: "CSeparation", dependencies: ["CWorld"], path: "OpenUtau/CSeparation", cxxSettings: [.headerSearchPath("../../Sources/Shared")]),
        .target(name: "CPhrase", dependencies: ["CWorldline", "CWorld", "COuGlottal"], path: "OpenUtau/CPhrase", cxxSettings: [.headerSearchPath("../../Sources/Shared")]),
        .testTarget(name: "OuWavtoolTests", dependencies: ["COuWavtool"], resources: [.copy("Fixtures")]),
        .testTarget(name: "OuHifisamplerTests", dependencies: ["COuHifisampler"], path: "Hifisampler/Tests/OuHifisamplerTests", resources: [.copy("Fixtures")]),
        .testTarget(name: "SeparationTests", dependencies: ["CSeparation"]),
        .testTarget(name: "PhraseTests", dependencies: ["CPhrase", "CWorldline"]),
    ],
    cxxLanguageStandard: .cxx17
)
