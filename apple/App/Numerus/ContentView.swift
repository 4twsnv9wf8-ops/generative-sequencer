import SwiftUI
import GenSeqKit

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

/// The window: the wordmark, the two pages, MIDI out and appearance; then the page.
struct RootView: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c

    var body: some View {
        FitWidth { page }
            .background(c.ground.ignoresSafeArea())
    }

    private var page: some View {
        VStack(spacing: 0) {
            TopBar()
            Rectangle().fill(c.rule).frame(height: 1)
            switch app.page {
            case .performance: PerformanceView()
            case .scenes: ScenesView()
            }
        }
        .background(c.ground.ignoresSafeArea())
        .overlay(alignment: .bottom) {
            if let m = app.message {
                Text(m).font(Typeface.text(15)).foregroundStyle(c.ground)
                    .padding(.horizontal, 18).frame(minHeight: 44).background(c.ink)
                    .padding(.bottom, 28)
                    .transition(.opacity)
                    .task(id: m) { try? await Task.sleep(for: .seconds(3)); if app.message == m { app.message = nil } }
            }
        }
        .animation(.easeOut(duration: 0.2), value: app.message)
    }
}

private struct TopBar: View {
    @EnvironmentObject var app: AppModel
    @Environment(\.palette) private var c
    @AppStorage("appearance") private var appearance = Appearance.light.rawValue

    var body: some View {
        HStack(alignment: .center, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                Text("numerus").font(Typeface.text(22, .semibold)).foregroundStyle(c.ink)
                Text("composition instrument").font(Typeface.text(13)).foregroundStyle(c.quiet)
            }
            Spacer()
            HStack(spacing: 28) {
                ForEach(AppModel.Page.allCases, id: \.self) { p in
                    let on = app.page == p
                    Button { app.page = p } label: {
                        Text(p.rawValue).font(Typeface.text(16, on ? .medium : .regular)).foregroundStyle(on ? c.ink : c.quiet)
                            .frame(minHeight: 44)
                            .overlay(alignment: .bottom) { Rectangle().fill(on ? c.accent : Color.clear).frame(height: 2).offset(y: -4) }
                    }
                    .buttonStyle(.plain)
                }
            }
            Spacer()
            HStack(spacing: 8) {
                MidiMenu()
                Menu {
                    Picker("Appearance", selection: $appearance) {
                        ForEach(Appearance.allCases) { Text($0.name).tag($0.rawValue) }
                    }
                } label: {
                    Text("Settings").font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.horizontal, 10).frame(minHeight: 44)
                }
            }
        }
        .padding(.horizontal, 36)
        .frame(height: 60)
    }
}

/// Where the notes go: the app's own virtual source always, and any destinations chosen here.
struct MidiMenu: View {
    @EnvironmentObject var seq: Sequencer
    @Environment(\.palette) private var c

    var body: some View {
        Menu {
            Text("Always: the virtual source “Numerus”")
            if seq.destinations.isEmpty { Text("No MIDI destinations") }
            ForEach(seq.destinations) { d in
                Button {
                    if seq.selectedDestinations.contains(d.id) { seq.selectedDestinations.remove(d.id) } else { seq.selectedDestinations.insert(d.id) }
                } label: {
                    Label(d.name, systemImage: seq.selectedDestinations.contains(d.id) ? "checkmark" : "")
                }
            }
            Toggle("Preview sound", isOn: $seq.previewSound)
            Toggle("Send MIDI clock", isOn: $seq.sendsClock)
            Toggle("Follow MIDI clock in", isOn: $seq.followsClock)
            Button("Refresh") { seq.refreshDestinations() }
        } label: {
            Text(seq.selectedDestinations.isEmpty ? "MIDI out" : "MIDI out · \(seq.selectedDestinations.count)")
                .font(Typeface.text(15)).foregroundStyle(c.quiet).padding(.horizontal, 10).frame(minHeight: 44)
        }
    }
}
