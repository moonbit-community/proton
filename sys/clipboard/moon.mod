name = "moonbit-community/proton_clipboard"

version = "0.11.4"

import {
}

readme = "README.mbt.md"

repository = "https://github.com/moonbit-community/proton/tree/main/sys/clipboard"

license = "Apache-2.0"

keywords = [ "desktop", "clipboard", "native", "windows", "macos", "linux" ]

description = "Cross-platform native clipboard helpers for MoonBit."

warnings = ""

preferred_target = "native"

supported_targets = "+native"

source = "."

options(
  "--moonbit-unstable-prebuild": "build.mbtx",
)
