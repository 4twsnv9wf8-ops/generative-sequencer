// Numerus: Ableton Link in the app, over LinkKit's C API (ABLLink.h, through Numerus-Bridging-Header.h). From
// Soniforma (ae7a4d3). The app only: inside a host the plug-in follows the host, which is the Link peer, and LinkKit
// is not linked into the extension.
//
// `ABLSession` is the `LinkSession` the render thread's `LinkFollower` (GenSeqKit/SharedBeat.swift) is written against;
// `AbletonLink` holds the LinkKit instance on the main thread: its state as the musician sets it in Ableton's pane,
// the pane itself, and whether Link is active.

#if !NUMERUS_PLUGIN
import SwiftUI
import UIKit
import GenSeqKit

/// A Link session state captured on the render thread (LinkKit's audio-thread pair: real-time safe). Times are host
/// nanoseconds at the output, as LinkKit's are host ticks at the output.
final class ABLSession: LinkSession {
    typealias State = OpaquePointer                         // ABLLinkSessionStateRef
    private let ref: OpaquePointer                          // ABLLinkRef
    init(_ ref: OpaquePointer) { self.ref = ref }

    func capture() -> State { ABLLinkCaptureAudioSessionState(ref) }
    func commit(_ s: State) { ABLLinkCommitAudioSessionState(ref, s) }
    func tempo(_ s: State) -> Double { ABLLinkGetTempo(s) }
    func setTempo(_ s: State, _ bpm: Double, atNs: UInt64) { ABLLinkSetTempo(s, bpm, HostClock.ticks(fromNs: atNs)) }
    func beat(_ s: State, atNs: UInt64, quantum: Double) -> Double {
        ABLLinkBeatAtTime(s, HostClock.ticks(fromNs: atNs), quantum)
    }
    func requestBeat(_ s: State, _ beat: Double, atNs: UInt64, quantum: Double) {
        ABLLinkRequestBeatAtTime(s, beat, HostClock.ticks(fromNs: atNs), quantum)
    }
    func isPlaying(_ s: State) -> Bool { ABLLinkIsPlaying(s) }
    func setPlaying(_ s: State, _ playing: Bool, atNs: UInt64) {
        ABLLinkSetIsPlaying(s, playing, HostClock.ticks(fromNs: atNs))
    }
    func setPlayingAndRequestBeat(_ s: State, _ beat: Double, atNs: UInt64, quantum: Double) {
        ABLLinkSetIsPlayingAndRequestBeatAtTime(s, true, HostClock.ticks(fromNs: atNs), beat, quantum)
    }
    func requestBeatAtStartPlaying(_ s: State, _ beat: Double, quantum: Double) {
        ABLLinkRequestBeatAtStartPlayingTime(s, beat, quantum)
    }
}

/// The app's Ableton Link: one per app, made by the AppModel once the sequencer runs. LinkKit keeps the musician's
/// choices (Link, Start Stop Sync, notifications) itself and shows its own notifications.
@MainActor
final class AbletonLink {
    private let ref: OpaquePointer                          // ABLLinkRef
    let follower: LinkFollower<ABLSession>
    /// Link enabled by the musician in Ableton's pane: the session leads Play, Stop and the tempo.
    private(set) var enabled = false
    /// Other Link apps are in the session.
    private(set) var connected = false
    /// Start Stop Sync enabled in the pane: Play and Stop are shared with the session.
    private(set) var startStopSync = false
    /// Called on the main thread when any of the three changes.
    var onChange: (() -> Void)?

    init(tempo: Double) {
        ref = ABLLinkNew(tempo)
        follower = LinkFollower(session: ABLSession(ref), quantum: 4, ownTempo: tempo)
        let ctx = Unmanaged.passUnretained(self).toOpaque()
        // LinkKit calls these on the main thread
        ABLLinkSetIsEnabledCallback(ref, { _, ctx in AbletonLink.changed(ctx) }, ctx)
        ABLLinkSetIsConnectedCallback(ref, { _, ctx in AbletonLink.changed(ctx) }, ctx)
        ABLLinkSetIsStartStopSyncEnabledCallback(ref, { _, ctx in AbletonLink.changed(ctx) }, ctx)
        read()
        ABLLinkSetActive(ref, true)
    }

    private nonisolated static func changed(_ ctx: UnsafeMutableRawPointer?) {
        guard let ctx else { return }
        let me = Unmanaged<AbletonLink>.fromOpaque(ctx).takeUnretainedValue()
        MainActor.assumeIsolated { me.read() }
    }

    private func read() {
        enabled = ABLLinkIsEnabled(ref)
        connected = ABLLinkIsConnected(ref)
        startStopSync = ABLLinkIsStartStopSyncEnabled(ref)
        follower.connected = connected                      // before enabled: the first tick asks whether to keep a tempo
        follower.enabled = enabled
        onChange?()
    }

    /// Ableton's preference pane (Link, Start Stop Sync, notifications, the apps in the session).
    func settings() -> UIViewController { ABLLinkSettingsViewController.instance(ref) }

    /// In front, Link is active. In the background it stays active only while the music plays or Start Stop Sync is
    /// enabled, so that another app can start it (Ableton's integration guide, "Background behaviour").
    func phaseChanged(active: Bool, playing: Bool) {
        ABLLinkSetActive(ref, active || playing || (enabled && startStopSync))
    }
    /// Whether the app should stay awake in the background with nothing playing: another app may start it.
    var keepsAwake: Bool { enabled && startStopSync }
}

/// Ableton's preference pane for Link: Link, Start Stop Sync, notifications and the apps in the session, as LinkKit
/// draws it, under a title and Done in the app's own type.
struct LinkSettingsSheet: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.dismiss) private var dismiss
    @Environment(\.palette) private var c
    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("Ableton Link").font(Typeface.title(22)).foregroundStyle(c.ink)
                Spacer()
                Button("Done") { dismiss() }.font(Typeface.text(15)).foregroundStyle(c.ink)
                    .frame(minHeight: 44).accessibilityIdentifier("link.done")
            }
            .padding(.horizontal, 28).padding(.vertical, 12)
            if let pane = app.link?.settings() { LinkPane(controller: pane) }
            else { Text("Ableton Link is not available.").font(Typeface.text(15)).foregroundStyle(c.quiet).padding(28); Spacer() }
        }
    }
}
private struct LinkPane: UIViewControllerRepresentable {
    let controller: UIViewController
    func makeUIViewController(context: Context) -> UIViewController { controller }
    func updateUIViewController(_ vc: UIViewController, context: Context) {}
}
#endif
