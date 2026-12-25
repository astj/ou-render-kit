// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "worldline-kit",
    products: [
        .library(name: "CWorldline", targets: ["CWorldline"]),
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
    ],
    cxxLanguageStandard: .cxx17
)
