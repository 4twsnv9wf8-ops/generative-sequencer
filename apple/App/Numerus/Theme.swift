import SwiftUI

/// The two appearances of one design system (docs/DESIGN.md): the same type, proportions and layout,
/// only the palette changes.
enum Appearance: String, CaseIterable, Identifiable {
    case light, dark
    var id: String { rawValue }
    var name: String { self == .light ? "Paper" : "Studio" }
}

struct Palette {
    let ground, surface, ink, quiet, rule, faint, after, track, band, accent, cells, pad: Color
    let scheme: ColorScheme

    static let light = Palette(
        ground: Color(hex: 0xEAE6D9), surface: Color(hex: 0xDFDACB), ink: Color(hex: 0x30352F), quiet: Color(hex: 0x5C6156),
        rule: Color(hex: 0xC4BEAE), faint: Color(hex: 0xDAD5C7), after: Color(hex: 0xE3DED1), track: Color(hex: 0xA3A092),
        band: Color(hex: 0x75816C).opacity(0.22), accent: Color(hex: 0xA34D38), cells: Color(hex: 0x75816C), pad: Color(hex: 0x968F7D),
        scheme: .light)
    static let dark = Palette(
        ground: Color(hex: 0x282D29), surface: Color(hex: 0x313731), ink: Color(hex: 0xE8E3D5), quiet: Color(hex: 0xA6AA9C),
        rule: Color(hex: 0x4A5148), faint: Color(hex: 0x363C36), after: Color(hex: 0x2C322D), track: Color(hex: 0x697063),
        band: Color(hex: 0xE8E3D5).opacity(0.13), accent: Color(hex: 0xD38B70), cells: Color(hex: 0xA2B399), pad: Color(hex: 0x8E8F80),
        scheme: .dark)

    static func of(_ a: Appearance) -> Palette { a == .light ? .light : .dark }

    /// The ink shell (docs/UNIFIED.md): near-white paper and rich black, restrained greys, vermilion only for
    /// active intervention; inverted, the same page in light ink on a black field.
    static let inkLight = Palette(
        ground: Color(hex: 0xF8F7F2), surface: Color(hex: 0xEEEDE7), ink: Color(hex: 0x141414), quiet: Color(hex: 0x656460),
        rule: Color(hex: 0xCBC9C3), faint: Color(hex: 0xE9E8E2), after: Color(hex: 0xF1F0EA), track: Color(hex: 0xA9A7A1),
        band: Color(hex: 0x141414).opacity(0.07), accent: Color(hex: 0xA43D2A), cells: Color(hex: 0x6E6D69), pad: Color(hex: 0x8E8C86),
        scheme: .light)
    static let inkDark = Palette(
        ground: Color(hex: 0x141414), surface: Color(hex: 0x1F1F1E), ink: Color(hex: 0xF0EEE8), quiet: Color(hex: 0x9C9A94),
        rule: Color(hex: 0x3B3A37), faint: Color(hex: 0x262625), after: Color(hex: 0x1A1A19), track: Color(hex: 0x6A6964),
        band: Color(hex: 0xF0EEE8).opacity(0.09), accent: Color(hex: 0xD8664B), cells: Color(hex: 0xA3A19B), pad: Color(hex: 0x77756F),
        scheme: .dark)
    static func ink(_ a: Appearance) -> Palette { a == .light ? .inkLight : .inkDark }
}

private struct InkShellKey: EnvironmentKey { static let defaultValue = true }   // every page is drawn in ink
extension EnvironmentValues {
    /// True inside the ink shell: chips become words with a rule under the chosen one, outlined buttons plain words.
    var inkShell: Bool {
        get { self[InkShellKey.self] }
        set { self[InkShellKey.self] = newValue }
    }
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

/// Avenir Next for text, New York for composition titles, system monospaced digits for numbers. In the ink shell
/// (docs/UNIFIED.md, typography): one restrained sans in two weights, regular and medium, its figures tabular —
/// a disciplined counterpoint to the organic ink. Helvetica Neue for now, standing in for the face to be chosen
/// (ABC Diatype preferred); `inkFace` is the one place to change it. Notation keeps Bravura.
enum Typeface {
    /// Set by the root view for the page it is showing: true on the Compose page in the ink shell.
    static var ink = false
    static let inkFace = (regular: "HelveticaNeue", medium: "HelveticaNeue-Medium")

    static func text(_ size: CGFloat, _ weight: Font.Weight = .regular) -> Font {
        if ink { return .custom(weight == .regular || weight == .light ? inkFace.regular : inkFace.medium, size: size).monospacedDigit() }
        let name = weight == .semibold || weight == .bold ? "AvenirNext-DemiBold" : (weight == .medium ? "AvenirNext-Medium" : "AvenirNext-Regular")
        return .custom(name, size: size)
    }
    static func title(_ size: CGFloat) -> Font { ink ? .custom(inkFace.regular, size: size).monospacedDigit() : .system(size: size, weight: .regular, design: .serif) }
    static func number(_ size: CGFloat) -> Font { ink ? .custom(inkFace.regular, size: size).monospacedDigit() : .system(size: size, weight: .regular, design: .monospaced) }
    /// Tracking for large titles in the ink shell: tight, optical.
    static func tight(_ size: CGFloat) -> CGFloat { ink ? -size * 0.022 : 0 }
}

/// A plain text button with a fine outline: 44 points tall.
struct OutlineButtonStyle: ButtonStyle {
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    func makeBody(configuration: Configuration) -> some View {
        if ink {
            configuration.label
                .font(Typeface.text(15, .medium))
                .foregroundStyle(c.ink)
                .padding(.horizontal, 6)
                .frame(minHeight: 44)
                .frame(maxWidth: .infinity)
                .background(configuration.isPressed ? c.faint : Color.clear)
                .contentShape(Rectangle())
        } else {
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
}

/// How much FitWidth has scaled the page down (1: not at all). A touch target that must stay 44 points on the
/// glass is laid out at 44 / fitScale.
private struct FitScaleKey: EnvironmentKey { static let defaultValue: CGFloat = 1 }
extension EnvironmentValues {
    var fitScale: CGFloat {
        get { self[FitScaleKey.self] }
        set { self[FitScaleKey.self] = newValue }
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
                        .environment(\.fitScale, s)
                        .frame(width: design, height: h / s)
                        .scaleEffect(s, anchor: .topLeading)
                        .frame(width: shown, height: h, alignment: .topLeading)
                }
                .scrollDisabled(shown <= w + 1)
            }
        }
    }
}

/// A sheet's top line, in place of the system navigation bar: a quiet action at the left (Cancel), the sheet's
/// name, and the actions at the right in ink (the confirming one in the stronger weight), over a fine rule.
struct SheetBar: View {
    struct Action {
        let label: String
        var strong = false
        var enabled = true
        let run: () -> Void
    }
    let title: String
    var leading: [Action] = []
    var trailing: [Action] = []
    @Environment(\.palette) private var c

    var body: some View {
        VStack(spacing: 0) {
            ZStack {
                Text(title).font(Typeface.text(17, .medium)).foregroundStyle(c.ink).lineLimit(1)
                    .padding(.horizontal, 200)
                    .accessibilityAddTraits(.isHeader)
                HStack(spacing: 2) {
                    ForEach(leading.indices, id: \.self) { i in button(leading[i], quiet: true) }
                    Spacer(minLength: 0)
                    ForEach(trailing.indices, id: \.self) { i in button(trailing[i], quiet: false) }
                }
            }
            .padding(.horizontal, 12)
            .frame(height: 56)
            Rectangle().fill(c.rule).frame(height: 1)
        }
        .background(c.ground)
    }

    private func button(_ a: Action, quiet: Bool) -> some View {
        Button(action: a.run) {
            Text(a.label).font(Typeface.text(16, a.strong ? .semibold : .medium))
                .foregroundStyle(quiet ? c.quiet : c.ink)
                .padding(.horizontal, 12).frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!a.enabled)
        .opacity(a.enabled ? 1 : 0.4)
    }
}

/// In place of the system's alerts and confirmation dialogs: a short sheet in the design. The question in the title
/// type, what it means, an optional name to type, and the choices as outlined buttons (one that removes something
/// in the accent). Cancel is always first.
struct Ask: View {
    struct Choice {
        let label: String
        var destructive = false
        let run: () -> Void
    }
    let title: String
    var message = ""
    var field: Binding<String>? = nil
    var placeholder = "Name"
    let choices: [Choice]
    var cancel: () -> Void = {}
    /// If given, a shuffle beside the field puts in what it returns: another name each time.
    var suggest: (() -> String)? = nil
    /// If given, shown under the message: a choice to make with the answer (New piece: the meter).
    var extra: AnyView? = nil
    @Environment(\.palette) private var c
    @Environment(\.dismiss) private var dismiss
    @FocusState private var focused: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text(title).font(Typeface.title(24)).foregroundStyle(c.ink).fixedSize(horizontal: false, vertical: true)
            if !message.isEmpty {
                Text(message).font(Typeface.text(15)).foregroundStyle(c.quiet).fixedSize(horizontal: false, vertical: true)
            }
            if let field {
                HStack(alignment: .center, spacing: 12) {
                    TextField(placeholder, text: field)
                        .font(Typeface.text(18)).foregroundStyle(c.ink)
                        .padding(.vertical, 8)
                        .overlay(alignment: .bottom) { Rectangle().fill(c.rule).frame(height: 1) }
                        .focused($focused)
                        .accessibilityIdentifier("ask.field")
                    if let suggest {
                        Button { field.wrappedValue = suggest() } label: {
                            Image(systemName: "shuffle").font(.system(size: 17, weight: .regular)).foregroundStyle(c.ink)
                                .frame(width: 44, height: 44).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .accessibilityLabel("Any name")
                        .accessibilityHint("Puts in a name chosen at random; tap again for another")
                        .accessibilityIdentifier("ask.suggest")
                    }
                }
            }
            if let extra { extra }
            HStack(spacing: 10) {
                Button("Cancel") { cancel(); dismiss() }.buttonStyle(OutlineButtonStyle())
                ForEach(choices.indices, id: \.self) { i in
                    let ch = choices[i]
                    Button { ch.run(); dismiss() } label: {
                        Text(ch.label).font(Typeface.text(15, .medium)).foregroundStyle(ch.destructive ? c.accent : c.ink)
                    }
                    .buttonStyle(OutlineButtonStyle())
                }
            }
            .padding(.top, 6)
        }
        .padding(28)
        .frame(width: 520)
        .background(c.ground)
        .onAppear { if field != nil { focused = true } }
    }
}

extension View {
    /// An `Ask` shown as a sheet only as large as it needs.
    func ask(_ shown: Binding<Bool>, palette c: Palette, _ make: @escaping () -> Ask) -> some View {
        sheet(isPresented: shown) {
            if #available(iOS 18.0, *) { make().environment(\.palette, c).preferredColorScheme(c.scheme).tint(c.accent).presentationSizing(.fitted) }
            else { make().environment(\.palette, c).preferredColorScheme(c.scheme).tint(c.accent).presentationDetents([.medium]) }
        }
    }
}

/// A word that can be chosen, in ink: semibold-weight colour and a rule under it when chosen, quiet when not
/// (the Compose page's chips). Replaces the filled, outlined boxes the earlier pages used.
struct InkChoice: ViewModifier {
    let on: Bool
    @Environment(\.palette) private var c
    func body(content: Content) -> some View {
        content.foregroundStyle(on ? c.ink : c.quiet)
            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).padding(.horizontal, 9).offset(y: -6) }
            .contentShape(Rectangle())
    }
}
