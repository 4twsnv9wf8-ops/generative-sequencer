# Submitting Numerus to the App Store

What is ready in the repository, what only the developer account can do, and a draft of the listing.

## Ready in the project

- **Privacy manifests:** `PrivacyInfo.xcprivacy` is in both the app and the plug-in.
  - No tracking and no data collected.
  - The required-reason APIs it uses: UserDefaults (CA92.1, the app's own settings), and the system uptime clock, `mach_absolute_time` (35F9.1, timing the music).
- **Export compliance:** `ITSAppUsesNonExemptEncryption` is false, so App Store Connect asks no encryption questions at each upload.
- **Category:** `LSApplicationCategoryType` is Music.
- **Version:** 1.0, build 10 (in review), for both the app and the plug-in, which must match. Raise `CURRENT_PROJECT_VERSION` for each upload, and raise the audio unit's `version` in `NumerusAU/Info.plist` with it (0x00010000 + build: 65546 for build 10), so hosts such as AUM reload the plug-in rather than a cached one.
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

## Version 1.1: Ableton Link

Built on master (docs/APPLE.md, "Ableton Link"); not in 1.0. Before 1.1 is submitted:

1. **The multicast entitlement** (Account Holder; `docs/MULTICAST_REQUEST.md`). When Apple grants it, add
   `com.apple.developer.networking.multicast` = true to `apple/App/Numerus/Numerus.entitlements` (the app's only,
   not the plug-in's). Adding it before it is granted breaks signing. Without it, Link finds no one on an iPad.
2. **The licence:** LinkKit (`vendor/LinkKit`, Ableton Link SDK License v2.0) may not be redistributed. The GitHub
   repository is public, so it must be made private, or LinkKit kept out of it (and out of its history).
3. **On the iPad, against Live or another Link app on the same Wi-Fi** (Ableton's test plan): the tempo both ways
   (Perform's Tempo changes the session; Live's changes Numerus); joining a session that is playing does not start
   Numerus; Play with others starts on the next bar line; Start Stop Sync both ways; in the background with Start
   Stop Sync on, Live can start it; the local network permission refused (Link finds no one, nothing else breaks);
   pieces saved in 1.0 open in 1.1.
4. **The hosted privacy page** (the Google Doc above) gets the Ableton Link paragraph of `docs/PRIVACY.md`.
5. **Version 1.1**, a new build number, and the audio unit's `version` raised with it (0x00010000 + build).
6. **The store text:**
   - What's New: "Ableton Link: play in time with Ableton Live and other Link apps on the same network. Switch it on
     in Settings → Ableton Link. The plug-in now opens your saved pieces, with the piece's direction (Activity,
     Independence, Stability, Pace)." (Drop the second sentence if 1.0 already shipped with build 10's plug-in.)
   - Description, MADE FOR YOUR STUDIO: add "- Plays in time with Ableton Link" after the MIDI clock line. Always
     "Ableton Link" in full (Ableton's guidelines).
   - Keywords: replace `modal` with `link`.
   - App Privacy: unchanged, "Data Not Collected".
   - Notes for the reviewer, add: "Ableton Link: Settings → Ableton Link opens Ableton's settings. To hear it work,
     run another Link app on the same network (for example Ableton Note, free), switch Link on in both and press
     Play: Numerus starts on the next bar line at the shared tempo."
7. **Optional, once live:** ask Ableton to list Numerus among Link apps (ableton.com/link).

## Only the account holder can do

1. **Apple Developer Program and signing:** done. On 2026-12-12 the archive (1.0, build 5) exported for App Store
   Connect without errors: `.build/export/Numerus-1.0-5.ipa`, made with `tools/ExportOptions-AppStore.plist`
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
   - The store name is "Numerus: Ensemble Composer" ("Numerus" alone is taken). The name under the icon stays
     "Numerus".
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

App Store Connect shows plain text only: no bold or headings. The description uses capitals and hyphens, which come
through as typed. Paste the description exactly as it is between the rules below.

**Name** (30 characters at most, this is 26): Numerus: Ensemble Composer

**Subtitle** (30 characters at most, this is 27): Write a line. Hear a piece.

**Promotional text** (170 characters at most, this is 168; it can change without a new build): Write a few notes and an ensemble turns them into a piece: canons, slow phasing, ostinatos, drifting fragments. Shape it by hand, steer it live, play it on your synths.

**Description** (4,000 characters at most):

---

You write a few notes. Numerus hears a piece in them.

I made Numerus because I spent years listening to the great composers of the 20th century, and I'd long wanted a way to use their techniques in my own music: Reich's phasing, Pärt's bells, Satie's silences. What they showed me is that music has a mathematical, almost algorithmic side, and you can work with it directly. Numerus is how I do that. I'm not pressing a button and getting a song. I'm directing an ensemble of musicians who play by those rules, and what comes out feels like something I made. I wanted that. If you're looking at this, you may want it too.

Start with a melody: generate one, draw it with your finger, tap it in, or play it on a keyboard. Then invite other players in. One answers it in canon. One drifts slowly out of step and back again, the way Steve Reich's tape pieces do. One holds a quiet ostinato underneath that keeps changing, just a little. A pulse breathes under all of it. And the whole thing goes out over MIDI to your synths, so it sounds like your gear, not like an app.

It isn't a loop machine, and it isn't a random-note generator. Everything grows from the line you wrote. Change one note and the whole ensemble follows.

LINE: SHAPE THE MELODY BY HAND
- Drag notes up and down, draw a contour, tap a rhythm
- Accent a note, move it up an octave, or rest it and bring it back later
- Develop, simplify, answer, augment or diminish it in one tap
- Changes come in at the next bar line, right where the music is, so nothing stops
- Home takes you back to where the line began, whenever you've wandered too far

ARRANGE: CHOOSE YOUR ENSEMBLE
- A T-voice, the bell-like answer heard in Arvo Pärt
- Canons and counter-lines
- Phase voices that drift apart and meet again
- Ostinatos made of slowly developing cycles
- Pulses in breathing layers
- Drift, where fragments of your line return at their own unequal periods, in the spirit of Brian Eno's ambient work
- Additive processes, a Markov player that learns your style, sparse Satie-like motifs, and a Chords player that voice-leads your progression
- A gate on every player, from clipped staccato to notes that overlap

FORM: BUILD A WHOLE PIECE
Put arrangements in order as sections, each with its own key and chords, and decide how each one turns into the next.

PERFORM: PLAY IT LIVE
Change the key or the chord at the bar line. Push the players to be busier, freer, steadier or slower. Record those moves, and keep the passages you love. Any piece can play exactly the same way every time, or never the same way twice.

MADE FOR YOUR STUDIO
- Sends to any Core MIDI destination (USB, Bluetooth, network) and has its own virtual MIDI port
- Sends MIDI clock, or follows it with Song Position
- Records a performance as a standard MIDI file, one track per player, and exports your lines as MusicXML
- Runs as an AUv3 MIDI plug-in in AUM, Logic Pro, Cubasis and other hosts, locked to the host's transport, with nine automatable macros and 35 generative scenes
- 55 scales and modes, including all seven of Messiaen's modes
- Any meter from 2/4 to 9/4 and 5/8 to 12/8
- A built-in sound, so you can hear it the moment you open it

THE FULL MANUAL IS INSIDE
A complete illustrated manual, six example pieces to listen to and pull apart, and a quick start that walks you through your first piece in eight steps.

No account. No subscription. No ads. Nothing is collected about you.

If you've ever had a melody you liked and didn't know where to take it, this is where to take it.

---

**Keywords** (100 characters at most, this is 97; the words of the name are searched already, so "ensemble" and
"composer" are not repeated): generative,sequencer,midi,auv3,melody,ambient,minimalism,ostinato,canon,algorithmic,modal,phasing

**Category:** Music; secondary: none.

**Notes on the listing:**
- The composers are named only to describe a style. If review objects to the names, cut them and keep the descriptions.
- Pricing: a one-time purchase, with no subscription, no in-app purchases and no ads, as the description says.
- Price: $14.99 (US), with no planned change. Apple sets the other countries from the US price. Join the App Store Small Business Program (Apple's share 15% instead of 30%).

## Notes for the reviewer

Press Play: Numerus is heard through its built-in preview sound, a simple synth that is on by default ("Preview sound" in the Settings menu). It is made to drive other synths over MIDI. To hear that during review, use one of these:
- **A synth app on the same iPad:** open one that receives MIDI, choose "Numerus" as its MIDI input, then press Play in Numerus.
- **A plug-in host:** in AUM, add Numerus as a MIDI processor and route it to any instrument.

The audio background mode is there for two reasons:
- it plays the preview sound while the app is in the background;
- iOS creates a virtual MIDI source only for apps that have it.

The audio runs only while the music plays (or while it waits for MIDI clock), and stops two seconds after.

No account or login is needed.
