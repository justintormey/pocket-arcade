// Draws the app icon: swift icon.swift   (writes App/Assets.xcassets/AppIcon.appiconset/icon.png)
import AppKit
let n = 1024
let c = CGContext(data: nil, width: n, height: n, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                  bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
func rgb(_ r: Double, _ g: Double, _ b: Double) -> CGColor { CGColor(srgbRed: r, green: g, blue: b, alpha: 1) }
let ink = rgb(0.04, 0.12, 0.14), sun = rgb(1, 0.80, 0.28), coral = rgb(1, 0.48, 0.38), mint = rgb(0.55, 0.90, 0.75)
c.drawLinearGradient(CGGradient(colorsSpace: nil, colors: [rgb(0.07, 0.20, 0.24), rgb(0.13, 0.42, 0.44)] as CFArray, locations: nil)!,
                     start: .zero, end: CGPoint(x: 0, y: n), options: [])
func block(_ x: Double, _ y: Double, _ w: Double, _ color: CGColor) {
    c.setFillColor(color)
    c.addPath(CGPath(roundedRect: CGRect(x: x, y: y, width: w, height: w), cornerWidth: w * 0.28, cornerHeight: w * 0.28, transform: nil)); c.fillPath()
}
// the round pad
c.setFillColor(sun); c.fillEllipse(in: CGRect(x: 130, y: 130, width: 560, height: 560))
c.setStrokeColor(ink); c.setLineWidth(46); c.setLineCap(.round); c.setLineJoin(.round)
for i in 0..<4 {
    c.saveGState(); c.translateBy(x: 410, y: 410); c.rotate(by: Double(i) * .pi / 2)
    c.move(to: CGPoint(x: -62, y: 160)); c.addLine(to: CGPoint(x: 0, y: 216)); c.addLine(to: CGPoint(x: 62, y: 160)); c.strokePath()
    c.restoreGState()
}
c.setFillColor(ink); c.fillEllipse(in: CGRect(x: 330, y: 330, width: 160, height: 160))
// two buttons
block(690, 690, 210, coral); block(740, 430, 160, mint)
let out = URL(fileURLWithPath: CommandLine.arguments[0]).deletingLastPathComponent().appendingPathComponent("App/Assets.xcassets/AppIcon.appiconset/icon.png")
try! NSBitmapImageRep(cgImage: c.makeImage()!).representation(using: .png, properties: [:])!.write(to: out)
