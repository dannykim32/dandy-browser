// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
// Approximate the regular sidebar text budget on macOS, in points.
import AppKit
let labels = try JSONDecoder().decode([String].self, from: FileHandle.standardInput.readDataToEndOfFile())
let font = NSFont.systemFont(ofSize: 14)
func width(_ text: String) -> CGFloat {
    return (text as NSString).size(withAttributes: [.font: font]).width
}
let budget: CGFloat = 160
let prefixes = labels.map { text -> String in
    if width(text) <= budget { return text }
    var visible = ""
    for character in text {
        let next = visible + String(character)
        if width(next + "…") > budget { break }
        visible = next
    }
    return visible
}
FileHandle.standardOutput.write(try JSONEncoder().encode(prefixes))
