#if DEBUG                                                     // a tool for the simulator: not in the app as shipped
import AVFoundation
import AudioToolbox
import CoreAudioKit
import SwiftUI

/// `--show plugin`: the app as a plug-in host, for checking the plug-in's view on the simulator. It loads the
/// audio unit out of process, as AUM does, gives it a transport (playing, 100 BPM) and renders it in real time
/// from a thread of its own, and shows the audio unit's own view full screen.
@MainActor
final class PluginPreview: ObservableObject {
    @Published var controller: UIViewController?
    @Published var error: String?
    private var au: AUAudioUnit?
    private var thread: Thread?

    func start() async {
        func fourCC(_ s: String) -> FourCharCode { s.utf8.reduce(0) { $0 << 8 | FourCharCode($1) } }
        let desc = AudioComponentDescription(componentType: kAudioUnitType_MIDIProcessor, componentSubType: fourCC("nmrs"),
                                             componentManufacturer: fourCC("Nmrs"), componentFlags: 0, componentFlagsMask: 0)
        do {
            let au = try await AUAudioUnit.instantiate(with: desc, options: [])
            final class Clock: @unchecked Sendable { var beat = 0.0 }
            let clock = Clock()
            au.musicalContextBlock = { tempo, _, _, beat, _, _ in tempo?.pointee = 100; beat?.pointee = clock.beat; return true }
            au.transportStateBlock = { flags, _, _, _ in flags?.pointee = .moving; return true }
            au.midiOutputEventBlock = { _, _, _, _ in noErr }
            try au.allocateRenderResources()
            let frames: AUAudioFrameCount = 512, sr = au.outputBusses[0].format.sampleRate
            let buf = AVAudioPCMBuffer(pcmFormat: au.outputBusses[0].format, frameCapacity: frames)!
            buf.frameLength = frames
            let render = au.renderBlock
            let t = Thread {
                var ts = AudioTimeStamp()
                ts.mFlags = .sampleTimeValid
                let period = Double(frames) / sr
                while !Thread.current.isCancelled {
                    clock.beat = ts.mSampleTime / sr * 100 / 60
                    var flags = AudioUnitRenderActionFlags()
                    _ = render(&flags, &ts, frames, 0, buf.mutableAudioBufferList, nil)
                    ts.mSampleTime += Double(frames)
                    Thread.sleep(forTimeInterval: period)
                }
            }
            t.start()
            thread = t
            self.au = au
            au.requestViewController { [weak self] vc in
                Task { @MainActor in self?.controller = vc; if vc == nil { self?.error = "The plug-in gave no view" } }
            }
        } catch { self.error = "The plug-in: \(error)" }
    }
}

struct PluginPreviewView: View {
    @StateObject private var preview = PluginPreview()

    var body: some View {
        Group {
            if let vc = preview.controller { Hosted(controller: vc).ignoresSafeArea(edges: .bottom) }
            else { Text(preview.error ?? "Loading the plug-in…").padding() }
        }
        .task { await preview.start() }
    }

    private struct Hosted: UIViewControllerRepresentable {
        let controller: UIViewController
        func makeUIViewController(context: Context) -> UIViewController { controller }
        func updateUIViewController(_ vc: UIViewController, context: Context) {}
    }
}
#endif
