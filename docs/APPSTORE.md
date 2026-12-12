# Submitting Numerus to the App Store

What is ready in the repository, what only the developer account can do, and a draft of the listing.

## Ready in the project

- **Privacy manifests:** `PrivacyInfo.xcprivacy` is in both the app and the plug-in.
  - No tracking and no data collected.
  - The required-reason APIs it uses: UserDefaults (CA92.1, the app's own settings), and the system uptime clock, `mach_absolute_time` (35F9.1, timing the music).
- **Export compliance:** `ITSAppUsesNonExemptEncryption` is false, so App Store Connect asks no encryption questions at each upload.
- **Category:** `LSApplicationCategoryType` is Music.
- **Version:** 1.0, build 4, for both the app and the plug-in, which must match. Raise `CURRENT_PROJECT_VERSION` for each upload.
- **Icon:** 1024 × 1024 in light, dark and tinted (`apple/App/Icon`).
- **iPad:** iPad only (device family 2), every orientation, iOS 17 or later.
- **Archive:** `xcodebuild archive` in Release succeeds. The archive holds the app, the plug-in and both manifests.
- **Screenshots:** `docs/appstore/screenshots` holds six shots at 2064 × 2752 with no alpha channel, the size of the
  13-inch iPad display (iPad Pro 13-inch, M5). They are of the current interface, taken 2026-12-12: Line, Arrange,
  Form, Perform and Library (`1-line` … `5-library`), with the piece "Sections" open and playing (chords of its own
  in B and C, an Ostinato, a Pulse and a Phase player, four sections); and the Drift orbits (`6-drift`), a Drift added
  to "Sections" sounding the line, two of its bars, and an interval, each at its own period.
  - To take them again (status bar at 9:41). First empty the simulator's Library (uninstall the app: pieces from an
    earlier shoot would be listed twice), put six of the fixture pieces in it, then shoot:
    ```
    xcrun simctl uninstall <sim> studio.numerus.Numerus
    xcrun simctl install <sim> .build/xcode-uitest/Build/Products/Debug-iphonesimulator/Numerus.app
    python3 tools/appstore_pieces.py "$(xcrun simctl get_app_container <sim> studio.numerus.Numerus data)" \
      tests/golden/ensemble/{10-sections,3-gymnopedie,6-chorale,9-chords,7-pulse,1-drift}.piece.json
    xcrun simctl status_bar <sim> override --time 9:41 --batteryState charged --batteryLevel 100
    TEST_RUNNER_NUMERUS_SHOTS=$PWD/docs/appstore/screenshots xcodebuild test-without-building -project apple/App/Numerus.xcodeproj \
      -scheme NumerusUITests -destination 'id=<sim>' -derivedDataPath .build/xcode-uitest \
      -only-testing:NumerusUITests/NumerusUITests/testAppStoreScreenshots
    ```
  - `<sim>` must be a 13-inch iPad simulator; use one the other UI tests do not run on, since the pieces stay in its
    Library. The test opens "Sections" (or `TEST_RUNNER_NUMERUS_SHOTS_PIECE`) if it is there, and skips itself when
    `NUMERUS_SHOTS` is not set.
  - The pieces' tempo in the Library reads 80 for each: the fixtures were saved that way. Their passages show their
    real tempi.
- **Manual:** `docs/guide/manual.pdf` is in the app (Library → Manual, and Settings → Manual). The project
  refers to the file where the guide build writes it, so each archive carries the manual as last built.
- **Privacy policy:** a draft is in `docs/PRIVACY.md`.

## Only the account holder can do

1. **Apple Developer Program and signing:** done. On 2026-12-12 the archive (1.0, build 4) exported for App Store
   Connect without errors: `.build/export/Numerus-1.0-4.ipa`, made with `tools/ExportOptions-AppStore.plist`
   (`destination` `export`; change it to `upload` to send it). An export can fail once with "No Accounts" while
   Xcode refreshes the sign-in; run it again.
2. **App Group (optional, before or after 1.0):** lets the plug-in see the musician's own scenes. Without it the
   plug-in works and shows the 35 bundled scenes.
   - In Xcode, for both the Numerus and NumerusAU targets: Signing & Capabilities → + Capability → App Groups, and
     tick `group.studio.numerus`. This registers the group on both App IDs; command-line builds cannot.
   - Then remove the `[sdk=iphonesimulator*]` qualifier from `CODE_SIGN_ENTITLEMENTS` in both targets (see
     `docs/APPLE.md`), raise the build number, and archive again. Without the capability, the archive fails with
     "Provisioning profile … doesn't match the entitlements file's value for … application-groups".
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

**Subtitle** (30 characters at most, this is 24): Generative MIDI composer

**Promotional text** (170 characters at most, this is 163): Write a line, then let an ensemble play it: canons, phasing, ostinatos, pulses, drifts and chords. Give it a form and steer it live, sent to your synths over MIDI.

**Description:**

Numerus is a composition instrument for iPad. You make a line, and an ensemble of players makes a piece from it, playing as it goes and sending the music over MIDI to your synths, apps and hardware. A simple built-in sound lets you hear it straight away.

A piece is made in four stages:
- **Line.** Generate a melody, or draw, tap and drag it on the score by hand; develop, simplify, answer, augment or diminish it, or play it in from a keyboard. Read it on a staff or a piano roll. Write the chords: each one's length, inversion and bass. Any meter from 2/4 to 9/4 and 5/8 to 12/8.
- **Arrange.** Choose who plays with the line, and how each of them plays:
  - a T-voice (after Pärt);
  - a counter-line and a canon;
  - a phase voice that drifts out of line and back (after Reich);
  - an ostinato of slowly developing cycles;
  - a pulse in breathing layers, on one tone, the harmony, or notes of its own;
  - a Drift: notes, chords or bars of your line, each returning at its own unequal period (after Eno);
  - growing cells and additive processes;
  - a Markov player that learns the line's manner;
  - a Satie-like motif with silences;
  - a Chords player that voice-leads your progression.
  Mute or solo any of them as it plays, and keep what you hear as an arrangement.
- **Form.** Put arrangements in order as sections, each with its own length and key, and its own chords if you want. Say how each goes into the next: a cut, or over a few bars.
- **Perform.** Play the piece and steer it live:
  - change the key, the chord or the harmony at the bar line;
  - move how the players play: Activity, Independence, Stability and Pace;
  - record those movements, and keep passages you like.

Every piece plays the same way from the same seed, or never the same way twice.

**Included:**
- the full manual, in the app;
- six example pieces to listen to and take apart;
- a quick start, a piece that changes key in eight steps;
- 55 scales and modes, including all of Messiaen's modes.

**MIDI:**
- **Outputs:** a virtual MIDI source and any Core MIDI destination, including USB, Bluetooth and network sessions.
- **MIDI clock:** sends clock, or follows clock with Song Position.
- **Files:** records a performance to a standard MIDI file, one track per player, and exports the lines as MusicXML.

**AUv3:** Numerus is also a MIDI plug-in for AUM, Logic Pro, Cubasis and other hosts. It plays 35 generative scenes:
- it follows the host's transport and position, to the sample;
- its nine macros are automatable parameters.

**Keywords** (100 characters at most, this is 95): generative,sequencer,midi,auv3,algorithmic,composition,minimalism,ostinato,canon,markov,ambient

**Category:** Music; secondary: none.

## Notes for the reviewer

Press Play: Numerus is heard through its built-in preview sound, a simple synth that is on by default ("Preview sound" in the Settings menu). It is made to drive other synths over MIDI. To hear that during review, use one of these:
- **A synth app on the same iPad:** open one that receives MIDI, choose "Numerus" as its MIDI input, then press Play in Numerus.
- **A plug-in host:** in AUM, add Numerus as a MIDI processor and route it to any instrument.

The audio background mode is there for two reasons:
- it plays the preview sound while the app is in the background;
- iOS creates a virtual MIDI source only for apps that have it.

The audio runs only while the music plays (or while it waits for MIDI clock), and stops two seconds after.

No account or login is needed.
