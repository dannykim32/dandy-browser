// SPDX-License-Identifier: MPL-2.0
// Regenerate the checked-in artwork with "swift render.swift" in this directory.
import AppKit

func raster(_ name: String, _ w: Int, _ h: Int, draw: (CGRect) -> Void) throws {
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    defer { NSGraphicsContext.restoreGraphicsState() }
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
    NSGraphicsContext.current!.imageInterpolation = .high
    draw(CGRect(x: 0, y: 0, width: w, height: h))
    try bitmap.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: name + ".png"))
}

let mark = NSImage(contentsOfFile: "dandy.svg")!
let small = NSImage(contentsOfFile: "dandy-small.svg")!
// The build passes a temporary asset catalog. Only a manual run without
// arguments writes the browser resources beside the SVGs.
if CommandLine.arguments.count == 2 {
    for size in [16, 32, 64, 128, 256, 512, 1024] {
        try raster("\(CommandLine.arguments[1])/app-\(size)", size, size) { rect in
            let inset = (rect.width * 0.09765625).rounded()
            (size <= 32 ? small : mark).draw(in: rect.insetBy(dx: inset, dy: inset))
        }
    }
    exit(0)
}

for size in [16, 24, 32, 64, 128, 256] {
    try raster("dandy-\(size)", size, size) { rect in
        (size <= 32 ? small : mark).draw(in: rect)
    }
}
for scale in [1, 2] {
    for light in [false, true] {
        let color = light ? NSColor(srgbRed: 0.90, green: 0.98, blue: 0.91, alpha: 1)
                          : NSColor(srgbRed: 0.08, green: 0.17, blue: 0.15, alpha: 1)
        try raster("wordmark-\(light ? "light" : "dark")-\(scale)x", 97 * scale, 22 * scale) { rect in
            let unit = CGFloat(scale)
            small.draw(in: CGRect(x: 0, y: 0, width: rect.height, height: rect.height))
            ("Dandy" as NSString).draw(at: CGPoint(x: 28 * unit, y: unit), withAttributes: [
                .foregroundColor: color, .font: NSFont.systemFont(ofSize: 17 * unit, weight: .semibold)
            ])
        }
    }
}
// Monochrome Wildflower silhouette for the macOS menu bar.
try raster("tray", 22, 22) { _ in
    let stem = NSBezierPath()
    stem.lineWidth = 1.8
    stem.lineCapStyle = .round
    stem.move(to: CGPoint(x: 7, y: 2))
    stem.curve(to: CGPoint(x: 10, y: 11), controlPoint1: CGPoint(x: 11, y: 4),
               controlPoint2: CGPoint(x: 11, y: 7))
    stem.stroke()
    let leaves = NSBezierPath()
    leaves.move(to: CGPoint(x: 10, y: 4))
    leaves.curve(to: CGPoint(x: 2, y: 9), controlPoint1: CGPoint(x: 5, y: 4),
                 controlPoint2: CGPoint(x: 5, y: 7))
    leaves.curve(to: CGPoint(x: 10, y: 4), controlPoint1: CGPoint(x: 6, y: 9),
                 controlPoint2: CGPoint(x: 8, y: 8))
    leaves.move(to: CGPoint(x: 9, y: 3))
    leaves.curve(to: CGPoint(x: 20, y: 8), controlPoint1: CGPoint(x: 12, y: 3),
                 controlPoint2: CGPoint(x: 18, y: 4))
    leaves.curve(to: CGPoint(x: 9, y: 3), controlPoint1: CGPoint(x: 14, y: 9),
                 controlPoint2: CGPoint(x: 12, y: 7))
    leaves.fill()
    let bloom = NSBezierPath()
    bloom.lineWidth = 2.45
    bloom.lineCapStyle = .round
    for (x, y) in [(3, 12), (3, 15), (5, 17), (8, 19), (11, 19), (14, 18), (16, 15)] {
        bloom.move(to: CGPoint(x: 10, y: 11))
        bloom.line(to: CGPoint(x: x, y: y))
    }
    bloom.stroke()
}
