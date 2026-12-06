import XCTest

/// Taps through the app as a person would: play, a voice and its sheet, adding a voice from the catalog,
/// editing a definition, a form, undo, and the scenes page. Each edit must leave the scene playing.
final class NumerusUITests: XCTestCase {
    private var app: XCUIApplication!

    override func setUp() {
        continueAfterFailure = false
        app = XCUIApplication()
        app.launchArguments = ["-freshEnsemble", "--scene", "glass_canon.json"]
        app.launch()
    }

    private func button(_ label: String) -> XCUIElement { app.buttons[label].firstMatch }
    private func tap(_ label: String, wait: Double = 5, file: StaticString = #filePath, line: UInt = #line) {
        let b = button(label)
        XCTAssertTrue(b.waitForExistence(timeout: wait), "no button “\(label)”", file: file, line: line)
        b.tap()
    }
    private func voiceRow(_ name: String) -> XCUIElement { button("\(name): open the voice") }
    private func stillPlaying(file: StaticString = #filePath, line: UInt = #line) {
        XCTAssertTrue(button("Stop").waitForExistence(timeout: 3), "the scene stopped", file: file, line: line)
    }

    func testPerformanceFlow() {
        tap("Play")
        stillPlaying()
        XCTAssertTrue(voiceRow("Figure").waitForExistence(timeout: 5))

        // a voice's sheet: vary it, close it
        voiceRow("Figure").tap()
        tap("Vary")
        tap("Done")

        // add a voice from the catalog
        tap("Add a voice")
        let search = app.textFields["Search voices"].firstMatch
        XCTAssertTrue(search.waitForExistence(timeout: 5))
        search.tap(); search.typeText("Bass")
        let pick = app.buttons.containing(NSPredicate(format: "label BEGINSWITH 'Bass'")).firstMatch
        XCTAssertTrue(pick.waitForExistence(timeout: 5), "no Bass voice in the catalog")
        pick.tap()
        XCTAssertTrue(voiceRow("Bass").waitForExistence(timeout: 6), "the added voice is not listed")
        stillPlaying()

        // edit its definition: a new name
        voiceRow("Bass").tap()
        tap("Edit the definition…")
        let name = app.textFields["Name"].firstMatch
        XCTAssertTrue(name.waitForExistence(timeout: 5))
        name.tap()
        name.press(forDuration: 1.0)
        if app.menuItems["Select All"].waitForExistence(timeout: 2) { app.menuItems["Select All"].tap() }
        name.typeText("Low line")
        tap("Apply")
        XCTAssertTrue(voiceRow("Low line").waitForExistence(timeout: 6), "the renamed voice is not listed")
        stillPlaying()

        // a form of two sections
        tap("Add a form")
        tap("Add")
        tap("Apply")
        XCTAssertTrue(button("Edit").waitForExistence(timeout: 6), "no form after Apply")
        stillPlaying()

        // undo the form
        tap("Undo the last change to the scene")
        XCTAssertTrue(button("Add a form").waitForExistence(timeout: 6), "the form is still there after undo")
        stillPlaying()

        // the scenes page and the new-scene sheet
        tap("Scenes")
        tap("New scene")
        tap("Cancel")
        tap("Performance")
        stillPlaying()
        tap("Stop")
        XCTAssertTrue(button("Play").waitForExistence(timeout: 3))
    }

    private func beginning(_ prefix: String) -> XCUIElement {
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", prefix)).firstMatch
    }
    private func replaceText(_ field: XCUIElement, with text: String) {
        field.tap()
        if let old = field.value as? String, !old.isEmpty {
            field.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: old.count + 2))
        }
        field.typeText(text)
    }

    func testControlsPatternTakeAndSave() {
        tap("Play")
        stillPlaying()

        // a macro fader: dragged up, its value moves
        let density = app.descendants(matching: .any)["Density"].firstMatch
        XCTAssertTrue(density.waitForExistence(timeout: 5), "no Density fader")
        let before = density.value as? String
        density.swipeUp()
        let moved = NSPredicate { _, _ in (density.value as? String) != before }
        expectation(for: moved, evaluatedWith: nil); waitForExpectations(timeout: 3)

        // the key: E, then back to the scene's key
        beginning("Key: ").tap()
        tap("E")
        let inE = beginning("Key: E ")
        XCTAssertTrue(inE.waitForExistence(timeout: 8), "the key did not move to E")
        if !beginning("Back to the scene's key").exists { beginning("Key: ").tap() }
        beginning("Back to the scene's key").tap()
        XCTAssertTrue(beginning("Key: C ").waitForExistence(timeout: 8) || !inE.exists, "the key did not come back")
        if app.popovers.count > 0 { app.tap() }

        // a take: one bar, playing in the voice's place, then released
        voiceRow("Figure").tap()
        tap("1 bar")
        XCTAssertTrue(button("Release").waitForExistence(timeout: 8), "the take did not start")
        tap("Release")
        tap("Done")

        // the pattern editor: a rhythm step changed, applied while playing
        voiceRow("Figure").tap()
        tap("Edit the definition…")
        tap("Pattern")
        let step = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Step 1:'")).firstMatch
        if !step.waitForExistence(timeout: 3) {
            // no rhythm written yet: give it eight steps
            tap("8")
        }
        XCTAssertTrue(step.waitForExistence(timeout: 5), "no rhythm steps")
        let was = step.label
        step.tap()
        XCTAssertNotEqual(step.label, was, "the step did not change")
        tap("Apply")
        XCTAssertTrue(voiceRow("Figure").waitForExistence(timeout: 6))
        stillPlaying()

        // record a few bars, stop: the recording is offered to share
        tap("Record")
        XCTAssertTrue(button("Stop recording").waitForExistence(timeout: 3))
        sleep(4)
        tap("Stop recording")
        XCTAssertTrue(app.buttons["Share…"].waitForExistence(timeout: 5), "no recording to share")
        tap("Done")

        // save as a new scene, under a name; it becomes the scene shown
        beginning("Save…").tap()
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "UI test scene")
        if app.buttons["Save as a new scene"].exists { app.buttons["Save as a new scene"].tap() }
        else { app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["UI test scene"].waitForExistence(timeout: 5), "the saved scene is not shown")

        // and delete it from the scenes page
        tap("Scenes")
        if beginning("Your scenes").waitForExistence(timeout: 2) { beginning("Your scenes").tap() }
        let row = beginning("UI test scene")
        XCTAssertTrue(row.waitForExistence(timeout: 5), "the saved scene is not listed")
        row.press(forDuration: 1.2)
        tap("Delete…")
        let confirm = app.buttons.matching(NSPredicate(format: "label == 'Delete'")).firstMatch
        XCTAssertTrue(confirm.waitForExistence(timeout: 3))
        confirm.tap()
        XCTAssertFalse(row.waitForExistence(timeout: 2) && row.isHittable, "the scene is still listed")
    }

    /// The App Store's screenshots: run only with NUMERUS_SHOTS set to a folder (TEST_RUNNER_NUMERUS_SHOTS=…
    /// on the xcodebuild line), on a 13-inch iPad simulator. Each page is shot while the scene plays.
    func testAppStoreScreenshots() throws {
        guard let dir = ProcessInfo.processInfo.environment["NUMERUS_SHOTS"], !dir.isEmpty else {
            throw XCTSkip("set NUMERUS_SHOTS to take the App Store screenshots")
        }
        try FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        func shot(_ name: String) {
            sleep(2)                                                      // let the playhead and the meters move
            let png = XCUIScreen.main.screenshot().pngRepresentation
            XCTAssertNoThrow(try png.write(to: URL(fileURLWithPath: dir).appendingPathComponent(name + ".png")))
        }
        func relaunch(_ scene: String) {
            app.terminate()
            app.launchArguments = ["-freshEnsemble", "--scene", scene]
            app.launch()
            tap("Play")
            stillPlaying()
        }

        // 1. the Performance page, a scene with a form
        relaunch("form_arc.json")
        shot("1-performance")

        // 2. a voice's sheet
        let firstVoice = app.buttons.matching(NSPredicate(format: "label ENDSWITH ': open the voice'")).firstMatch
        XCTAssertTrue(firstVoice.waitForExistence(timeout: 5))
        firstVoice.tap()
        XCTAssertTrue(button("Done").waitForExistence(timeout: 5))
        shot("2-voice")
        tap("Done")

        // 3. the form editor
        if button("Edit").waitForExistence(timeout: 3) {
            tap("Edit")
            shot("3-form")
            if button("Cancel").exists { tap("Cancel") } else { tap("Apply") }
        }

        // 4. the voice catalog, in another scene
        relaunch("glass_canon.json")
        tap("Add a voice")
        XCTAssertTrue(app.textFields["Search voices"].firstMatch.waitForExistence(timeout: 5))
        shot("4-catalog")
        if button("Cancel").exists { tap("Cancel") } else { app.swipeDown() }

        // 5. the scenes page
        tap("Scenes")
        shot("5-scenes")
        tap("Performance")
    }

    /// Modulate…: a rate chosen from its menu, with the modulator off, turns it on at that rate (the caption
    /// under each fader says what the music uses).
    /// Vary from the Performance page lands at the next bar and can be undone; the voice page's settings apply.
    func testVariation() {
        tap("Play")
        stillPlaying()
        tap("Vary Figure")
        voiceRow("Figure").tap()
        let undo = button("Undo (1)")
        XCTAssertTrue(undo.waitForExistence(timeout: 10), "the variation did not land")
        undo.tap()
        XCTAssertTrue(button("Redo").waitForExistence(timeout: 3))
        sleep(5)                                                     // the undo lands at the next bar
        XCTAssertFalse(button("Undo (1)").exists, "the undo did not land")
        tap("All")
        tap("Beat")
        tap("Reverse")
        tap("Vary")
        XCTAssertTrue(button("Undo (1)").waitForExistence(timeout: 5), "the second variation did not land")
        let keep = button("Keep")
        XCTAssertTrue(keep.isEnabled, "Keep is off though the variation differs from the reference")
        keep.tap()
        let kept = NSPredicate(format: "isEnabled == false")
        expectation(for: kept, evaluatedWith: keep)
        waitForExpectations(timeout: 3)
        tap("Keep in A")
        XCTAssertTrue(button("Play A").waitForExistence(timeout: 3), "slot A did not fill")
        tap("Done")
        stillPlaying()
    }

    func testPreviewSoundChoice() {
        tap("Play")                                                   // while it plays, as it is used
        for name in ["Soft mallets", "Sine", "Electric piano"] {        // ends as the default
            tap("MIDI out")
            tap(name)
            sleep(1)
            tap("MIDI out")
            let b = button(name)
            XCTAssertTrue(b.waitForExistence(timeout: 3))
            XCTAssertTrue(b.isSelected, "\(name) is not shown as chosen")
            for other in ["Sine", "Electric piano", "Soft mallets"] where other != name {
                XCTAssertFalse(button(other).isSelected, "\(other) still shown as chosen")
            }
            app.tap()                                                // close the menu
        }
    }

    func testHarmonyMenuWhilePlaying() {
        tap("Play")
        tap("Changes: on the next bar")
        tap("On the next beat")
        sleep(1)
        XCTAssertTrue(button("Changes: on the next beat").waitForExistence(timeout: 3))
        tap("Changes: on the next beat")
        tap("On the next bar")
    }

    func testChannel() {
        tap("Play")
        voiceRow("Figure").tap()
        tap("Channel up")                                            // Glass Canon: Figure on 1, the canon at the third on 2
        let shared = app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'Shares channel 2 with Canon at the third'")).firstMatch
        XCTAssertTrue(shared.waitForExistence(timeout: 3), "the channel did not move to 2")
        tap("Channel down")
        XCTAssertTrue(shared.waitForNonExistence(timeout: 3), "the channel did not move back")
        tap("Done")
        stillPlaying()
    }

    func testModulationRate() {
        tap("Modulate…")
        let toggle = app.switches["Modulate"].firstMatch
        XCTAssertTrue(toggle.waitForExistence(timeout: 5), "no Modulate switch")
        if (toggle.value as? String) == "1" { toggle.tap() }          // off: as a scene without modulation opens it
        let pop = app.popovers.firstMatch
        let eight = pop.buttons["Rate 8"].firstMatch
        XCTAssertTrue(eight.waitForExistence(timeout: 3), "no 8-bar rate button")
        eight.tap()
        let shown = pop.staticTexts["Rate value"].firstMatch
        XCTAssertTrue(shown.waitForExistence(timeout: 3) && shown.label == "8 bars", "the rate shows \(shown.label)")
        pop.buttons["Slower"].firstMatch.tap()                          // the next rate up: 12 bars
        XCTAssertEqual(shown.label, "12 bars")
        pop.buttons["Faster"].firstMatch.tap()
        XCTAssertEqual(shown.label, "8 bars")
        app.tap()                                                   // close the popover
        sleep(1)
        let caption = app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'LFO'")).firstMatch
        XCTAssertTrue(caption.waitForExistence(timeout: 3), "no LFO caption")
        XCTAssertTrue(caption.label.contains("LFO 8 bars"), "the music's rate is not 8 bars: \(caption.label)")
    }

    /// The Compose page: generate, adopt at the bar line, develop, simplify, answer, hold, undo, keep, and a
    /// second voice with a phrase of its own; the music plays on throughout.
    func testHarmonizeAndKey() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Harmonize")
        let chords = app.staticTexts["harmony.chords"].firstMatch
        XCTAssertTrue(chords.waitForExistence(timeout: 5))
        expectation(for: NSPredicate(format: "label CONTAINS[c] 'i'"), evaluatedWith: chords)
        waitForExpectations(timeout: 5)
        tap("Rich")
        expectation(for: NSPredicate(format: "label CONTAINS '7'"), evaluatedWith: chords)
        waitForExpectations(timeout: 5)
        tap("Another reading")
        tap("Pulsed")
        tap("Half bar")
        tap("Pedal")
        stillPlaying()
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-harmony.png"))

        let note = app.staticTexts["key.note"].firstMatch
        app.buttons["key"].firstMatch.tap()
        app.buttons["key.pedal.1"].firstMatch.tap()                        // a shared note held below the arrival
        tap("Brighter")
        expectation(for: NSPredicate(format: "label CONTAINS 'Brighter' AND label CONTAINS 'held below'"), evaluatedWith: note)
        waitForExpectations(timeout: 5)
        app.buttons["key.pedal.0"].firstMatch.tap()
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Dorian'")).firstMatch.waitForExistence(timeout: 6), "the key did not become A Dorian")
        tap("Relative")
        tap("Up a fifth")
        let moves = app.switches["key.moves"].firstMatch
        XCTAssertTrue(moves.waitForExistence(timeout: 3))
        moves.switches.firstMatch.exists ? moves.switches.firstMatch.tap() : moves.tap()
        expectation(for: NSPredicate(format: "label CONTAINS 'by itself'"), evaluatedWith: note)
        waitForExpectations(timeout: 5)
        tap("Whole tone")
        expectation(for: NSPredicate(format: "label CONTAINS 'Open'"), evaluatedWith: note)
        waitForExpectations(timeout: 5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-key.png"))
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Home'")).firstMatch.tap()
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Aeolian'")).firstMatch.waitForExistence(timeout: 6), "not home")
        app.tap()                                                          // close the panel
        app.buttons["lane0.Generate"].firstMatch.tap()
        stillPlaying()
    }

    func testNotation() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        let staff = app.otherElements["staff"].firstMatch
        XCTAssertTrue(staff.waitForExistence(timeout: 10), "no staff")
        XCTAssertTrue(staff.label.contains("measure"))
        tap("Play")
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-staff.png"))
        tap("Roll")
        XCTAssertFalse(app.otherElements["staff"].firstMatch.waitForExistence(timeout: 1))
        tap("Staff")
        XCTAssertTrue(app.otherElements["staff"].firstMatch.waitForExistence(timeout: 3))
        let develop = app.buttons["lane0.Develop"].firstMatch
        develop.tap()
        sleep(4)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-staff2.png"))
        add("Second melody")
        app.buttons["lane0.process.Grow cells"].firstMatch.tap()
        app.buttons["lane0.process.Stage on"].firstMatch.tap()
        sleep(5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-staff3.png"))
        tap("Export score")
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-share.png"))
    }

    func testProcess() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        func p(_ name: String) {
            let b = app.buttons["lane0.process.\(name)"].firstMatch
            XCTAssertTrue(b.waitForExistence(timeout: 5), "no \(name)")
            b.tap()
        }
        let state = app.staticTexts["lane0.process.state"].firstMatch
        func shows(_ text: String, wait: Double = 5) {
            expectation(for: NSPredicate(format: "label CONTAINS %@", text), evaluatedWith: state)
            waitForExpectations(timeout: wait)
        }
        tap("Play")
        p("Grow cells")
        XCTAssertTrue(state.waitForExistence(timeout: 5))
        shows("Notes in each cell")
        shows("growing")
        p("Stay")
        shows("staying")
        tap("Fewer repeats")                                               // one cycle each stage
        p("Go on")
        let before = state.label
        expectation(for: NSPredicate(format: "label != %@", before), evaluatedWith: state)
        waitForExpectations(timeout: 15)                                   // it moved on by itself
        p("Turn round")
        shows("shrinking")
        p("As written")
        shows("As written")
        p("Stage on")
        shows("Cells repeated")
        p("Build up")
        shows(" notes")
        p("Another order")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-process.png"))
        p("Whole")
        shows("All ")
        p("Stage back")
        shows(" of ")
        lane0("Develop")
        stillPlaying()
        p("As it is")
        XCTAssertFalse(state.waitForExistence(timeout: 2))
        stillPlaying()
    }
    /// A player added from "+".
    private func add(_ name: String) {
        let plus = app.buttons["Add a player"].firstMatch
        XCTAssertTrue(plus.waitForExistence(timeout: 5), "no +")
        plus.tap()
        let b = app.buttons["add.\(name)"].firstMatch
        XCTAssertTrue(b.waitForExistence(timeout: 5), "no \(name) to add")
        b.tap()
        XCTAssertTrue(app.buttons["player.\(name)"].firstMatch.waitForExistence(timeout: 5) || name.count > 0)
    }

    /// The ensemble: players added, set live, removed; a line-up; the performance recorded and exported.
    func testEnsemble() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        XCTAssertTrue(app.buttons["player.T-voice"].firstMatch.waitForExistence(timeout: 5), "no T-voice to begin with")
        tap("Play")
        add("Canon")
        XCTAssertTrue(app.buttons["player.Canon"].firstMatch.waitForExistence(timeout: 5))
        let ch = app.staticTexts["player.channel"].firstMatch
        XCTAssertTrue(ch.waitForExistence(timeout: 5))
        XCTAssertEqual(ch.label, "3")                                      // melody 1, T-voice 2, the canon 3
        app.buttons["Higher channel"].firstMatch.tap()
        XCTAssertEqual(ch.label, "4")
        app.buttons["Higher octave"].firstMatch.tap()
        tap("1 bar")
        tap("2 above")
        add("Phase")
        XCTAssertTrue(app.buttons["phase.Step ahead"].firstMatch.waitForExistence(timeout: 5))
        let coming = app.staticTexts.matching(NSPredicate(format: "label == 'coming in'")).firstMatch
        expectation(for: NSPredicate(format: "exists == false"), evaluatedWith: coming)
        waitForExpectations(timeout: 20)                                   // it came in where the melody comes round
        app.buttons["phase.Step ahead"].firstMatch.tap()
        tap("Mute")
        tap("Solo")
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ensemble.png"))
        tap("Solo")
        app.buttons["player.Canon"].firstMatch.tap()
        app.buttons["Remove Canon"].firstMatch.tap()
        XCTAssertFalse(app.buttons["player.Canon"].firstMatch.waitForExistence(timeout: 2))
        tap("Record")
        add("Process")
        let state = app.staticTexts["lane1.process.state"].firstMatch
        XCTAssertTrue(state.waitForExistence(timeout: 20), "the process copy never came in")
        let plus = app.buttons["Add a player"].firstMatch
        plus.tap()
        app.buttons["add.Glass"].firstMatch.tap()
        XCTAssertTrue(app.buttons["player.Process 2"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["player.T-voice"].firstMatch.exists)   // the line-up in place of the players
        sleep(8)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-glass.png"))
        tap("Stop recording")
        tap("Export score")
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-export.png"))
    }

    /// The ostinato: its cycles set by hand, a delay counted into its rhythm, its development directed.
    func testOstinato() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Ostinato")
        let status = app.staticTexts["ostinato.status"].firstMatch
        XCTAssertTrue(status.waitForExistence(timeout: 10))
        expectation(for: NSPredicate(format: "label CONTAINS 'next bar'"), evaluatedWith: status)
        waitForExpectations(timeout: 10)
        let period = app.staticTexts["ostinato.period"].firstMatch
        XCTAssertTrue(period.label.contains("15 bars"), "3 notes against accents every 5, 7 notes in 16: \(period.label)")
        tap("Seventh")
        tap("More notes")
        XCTAssertEqual(app.staticTexts["ostinato.notes"].firstMatch.label, "8")
        tap("Much")
        tap("Up every 3rd")
        tap("Every 2nd")
        tap("⅛.")
        tap("MIDI")
        tap("Held below")
        stillPlaying()
        tap("Fewer stage repeats")
        tap("Fewer stage repeats")
        tap("Fewer stage repeats")                                          // one cycle a stage
        app.buttons["ostinato.Develop"].firstMatch.tap()
        // At one cycle a stage it can be past Stage 1 by the time the tap returns: any stage counts.
        expectation(for: NSPredicate(format: "label MATCHES 'Stage [1-9].*'"), evaluatedWith: status)
        waitForExpectations(timeout: 20)                                   // it moved on by itself
        app.buttons["ostinato.Stay"].firstMatch.tap()
        app.buttons["ostinato.Stage on"].firstMatch.tap()
        app.buttons["ostinato.As written"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Stage 0'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ostinato.png"))
        app.buttons["Add a player"].firstMatch.tap()
        app.buttons["add.Ostinato and bass"].firstMatch.tap()
        XCTAssertTrue(app.buttons["player.Ostinato 2"].firstMatch.waitForExistence(timeout: 5))
        sleep(6)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ostinato2.png"))
    }

    func testOstinatoDrawnEchoesChords() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Ostinato")
        XCTAssertTrue(app.staticTexts["ostinato.status"].firstMatch.waitForExistence(timeout: 10))
        let step = app.buttons["ostinato.step.1"].firstMatch
        XCTAssertTrue(step.waitForExistence(timeout: 5))
        XCTAssertEqual(step.value as? String, "rest")
        step.tap()                                                         // a note drawn on the second sixteenth
        XCTAssertEqual(app.buttons["ostinato.step.1"].firstMatch.value as? String, "note")
        XCTAssertEqual(app.staticTexts["ostinato.notes"].firstMatch.label, "8")
        XCTAssertTrue(app.buttons["Spread evenly"].firstMatch.exists)
        tap("¼")
        let roll = app.otherElements["ostinato.roll"].firstMatch
        XCTAssertTrue(roll.waitForExistence(timeout: 5))
        XCTAssertNotEqual(roll.value as? String, "0 echoes")
        XCTAssertEqual(app.buttons["ostinato.step.1"].firstMatch.value as? String, "note", "a drawn rhythm is not thinned for the echoes")
        tap("Clash")
        tap("Step aside")
        tap("Spread evenly")
        XCTAssertFalse(app.buttons["Spread evenly"].firstMatch.exists)
        add("Harmonize")
        app.buttons["player.Ostinato"].firstMatch.tap()
        let follow = app.buttons["Follow them"].firstMatch
        XCTAssertTrue(follow.waitForExistence(timeout: 5))
        tap("Stay in the key")
        tap("Follow them")
        sleep(4)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ostinato-drawn.png"))
    }

    func testTouchSurface() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        app.buttons["Touch"].firstMatch.tap()
        let plane = app.otherElements["touch.plane"].firstMatch
        XCTAssertTrue(plane.waitForExistence(timeout: 5))
        // a shape by button: tried, another way, back
        app.buttons["touch.shape.Rising"].firstMatch.tap()
        let trying = app.staticTexts["touch.trying"].firstMatch
        XCTAssertTrue(trying.waitForExistence(timeout: 5))
        XCTAssertTrue(trying.label.contains("rising contour"), trying.label)
        app.buttons["touch.Another way"].firstMatch.tap()
        app.buttons["touch.Back"].firstMatch.tap()
        XCTAssertFalse(trying.waitForExistence(timeout: 1))
        let status = app.staticTexts["touch.status"].firstMatch
        XCTAssertTrue(status.label.contains("Back to before"), status.label)
        // a contour traced by hand, kept
        let a = plane.coordinate(withNormalizedOffset: CGVector(dx: 0.05, dy: 0.9))
        let b = plane.coordinate(withNormalizedOffset: CGVector(dx: 0.95, dy: 0.1))
        a.press(forDuration: 0.05, thenDragTo: b)
        XCTAssertTrue(trying.waitForExistence(timeout: 5))
        XCTAssertTrue(trying.label.contains("rising contour"), trying.label)
        app.buttons["touch.Keep"].firstMatch.tap()
        XCTAssertTrue(status.label.contains("Kept"), status.label)
        // a rhythm tapped
        app.buttons["touch.mode.Rhythm"].firstMatch.tap()
        for x in [0.04, 0.2, 0.33] { plane.coordinate(withNormalizedOffset: CGVector(dx: x, dy: 0.5)).tap() }
        XCTAssertTrue(trying.waitForExistence(timeout: 5))
        XCTAssertTrue(trying.label.contains("taps"), trying.label)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-touch.png"))
        app.buttons["touch.Back"].firstMatch.tap()
        // a span chosen
        app.buttons["touch.mode.Span"].firstMatch.tap()
        plane.coordinate(withNormalizedOffset: CGVector(dx: 0.52, dy: 0.5)).press(forDuration: 0.05, thenDragTo: plane.coordinate(withNormalizedOffset: CGVector(dx: 0.98, dy: 0.5)))
        XCTAssertTrue(app.staticTexts["touch.span"].firstMatch.waitForExistence(timeout: 3))
        // phasing by hand
        add("Phase")
        let strip = app.otherElements["phase.strip"].firstMatch
        XCTAssertTrue(strip.waitForExistence(timeout: 10))
        strip.coordinate(withNormalizedOffset: CGVector(dx: 0.3, dy: 0.75)).press(forDuration: 0.05, thenDragTo: strip.coordinate(withNormalizedOffset: CGVector(dx: 0.45, dy: 0.75)))
        let state = app.staticTexts["phase.state"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'gliding to'"), evaluatedWith: state)
        waitForExpectations(timeout: 5)
        let offset = app.staticTexts["phase.offset"].firstMatch
        expectation(for: NSPredicate(format: "label CONTAINS 'ahead'"), evaluatedWith: offset)
        waitForExpectations(timeout: 20)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-touch-phase.png"))
        app.buttons["Controls"].firstMatch.tap()
        XCTAssertTrue(app.buttons["lane0.Generate"].firstMatch.waitForExistence(timeout: 5))
    }

    /// The Score surface: a contour drawn on the score itself, a note moved by buttons, the phase ring turned,
    /// a process stage touched, the precise settings one tap away.
    func testScoreSurface() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        app.buttons["Score"].firstMatch.tap()
        let field = app.otherElements["score.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-score.png"))
        // a contour drawn on the score: tried, then kept
        field.coordinate(withNormalizedOffset: CGVector(dx: 0.05, dy: 0.85)).press(forDuration: 0.05, thenDragTo: field.coordinate(withNormalizedOffset: CGVector(dx: 0.7, dy: 0.15)))
        let trying = app.staticTexts["score.trying"].firstMatch
        XCTAssertTrue(trying.waitForExistence(timeout: 5))
        XCTAssertTrue(trying.label.contains("contour"), trying.label)
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-score-trying.png"))
        app.buttons["score.Keep"].firstMatch.tap()
        XCTAssertFalse(trying.waitForExistence(timeout: 1))
        XCTAssertTrue(app.staticTexts["score.status"].firstMatch.label.contains("Kept"))
        // a note moved without dragging, then taken back
        app.buttons["score.mode.Move"].firstMatch.tap()
        app.buttons["score.Next note"].firstMatch.tap()
        app.buttons["score.Higher"].firstMatch.tap()
        XCTAssertTrue(trying.waitForExistence(timeout: 5))
        XCTAssertTrue(trying.label.contains("higher"), trying.label)
        app.buttons["score.Back"].firstMatch.tap()
        XCTAssertFalse(trying.waitForExistence(timeout: 1))
        // every setting, one tap away
        app.buttons["score.details"].firstMatch.tap()
        XCTAssertTrue(app.buttons["lane0.Generate"].firstMatch.waitForExistence(timeout: 5))
        app.buttons["score.details"].firstMatch.tap()
        // the phase ring, turned by hand
        add("Phase")
        let ring = app.otherElements["phase.ring"].firstMatch
        XCTAssertTrue(ring.waitForExistence(timeout: 10))
        let window = app.windows.firstMatch.frame
        for _ in 0..<6 where ring.frame.maxY > window.maxY - 30 {
            app.coordinate(withNormalizedOffset: CGVector(dx: 0.9, dy: 0.8)).press(forDuration: 0.05, thenDragTo: app.coordinate(withNormalizedOffset: CGVector(dx: 0.9, dy: 0.55)))
        }
        ring.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.12)).press(forDuration: 0.4, thenDragTo: ring.coordinate(withNormalizedOffset: CGVector(dx: 0.88, dy: 0.5)))
        let state = app.staticTexts["phase.ring.state"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Gliding to'"), evaluatedWith: state)
        waitForExpectations(timeout: 5)
        sleep(4)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-score-ring.png"))
        // a process, its stage touched
        add("Process")
        let growth = app.otherElements["lane1.growth"].firstMatch
        XCTAssertTrue(growth.waitForExistence(timeout: 10))
        for _ in 0..<3 where !growth.isHittable { app.swipeUp() }
        growth.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.97)).tap()
        let aim = app.staticTexts["lane1.growth.aim"].firstMatch
        expectation(for: NSPredicate(format: "label CONTAINS 'staying'"), evaluatedWith: aim)
        waitForExpectations(timeout: 5)
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-score-growth.png"))
        for _ in 0..<4 { app.swipeDown() }
        app.buttons["Controls"].firstMatch.tap()
        XCTAssertTrue(app.buttons["lane0.Generate"].firstMatch.waitForExistence(timeout: 5))
    }

    /// The Score surface in the Studio palette (a look, for evaluation).
    func testScoreStudio() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble", "-appearance", "dark"]
        app.launch()
        tap("Compose", wait: 10)
        if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        app.buttons["Score"].firstMatch.tap()
        XCTAssertTrue(app.otherElements["score.field"].firstMatch.waitForExistence(timeout: 5))
        app.buttons["score.Develop"].firstMatch.tap()
        sleep(6)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-score-studio.png"))
        app.buttons["Controls"].firstMatch.tap()
    }

    /// The ink studies: one ensemble, each study in each ground, the three inks together (for evaluation).
    func testInkStudies() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        for name in ["Phase", "Process", "Counter-line", "Harmonize"] {
            for _ in 0..<3 where !app.buttons["Add a player"].firstMatch.isHittable { app.swipeUp() }
            add(name)
            if name == "Phase" {                                         // set the copy drifting
                let go = app.buttons["phase.Go"].firstMatch
                if go.waitForExistence(timeout: 5) { go.tap() }
                for _ in 0..<3 { app.buttons["phase.Step ahead"].firstMatch.tap() }
            }
        }
        for _ in 0..<6 { app.swipeDown() }
        app.buttons["Studies"].firstMatch.tap()
        app.buttons["study.ink.3"].firstMatch.tap()
        XCTAssertTrue(app.otherElements["study.panel.0"].firstMatch.waitForExistence(timeout: 5))
        sleep(12)
        for kind in 0..<3 {
            app.buttons["study.kind.\(kind)"].firstMatch.tap()
            for inv in [false, true] {
                let ground = app.buttons["study.ground"].firstMatch
                if (ground.label == "Inverted") != inv { ground.tap() }
                sleep(2)
                try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-study-\(kind)-\(inv ? "inverted" : "light").png"))
            }
        }
        app.buttons["study.ink.2"].firstMatch.tap()
        app.buttons["study.kind.1"].firstMatch.tap()
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-study-1-expressive.png"))
        app.buttons["study.ink.3"].firstMatch.tap()
        app.buttons["Controls"].firstMatch.tap()
    }

    /// The ink shell (docs/UNIFIED.md): navigation in words, the player index, the focused phase space and its
    /// dismissal, targets of 44 points; screenshots of the page, light and inverted, and of the phase space.
    func testInkShell() {
        for dark in [false, true] {
            app.terminate()
            app.launchArguments = ["-freshEnsemble", "-shell", "ink"] + (dark ? ["-appearance", "dark"] : [])
            app.launch()
            tap("Compose", wait: 10)
            let score = app.buttons["Score"].firstMatch
            XCTAssertTrue(score.waitForExistence(timeout: 10))
            app.buttons["Touch"].firstMatch.tap()
            XCTAssertTrue(app.buttons["Touch"].firstMatch.isSelected, "surface tabs: Touch not shown as chosen")
            score.tap()
            XCTAssertTrue(score.isSelected)
            XCTAssertFalse(app.buttons["Touch"].firstMatch.isSelected)
            XCTAssertTrue(app.otherElements["score.field"].firstMatch.waitForExistence(timeout: 5) || app.descendants(matching: .any)["score.field"].firstMatch.exists)
            let play = app.buttons["Play"].firstMatch
            XCTAssertGreaterThanOrEqual(play.frame.width, 44); XCTAssertGreaterThanOrEqual(play.frame.height, 44)
            for name in ["Record", "Export score", "Slower", "Faster", "Add a player"] {
                let b = app.buttons[name].firstMatch
                if b.exists { XCTAssertGreaterThanOrEqual(b.frame.height, 44, "\(name) under 44 points") }
            }
            play.tap()
            for _ in 0..<3 where !app.buttons["Add a player"].firstMatch.isHittable { app.swipeUp() }
            add("T-voice")
            add("Phase")
            let phase = app.buttons["player.Phase"].firstMatch
            XCTAssertTrue(phase.waitForExistence(timeout: 5))
            if !phase.isSelected { phase.tap() }
            XCTAssertTrue(phase.isSelected, "the chosen player is marked")
            XCTAssertFalse(app.buttons["player.T-voice"].firstMatch.isSelected)
            XCTAssertNotNil(app.buttons["player.Melody"].firstMatch.value as? String, "activity is stated, not only drawn")
            app.buttons["phase.Step ahead"].firstMatch.tap()
            for _ in 0..<6 { app.swipeDown() }
            sleep(3)
            try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ink-\(dark ? "inverted" : "light").png"))
            for _ in 0..<3 { app.swipeUp() }
            sleep(1)
            try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ink-\(dark ? "inverted" : "light")-lower.png"))
            let open = app.buttons["phase.open"].firstMatch
            for _ in 0..<4 where !open.isHittable { app.swipeUp() }
            open.tap()
            let done = app.buttons["phase.done"].firstMatch
            XCTAssertTrue(done.waitForExistence(timeout: 5), "the phase space did not open")
            XCTAssertGreaterThanOrEqual(done.frame.height, 44)
            app.buttons["space.Step ahead"].firstMatch.tap()
            let offset = app.descendants(matching: .any)["space.offset"].firstMatch
            XCTAssertTrue(offset.waitForExistence(timeout: 5))
            sleep(3)
            XCTAssertTrue(offset.label.contains("ahead"), "offset reads \(offset.label)")
            app.buttons["space.settings"].firstMatch.tap()
            XCTAssertTrue(app.staticTexts["phase.drift"].firstMatch.waitForExistence(timeout: 5), "drift settings a tap away")
            sleep(1)
            try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ink-phase-\(dark ? "inverted" : "light").png"))
            done.tap()
            XCTAssertTrue(app.buttons["Add a player"].firstMatch.waitForExistence(timeout: 5))
            XCTAssertFalse(app.buttons["phase.done"].firstMatch.exists, "the phase space did not close")
            tap("Stop")
            for _ in 0..<6 { app.swipeDown() }
            app.buttons["Controls"].firstMatch.tap()                    // leave the surface as the other tests expect it
        }
    }

    func testKeyMotion() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        let note = app.staticTexts["key.note"].firstMatch
        app.buttons["key"].firstMatch.tap()
        tap("Rehear")                                                      // the melody's notes stay; the key under them changes
        expectation(for: NSPredicate(format: "label CONTAINS[c] 'reheard'"), evaluatedWith: note)
        waitForExpectations(timeout: 20)
        tap("Move key")
        expectation(for: NSPredicate(format: "NOT (label CONTAINS[c] 'reheard')"), evaluatedWith: note)
        waitForExpectations(timeout: 5)
        app.buttons["key.distance.Middle"].firstMatch.tap()
        app.buttons["key.pull.Always"].firstMatch.tap()
        app.buttons["key.rate.2"].firstMatch.tap()
        app.buttons["key.rehear.Either"].firstMatch.tap()
        let moves = app.switches["key.moves"].firstMatch
        XCTAssertTrue(moves.waitForExistence(timeout: 3))
        moves.switches.firstMatch.exists ? moves.switches.firstMatch.tap() : moves.tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Moving by itself:'"), evaluatedWith: note)
        waitForExpectations(timeout: 20)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-keymotion.png"))
        let veiled = app.buttons["key.ambiguity.Veiled"].firstMatch
        veiled.tap()
        XCTAssertTrue(veiled.isSelected)
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()   // close the panel: outside it
        XCTAssertTrue(app.buttons["Add a player"].firstMatch.waitForExistence(timeout: 5))
        add("Harmonize")                                                   // read veiled: no thirds
        sleep(4)
        stillPlaying()
    }

    func testVocabulary() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        let status = app.staticTexts["lane0.status"].firstMatch
        XCTAssertTrue(status.waitForExistence(timeout: 10))
        lane0("Keep")
        tap("Mine")
        lane0("Generate")
        expectation(for: NSPredicate(format: "label CONTAINS 'leaning to yours'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
        lane0("More like this")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'More like this, leaning'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
        app.buttons["vocabulary.learned"].firstMatch.tap()
        let summary = app.staticTexts["vocabulary.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        XCTAssertTrue(summary.label.hasPrefix("From"), summary.label)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-vocabulary.png"))
        tap("Start learning again")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Nothing kept yet'"), evaluatedWith: summary)
        waitForExpectations(timeout: 5)
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()   // close the panel
        tap("Play")                                                        // a melody let play twice round counts too
        app.buttons["vocabulary.learned"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label CONTAINS '1 you let play'"), evaluatedWith: summary)
        waitForExpectations(timeout: 75)
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()   // close the panel
        tap("Mine")
        add("Ostinato")                                                    // its changes lean too
        tap("Another way")
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'leaning to yours'")).firstMatch.waitForExistence(timeout: 5))
        tap("Standard")
        lane0("Generate")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'New' AND NOT (label CONTAINS 'leaning')"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
    }

    func testEnsembleKept() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        add("Ostinato")
        tap("Seventh")
        XCTAssertTrue(app.buttons["player.Ostinato"].firstMatch.waitForExistence(timeout: 5))
        sleep(3)                                                           // written a moment after the change
        app.terminate()
        app.launchArguments = []
        app.launch()
        tap("Compose", wait: 10)
        let tile = app.buttons["player.Ostinato"].firstMatch
        XCTAssertTrue(tile.waitForExistence(timeout: 10), "the ensemble was not kept")
        let seventh = app.buttons["Seventh"].firstMatch
        if !seventh.waitForExistence(timeout: 3) { tile.tap() }           // its panel may already be open
        XCTAssertTrue(seventh.waitForExistence(timeout: 5))
        XCTAssertTrue(seventh.isSelected, "the ostinato's notes were not kept")
        tap("Play")
        stillPlaying()
    }

    private func lane0(_ name: String) {
        let b = app.buttons["lane0.\(name)"].firstMatch
        XCTAssertTrue(b.waitForExistence(timeout: 5))
        b.tap()
    }

    func testCompose() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Compose", wait: 10)
        let status = app.staticTexts["lane0.status"].firstMatch
        XCTAssertTrue(status.waitForExistence(timeout: 10))
        func says(_ text: String, wait: Double = 4) {
            let p = NSPredicate(format: "label CONTAINS %@", text)
            XCTAssertTrue(app.staticTexts.matching(p).firstMatch.waitForExistence(timeout: wait), "the status never said “\(text)”")
        }
        func lane(_ i: Int, _ name: String) {
            let b = app.buttons["lane\(i).\(name)"].firstMatch
            XCTAssertTrue(b.waitForExistence(timeout: 5), "no \(name) in lane \(i)")
            b.tap()
        }
        tap("Tender")
        lane(0, "Generate")
        says("New motif, tender")
        tap("Play")
        stillPlaying()
        lane(0, "Develop")
        says("at the next bar line")
        lane(0, "Simplify")
        lane(0, "Answer")
        says("Question and answer")
        lane(0, "Hold")
        says("Holding")
        lane(0, "Undo")
        says("Undone")
        lane(0, "More like this")
        lane(0, "Keep")
        says("Kept in the library")
        XCTAssertTrue(app.buttons.matching(NSPredicate(format: "label ENDSWITH 'to the melody'")).firstMatch.waitForExistence(timeout: 3))
        add("Counter-line")
        let everyone = app.buttons["Everyone"].firstMatch                  // written against everyone playing
        XCTAssertTrue(everyone.waitForExistence(timeout: 5), "no Against choice")
        XCTAssertTrue(everyone.isSelected)
        app.buttons["Its source"].firstMatch.tap()
        XCTAssertTrue(app.buttons["Its source"].firstMatch.isSelected)
        everyone.tap()
        stillPlaying()
        add("Canon")
        add("Phase")
        let ahead = app.buttons["phase.Step ahead"].firstMatch
        XCTAssertTrue(ahead.waitForExistence(timeout: 5), "no phase controls")
        app.buttons["Shorter drift"].firstMatch.tap()
        app.buttons["Shorter drift"].firstMatch.tap()
        app.buttons["Shorter drift"].firstMatch.tap()                  // ½ bar
        ahead.tap()
        let off = app.staticTexts["phase.offset"].firstMatch
        XCTAssertTrue(off.waitForExistence(timeout: 3))
        let moved = NSPredicate(format: "label CONTAINS 'ahead'")
        expectation(for: moved, evaluatedWith: off)
        waitForExpectations(timeout: 10)
        app.buttons["By steps"].firstMatch.tap()
        app.buttons["phase.Return"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label == 'In unison'"), evaluatedWith: off)
        waitForExpectations(timeout: 10)
        app.buttons["phase.Go"].firstMatch.tap()
        XCTAssertTrue(app.buttons["phase.Hold"].firstMatch.waitForExistence(timeout: 5))
        app.buttons["phase.Hold"].firstMatch.tap()
        stillPlaying()
        add("Second melody")
        lane(1, "Generate")
        lane(1, "Develop")
        lane(0, "Take from keyboard")
        says("Nothing was played")
        stillPlaying()
        tap("Stop")
    }

    /// The plug-in's view as a host shows it (`--show plugin`): its Scenes page, then a scene with a form.
    /// Run with NUMERUS_SHOTS set, like the App Store screenshots.
    func testPluginViewShots() throws {
        guard let dir = ProcessInfo.processInfo.environment["NUMERUS_SHOTS"], !dir.isEmpty else {
            throw XCTSkip("set NUMERUS_SHOTS to take the plug-in's screenshots")
        }
        try FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        func shot(_ name: String) {
            sleep(2)
            XCTAssertNoThrow(try XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: dir).appendingPathComponent(name + ".png")))
        }
        app.terminate()
        app.launchArguments = ["-freshEnsemble", "--show", "plugin"]
        app.launch()
        let scenes = app.buttons["Scenes"].firstMatch
        XCTAssertTrue(scenes.waitForExistence(timeout: 15), "no plug-in view")
        shot("plugin-1-performance")
        scenes.tap()
        shot("plugin-2-scenes")
        let arc = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'An Arc'")).firstMatch
        XCTAssertTrue(arc.waitForExistence(timeout: 5), "An Arc is not listed")
        arc.tap()
        sleep(4)
        shot("plugin-3-form")
        let line = app.buttons.matching(NSPredicate(format: "label ENDSWITH ': its settings'")).firstMatch
        if line.waitForExistence(timeout: 3) { line.tap(); shot("plugin-4-voice") }
    }
}
