// swift-tools-version:5.9
import PackageDescription

let package = Package(
    name: "EosKit",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "EosKit", targets: ["EosKit"]),
    ],
    targets: [
        .target(name: "EosKit"),
        .testTarget(name: "EosKitTests", dependencies: ["EosKit"]),
    ]
)
