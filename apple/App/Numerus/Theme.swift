import SwiftUI

/// The two appearances of one design system (docs/DESIGN.md): the same type, proportions and layout,
/// only the palette changes.
enum Appearance: String, CaseIterable, Identifiable {
    case light, dark
    var id: String { rawValue }
    var name: String { self == .light ? "Light" : "Dark" }
}

struct Palette {
    let ground, surface, ink, quiet, rule, faint, after, track, band, accent, cells, pad: Color
    let scheme: ColorScheme

    static let light = Palette(
        ground: Color(hex: 0xEEE9DD), surface: Color(hex: 0xE2DCCD), ink: Color(hex: 0x343731), quiet: Color(hex: 0x5C6054),
        rule: Color(hex: 0xC6BFAF), faint: Color(hex: 0xDCD6C8), after: Color(hex: 0xE6E0D3), track: Color(hex: 0xA3A092),
        band: Color(hex: 0x6E7562).opacity(0.22), accent: Color(hex: 0xA44F38), cells: Color(hex: 0x6E7562), pad: Color(hex: 0x968F7D),
        scheme: .light)
    static let dark = Palette(
        ground: Color(hex: 0x2A2925), surface: Color(hex: 0x33322C), ink: Color(hex: 0xE6DFCE), quiet: Color(hex: 0xA8A291),
        rule: Color(hex: 0x4D4B42), faint: Color(hex: 0x3A3933), after: Color(hex: 0x2F2E29), track: Color(hex: 0x6A675B),
        band: Color(hex: 0xE6DFCE).opacity(0.13), accent: Color(hex: 0xC9A06A), cells: Color(hex: 0xA9AA90), pad: Color(hex: 0x8E8877),
        scheme: .dark)

    static func of(_ a: Appearance) -> Palette { a == .light ? .light : .dark }
}

private struct PaletteKey: EnvironmentKey { static let defaultValue = Palette.light }
extension EnvironmentValues {
    var palette: Palette {
        get { self[PaletteKey.self] }
        set { self[PaletteKey.self] = newValue }
    }
}

extension Color {
    init(hex: UInt32) {
        self.init(red: Double((hex >> 16) & 0xFF) / 255, green: Double((hex >> 8) & 0xFF) / 255, blue: Double(hex & 0xFF) / 255)
    }
}

/// Avenir Next for text, New York for composition titles, system monospaced digits for numbers.
enum Typeface {
    static func text(_ size: CGFloat, _ weight: Font.Weight = .regular) -> Font {
        let name = weight == .semibold || weight == .bold ? "AvenirNext-DemiBold" : (weight == .medium ? "AvenirNext-Medium" : "AvenirNext-Regular")
        return .custom(name, size: size)
    }
    static func title(_ size: CGFloat) -> Font { .system(size: size, weight: .regular, design: .serif) }
    static func number(_ size: CGFloat) -> Font { .system(size: size, weight: .regular, design: .monospaced) }
}

/// A plain text button with a fine outline: 44 points tall.
struct OutlineButtonStyle: ButtonStyle {
    @Environment(\.palette) private var c
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(Typeface.text(15))
            .foregroundStyle(c.ink)
            .padding(.horizontal, 14)
            .frame(minHeight: 44)
            .frame(maxWidth: .infinity)
            .background(configuration.isPressed ? c.faint : Color.clear)
            .overlay(Rectangle().strokeBorder(c.rule, lineWidth: 1))
            .contentShape(Rectangle())
    }
}

/// The pages are laid out for a window at least `design` points wide (a 13-inch iPad in portrait). A narrower
/// one (an 11-inch iPad or an iPad mini in portrait, Split View, a resized window) gets the same layout scaled
/// down to fit, taps included; below `least` of its size, it scrolls sideways instead of shrinking further.
struct FitWidth<Content: View>: View {
    var design: CGFloat = 1024
    var least: CGFloat = 0.6
    @ViewBuilder var content: Content

    var body: some View {
        GeometryReader { g in
            let w = g.size.width, h = g.size.height
            if w >= design - 0.5 {
                content.frame(width: w, height: h)
            } else {
                let s = max(least, w / design)
                let shown = design * s
                ScrollView(.horizontal, showsIndicators: shown > w + 1) {
                    content
                        .frame(width: design, height: h / s)
                        .scaleEffect(s, anchor: .topLeading)
                        .frame(width: shown, height: h, alignment: .topLeading)
                }
                .scrollDisabled(shown <= w + 1)
            }
        }
    }
}
