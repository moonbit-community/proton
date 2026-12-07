name = "moonbit-community/proton_microphone"

version = "0.11.2"

import {
  "moonbit-community/proton_ffi@0.11.2",
}

readme = "README.mbt.md"

repository = "https://github.com/moonbit-community/proton/tree/main/sys/microphone"

license = "Apache-2.0"

keywords = [ "moonbit", "native", "microphone", "audio" ]

description = "Microphone capture device and session helpers."

preferred_target = "native"

source = "."

options(
  "--moonbit-unstable-prebuild": "build.mbtx",
)
