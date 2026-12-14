import SwiftUI
import Combine
import GenSeqKit

struct Chip: View {
    let text: String
    let on: Bool
    var height: CGFloat = 40
    let action: () -> Void
    @Environment(\.palette) private var c
    @Environment(\.inkShell) private var ink
    var body: some View {
        if ink {
            Button(action: action) {
                Text(text).font(Typeface.text(15, on ? .semibold : .regular))
                    .foregroundStyle(on ? c.ink : c.quiet)
                    .padding(.horizontal, 9).frame(minHeight: max(44, height))
                    .overlay(alignment: .bottom) { Rectangle().fill(on ? c.ink : Color.clear).frame(height: 1.5).padding(.horizontal, 9).offset(y: -6) }
                    .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityAddTraits(on ? .isSelected : [])
        } else {
        Button(action: action) {
            Text(text).font(Typeface.text(14, on ? .medium : .regular))
                .foregroundStyle(on ? c.ground : c.ink)
                .padding(.horizontal, 12).frame(minHeight: height)
                .background(on ? c.ink : Color.clear)
                .overlay(Rectangle().strokeBorder(on ? c.ink : c.rule, lineWidth: 1))
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(on ? .isSelected : [])
        }
    }
}

/// A small heading over a row of controls. `fixed`: the row keeps its own width (else it may be squeezed).
/// A row's name. Where a page asks for it (`\.trackedLabels`), a level of its own: small capitals, tracked, quiet,
/// so the names sit under the options and apart from the descriptions; elsewhere as before.
struct RowLabel: View {
    let name: String
    @Environment(\.palette) private var c
    @Environment(\.trackedLabels) private var tracked
    var body: some View {
        if tracked {
            Text(name.uppercased()).font(Typeface.text(11, .medium)).tracking(1.1).foregroundStyle(c.quiet)
                .accessibilityLabel(name)
        } else {
            Text(name).font(Typeface.text(12)).foregroundStyle(c.quiet)
        }
    }
}
private struct TrackedLabelsKey: EnvironmentKey { static let defaultValue = false }
extension EnvironmentValues {
    var trackedLabels: Bool {
        get { self[TrackedLabelsKey.self] }
        set { self[TrackedLabelsKey.self] = newValue }
    }
}

struct Labelled<Content: View>: View {
    let name: String
    var fixed = true
    let content: Content
    @Environment(\.palette) private var c
    init(fixed: Bool = true, _ name: String, @ViewBuilder content: () -> Content) {
        self.name = name; self.fixed = fixed; self.content = content()
    }
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            RowLabel(name: name)
            if fixed { HStack(spacing: 6) { content }.fixedSize() } else { HStack(spacing: 6) { content } }
        }
    }
}

/// − a value +: one step down or up, each said in words for VoiceOver.
struct StepControl: View {
    let value: String
    let lower: String, higher: String          // the buttons' names, e.g. "Lower channel", "Higher channel"
    let id: String
    var size: CGFloat = 40
    let down: Bool, up: Bool
    let f: (Int) -> Void
    @Environment(\.palette) private var c
    var body: some View {
        HStack(spacing: 4) {
            Button { f(-1) } label: { Image(systemName: "minus").frame(width: size, height: size) }
                .accessibilityLabel(lower).disabled(!down)
            Text(value).font(Typeface.number(20)).foregroundStyle(c.ink).frame(minWidth: 36)
                .accessibilityIdentifier(id)
            Button { f(1) } label: { Image(systemName: "plus").frame(width: size, height: size) }
                .accessibilityLabel(higher).disabled(!up)
        }
        .buttonStyle(.plain).foregroundStyle(c.quiet)
    }
}

/// An action in a box: its icon over its name. `tall`: the lane's main actions, a little larger.
struct BoxedAction: View {
    let name: String
    let icon: String
    let id: String
    var tall = false
    let f: () -> Void
    @Environment(\.palette) private var c
    var body: some View {
        Button(action: f) {
            VStack(spacing: 3) {
                Image(systemName: icon).font(.system(size: tall ? 16 : 14))
                Text(name).font(Typeface.text(12)).lineLimit(1).minimumScaleFactor(0.8)
            }
            .foregroundStyle(c.ink)
            .frame(minWidth: tall ? nil : 72, maxWidth: .infinity, minHeight: tall ? 56 : 48)
            .modifier(Boxed())
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(name)
        .accessibilityIdentifier(id)
    }
}

/// A word in a full-screen surface's shell (Territory, Pulse): Back, Undo, Keep; Keep, strong, in vermilion.
struct ShellWord: View {
    let s: String
    let id: String
    var strong = false
    let f: () -> Void
    @Environment(\.palette) private var c
    init(_ s: String, _ id: String, strong: Bool = false, _ f: @escaping () -> Void) { self.s = s; self.id = id; self.strong = strong; self.f = f }
    var body: some View {
        Button(action: f) {
            Text(s.uppercased()).font(Typeface.text(14, strong ? .semibold : .medium)).tracking(3.5).foregroundStyle(strong ? c.accent : c.ink)
                .frame(minWidth: 44, minHeight: 48).contentShape(Rectangle())
        }
        .buttonStyle(.plain).accessibilityIdentifier(id).accessibilityLabel(s)
    }
}

/// A player's gate: how much of each note's value sounds, drawn as a bar from nothing to half again the value, with
/// a mark at the whole value; past it the notes overlap (a mono synth slides). Drag or tap along it to set it; with
/// none set, the notes play as written. Swipe up or down with VoiceOver to move it by 5%.
struct GateBar: View {
    let value: Int?                      // percent, 5 … 150; nil: as written
    let name: String
    var width: CGFloat = 200
    var reset = true                     // an "As written" beside it, once set
    let set: (Int?) -> Void
    @Environment(\.palette) private var c
    static let top = 150

    var body: some View {
        HStack(spacing: 12) {
            Canvas { g, size in
                let y = size.height / 2, w = size.width
                var rule = Path(); rule.move(to: CGPoint(x: 0, y: y)); rule.addLine(to: CGPoint(x: w, y: y))
                g.stroke(rule, with: .color(c.rule), lineWidth: 1)
                let full = w * 100 / CGFloat(Self.top)
                var mark = Path(); mark.move(to: CGPoint(x: full, y: y - 9)); mark.addLine(to: CGPoint(x: full, y: y + 9))
                g.stroke(mark, with: .color(c.quiet), lineWidth: 1)
                if let v = value {
                    let x = w * CGFloat(v) / CGFloat(Self.top)
                    g.fill(Path(CGRect(x: 0, y: y - 4, width: min(x, full), height: 8)), with: .color(c.ink))
                    if x > full {                                        // the overlap, open: it sounds into the next note
                        g.stroke(Path(CGRect(x: full, y: y - 4, width: x - full, height: 8)), with: .color(c.ink), lineWidth: 1)
                    }
                }
            }
            .frame(width: width, height: 30)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { d in
                var v = Int((d.location.x / width * CGFloat(Self.top)).rounded())
                if abs(v - 100) <= 3 { v = 100 }                        // the whole value holds the finger a little
                v = min(Self.top, max(5, v))
                if v != value { set(v) }
            })
            .accessibilityElement()
            .accessibilityLabel("Gate, \(name)")
            .accessibilityValue(value.map { "\($0)%" } ?? "as written")
            .accessibilityAdjustableAction { dir in
                let v = value ?? 100
                set(min(Self.top, max(5, dir == .increment ? v + 5 : v - 5)))
            }
            .accessibilityIdentifier("gate.\(name)")
            Text(value.map { "\($0)%" } ?? "as written")
                .font(Typeface.text(15, value == nil ? .regular : .medium)).foregroundStyle(value == nil ? c.quiet : c.ink)
                .monospacedDigit().frame(width: 76, alignment: .leading)
                .accessibilityHidden(true)
            if reset && value != nil {
                Button { set(nil) } label: {
                    Text("As written").font(Typeface.text(14)).foregroundStyle(c.quiet).frame(minHeight: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Gate as written, \(name)")
                .accessibilityIdentifier("gate.written.\(name)")
            }
        }
    }
}
