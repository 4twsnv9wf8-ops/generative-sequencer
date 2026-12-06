import Foundation
import CoreGraphics
import ImageIO
import UniformTypeIdentifiers

// The Numerus icon: the "trying a contour" study (melody, its proposed contour, the candidates, the play position),
// redrawn in the ink palette. Coordinates are the study's own, mapped into the icon.
struct Pal { let ground, ink, accent, line2, axis, dash: CGColor }
func rgb(_ h: UInt32, _ a: CGFloat = 1) -> CGColor {
    CGColor(red: CGFloat((h >> 16) & 255) / 255, green: CGFloat((h >> 8) & 255) / 255, blue: CGFloat(h & 255) / 255, alpha: a)
}
let light = Pal(ground: rgb(0xF8F7F2), ink: rgb(0x141414), accent: rgb(0xA43D2A), line2: rgb(0x9C9A94), axis: rgb(0x8E8C86), dash: rgb(0xBEBCB6))
let dark = Pal(ground: rgb(0x141414), ink: rgb(0xF0EEE8), accent: rgb(0xD8664B), line2: rgb(0x77756F), axis: rgb(0x8A8883), dash: rgb(0x4A4946))
let tinted = Pal(ground: rgb(0x000000), ink: rgb(0xFFFFFF), accent: rgb(0xC8C8C8), line2: rgb(0x8A8A8A), axis: rgb(0x9A9A9A), dash: rgb(0x555555))

let S: CGFloat = 1024
let k: CGFloat = 860 / 1190
func P(_ x: CGFloat, _ y: CGFloat) -> CGPoint { CGPoint(x: 82 + (x - 100) * k, y: S - (300 + (y - 180) * k)) }

func smooth(_ g: CGContext, _ pts: [CGPoint]) {
    g.move(to: pts[0])
    for i in 0..<(pts.count - 1) {
        let p0 = pts[max(0, i - 1)], p1 = pts[i], p2 = pts[i + 1], p3 = pts[min(pts.count - 1, i + 2)]
        g.addCurve(to: p2, control1: CGPoint(x: p1.x + (p2.x - p0.x) / 6, y: p1.y + (p2.y - p0.y) / 6),
                   control2: CGPoint(x: p2.x - (p3.x - p1.x) / 6, y: p2.y - (p3.y - p1.y) / 6))
    }
}
func stroke(_ g: CGContext, _ c: CGColor, _ w: CGFloat, dash: [CGFloat] = [], cap: CGLineCap = .round, _ path: (CGContext) -> Void) {
    g.setStrokeColor(c); g.setLineWidth(w); g.setLineCap(cap); g.setLineJoin(.round); g.setLineDash(phase: 0, lengths: dash)
    path(g); g.strokePath(); g.setLineDash(phase: 0, lengths: [])
}

func draw(_ g: CGContext, _ p: Pal) {
    // bar and beat lines, the axis
    for x: CGFloat in [100, 397, 695, 993, 1290] {
        stroke(g, p.dash, 3, dash: [10, 12], cap: .butt) { $0.move(to: P(x, 196)); $0.addLine(to: P(x, 800)) }
    }
    stroke(g, p.axis, 3.5, cap: .butt) { $0.move(to: P(100, 508)); $0.addLine(to: P(1290, 508)) }
    // another voice, below
    stroke(g, p.line2, 6) { smooth($0, [P(140, 747), P(380, 720), P(560, 735), P(720, 760), P(820, 765), P(1000, 745), P(1258, 688)]) }
    // the play position
    stroke(g, p.accent, 4, cap: .butt) { $0.move(to: P(713, 178)); $0.addLine(to: P(713, 806)) }
    // the contour being tried
    stroke(g, p.accent, 9) {
        smooth($0, [P(140, 681), P(300, 560), P(420, 360), P(520, 305), P(640, 350), P(760, 440), P(850, 474), P(940, 420),
                    P(1000, 330), P(1088, 270), P(1180, 340), P(1258, 460)])
    }
    // the melody: points sized by emphasis, extents for duration, the line between
    let notes: [(CGFloat, CGFloat, CGFloat, CGFloat)] = [(140, 626, 14, 243), (298, 577, 18, 368), (465, 378, 25, 568), (631, 422, 14, 712),
                                                        (806, 518, 10, 895), (972, 351, 22, 1083), (1157, 470, 14, 1246)]
    stroke(g, p.ink, 4) { c in c.move(to: P(notes[0].0, notes[0].1)); for n in notes.dropFirst() { c.addLine(to: P(n.0, n.1)) } }
    for n in notes {
        stroke(g, p.ink, 7, cap: .butt) { $0.move(to: P(n.0, n.1)); $0.addLine(to: P(n.3, n.1)) }
        let c = P(n.0, n.1), r = n.2 * k * 1.25
        g.setFillColor(p.ink); g.fillEllipse(in: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
    }
    // the candidates, outlined
    for (x, y) in [(298, 448), (631, 351), (806, 466), (1157, 407)] as [(CGFloat, CGFloat)] {
        let c = P(x, y), r: CGFloat = 18 * k * 1.15
        stroke(g, p.accent, 4.5) { $0.addEllipse(in: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)) }
    }
}

func render(_ p: Pal, _ path: String) {
    let g = CGContext(data: nil, width: Int(S), height: Int(S), bitsPerComponent: 8, bytesPerRow: 0,
                      space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    g.setFillColor(p.ground); g.fill(CGRect(x: 0, y: 0, width: S, height: S))
    draw(g, p)
    let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: path) as CFURL, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(d, g.makeImage()!, nil); CGImageDestinationFinalize(d)
}

let out = CommandLine.arguments[1]
render(light, "\(out)/icon-light.png"); render(dark, "\(out)/icon-dark.png"); render(tinted, "\(out)/icon-tinted.png")
