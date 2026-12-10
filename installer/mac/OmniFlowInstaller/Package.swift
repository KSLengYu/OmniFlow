// swift-tools-version: 5.9
// Copyright (c) 2026 KSLengYu
// SPDX-License-Identifier: GPL-3.0-only
import PackageDescription

let package = Package(
    name: "OmniFlowInstaller",
    platforms: [
        .macOS(.v14)
    ],
    targets: [
        .executableTarget(
            name: "OmniFlowInstaller",
            path: "Sources/OmniFlowInstaller"
        )
    ]
)
