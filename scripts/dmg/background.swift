// SPDX-License-Identifier: MPL-2.0
// The application and destination are real Finder items, never part of the artwork.
import AppKit

func color(_ rgb: Int) -> NSColor {
    NSColor(srgbRed: CGFloat(rgb >> 16) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
            blue: CGFloat(rgb & 255) / 255, alpha: 1)
}

func render(scale: Int, path: String) throws {
    let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 640 * scale,
        pixelsHigh: 352 * scale, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
        isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: image)
    let context = NSGraphicsContext.current!.cgContext
    context.scaleBy(x: CGFloat(scale), y: CGFloat(scale))
    let bounds = NSRect(x: 0, y: 0, width: 640, height: 352)
    NSGradient(starting: color(0xd9efe4), ending: color(0xfff8e7))!.draw(in: bounds, angle: 32)
    let ink = color(0x153f34)
    func title(_ text: String, _ y: CGFloat, _ size: CGFloat, _ weight: NSFont.Weight, _ fg: NSColor) {
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: size, weight: weight), .foregroundColor: fg]
        let x = (640 - text.size(withAttributes: attrs).width) / 2
        text.draw(at: NSPoint(x: x.rounded(), y: y), withAttributes: attrs)
    }
    title("Install Dandy", 275, 30, .bold, ink)
    title("Drag Dandy into the Applications folder.", 244, 16, .regular, color(0x34594d))
    // The icon centers in Finder are at (161, 198) and (479, 198) from the top.
    let arrow = NSBezierPath()
    arrow.lineWidth = 4
    arrow.lineCapStyle = .round
    arrow.lineJoinStyle = .round
    arrow.move(to: NSPoint(x: 279, y: 154))
    arrow.line(to: NSPoint(x: 361, y: 154))
    arrow.move(to: NSPoint(x: 345, y: 170))
    arrow.line(to: NSPoint(x: 361, y: 154))
    arrow.line(to: NSPoint(x: 345, y: 138))
    ink.setStroke()
    arrow.stroke()
    NSGraphicsContext.restoreGraphicsState()
    try image.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: path))
}

try render(scale: 1, path: "Install.png")
try render(scale: 2, path: "Install@2x.png")
