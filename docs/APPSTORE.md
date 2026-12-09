# Submitting Numerus to the App Store

What is ready in the repository, what only the developer account can do, and a draft of the listing.

## Ready in the project

- **Privacy manifests:** `PrivacyInfo.xcprivacy` is in both the app and the plug-in.
  - No tracking and no data collected.
  - The required-reason APIs it uses: UserDefaults (CA92.1, the app's own settings), and the system uptime clock, `mach_absolute_time` (35F9.1, timing the music).
- **Export compliance:** `ITSAppUsesNonExemptEncryption` is false, so App Store Connect asks no encryption questions at each upload.
- **Category:** `LSApplicationCategoryType` is Music.
- **Version:** 1.0, build 1, for both the app and the plug-in, which must match. Raise `CURRENT_PROJECT_VERSION` for each upload.
- **Icon:** 1024 × 1024 in light, dark and tinted (`apple/App/Icon`).
- **iPad:** iPad only (device family 2), every orientation, iOS 17 or later.
- **Archive:** `xcodebuild archive` in Release succeeds. The archive holds the app, the plug-in and both manifests.
- **Screenshots:** `docs/appstore/screenshots` holds five shots at 2048 × 2732 with no alpha channel, a size App Store Connect takes for the 13-inch iPad display.
  - The pages now shot: Line, Arrange, Form, Perform, Library (`1-line` … `5-library`). The shots in the folder
    are of the retired scene interface and must be taken again before an upload.
  - To take them again (status bar at 9:41):
    ```
    xcrun simctl status_bar <sim> override --time 9:41 --batteryState charged --batteryLevel 100
    TEST_RUNNER_NUMERUS_SHOTS=$PWD/docs/appstore/screenshots xcodebuild test -project apple/App/Numerus.xcodeproj \
      -scheme NumerusUITests -destination 'id=<sim>' -only-testing:NumerusUITests/NumerusUITests/testAppStoreScreenshots
    ```
  - `<sim>` must be a 13-inch iPad simulator. The test skips itself when `NUMERUS_SHOTS` is not set.
- **Privacy policy:** a draft is in `docs/PRIVACY.md`.

## Only the account holder can do

1. **Apple Developer Program:** a paid membership is needed to publish. Exporting the archive for the App Store failed here with "No Accounts": no Apple ID is signed in to Xcode on this Mac.
2. **Sign in:** Xcode → Settings → Accounts, with the team 9HP52BZKAC.
   - Then make the App Group real for device builds, so the plug-in sees the musician's own scenes.
   - To do that, remove the `[sdk=iphonesimulator*]` qualifier from `CODE_SIGN_ENTITLEMENTS` in both targets (see `docs/APPLE.md`).
   - If you skip this, the plug-in still works, but it shows only the bundled scenes.
3. **App Store Connect:** create the app record.
   - Platform iOS, bundle ID `studio.numerus.Numerus`, SKU of your choice.
   - The name must be free on the store. If "Numerus" is taken, use something like "Numerus – Generative MIDI".
4. **Privacy policy and support page:** done, one public Google Doc for both.
   - https://docs.google.com/document/d/1-waGHda97DS7Kul_9M2ntjU-p9e7PfMf2Rv7KmPx8QQ/view
   - Use this URL for both the Privacy Policy URL and the Support URL.
5. **Upload:**
   - In Xcode: Product → Archive, then Distribute App → App Store Connect.
   - Or from the command line: `xcodebuild -exportArchive` with `method` `app-store-connect` and `destination` `upload`.
6. **Fill in the listing** (draft below), price and availability.
   - Age rating: every answer None, so 4+.
   - App Privacy: "Data Not Collected".
   - Submit for review.

## Draft listing

**Subtitle** (30 characters at most): Generative MIDI composer

**Promotional text:** Scenes that compose themselves: canons, phasing, Markov chains, cellular automata and Satie-like harmony, played to your synths over MIDI.

**Description:**

Numerus is a composition instrument for iPad. It writes music as it plays and sends it over MIDI to your synths, apps and hardware. A simple built-in sound lets you hear it straight away.

A scene is a small ensemble of voices, each with its own way of making music:
- Turing-style looping sequences and additive processes
- Tintinnabuli, canons and counterpoint
- Euclidean rhythms and phasing clocks
- Markov chains that learn from what you play into them
- Cellular automata
- Chords that move through functional or modal progressions

Shape it while it plays:
- **Nine macros:** Memory, Density, Complexity, Evolution, Tension, Space, Motion, Phrase length and Resolution.
- **Key and harmony:** change the key, mode and harmony, quantised to the bar.
- **Voices:** mute, mutate, or take a phrase and loop it.
- **Form:** give a scene sections, so it grows, peaks and closes over minutes.
- **Automation:** record macro movements and loop them.

**Included:**
- 37 scenes to start from;
- 55 scales, including all of Messiaen's modes;
- a voice catalog for building your own scenes;
- a form editor.

**MIDI:**
- **Outputs:** a virtual MIDI source and any Core MIDI destination, including USB, Bluetooth and network sessions.
- **MIDI clock:** sends clock, or follows clock with Song Position.
- **Recording:** records to standard MIDI files, one track per voice.

**AUv3:** Numerus is also a MIDI plug-in for AUM, Logic Pro, Cubasis and other hosts:
- it follows the host's transport and position, to the sample;
- its macros are automatable parameters;
- your own scenes are there too.

Every scene plays the same way from the same seed, or never the same way twice.

**Keywords** (100 characters at most): generative,sequencer,midi,auv3,algorithmic,composition,ambient,markov,euclidean,arpeggiator

**Category:** Music; secondary: none, or Productivity.

## Notes for the reviewer

Press Play: Numerus is heard through its built-in preview sound, a simple synth that is on by default ("Preview sound" in the Settings menu). It is made to drive other synths over MIDI. To hear that during review, use one of these:
- **A synth app on the same iPad:** open one that receives MIDI, choose "Numerus" as its MIDI input, then press Play in Numerus.
- **A plug-in host:** in AUM, add Numerus as a MIDI processor and route it to any instrument.

The audio background mode is there for two reasons:
- it plays the preview sound while the app is in the background;
- iOS creates a virtual MIDI source only for apps that have it.

The audio runs only while the music plays (or while it waits for MIDI clock), and stops two seconds after.

No account or login is needed.
