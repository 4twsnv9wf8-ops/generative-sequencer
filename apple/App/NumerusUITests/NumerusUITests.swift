import XCTest

/// Taps through the app as a person would, stage by stage (Line, Arrange, Form, Perform, Library), from a
/// fresh ensemble. Each edit must leave the music playing.
final class NumerusUITests: XCTestCase {
    private var app: XCUIApplication!

    override func setUp() {
        continueAfterFailure = false
        app = XCUIApplication()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
    }

    private func button(_ label: String) -> XCUIElement { app.buttons[label].firstMatch }
    private func tap(_ label: String, wait: Double = 5, file: StaticString = #filePath, line: UInt = #line) {
        let b = button(label)
        XCTAssertTrue(b.waitForExistence(timeout: wait), "no button “\(label)”", file: file, line: line)
        b.tap()
    }
    /// Directions given on Perform, then back to the stage the test was on (Line or Arrange).
    private func onStage(_ labels: String..., file: StaticString = #filePath, line: UInt = #line) {
        let back = button("Line").isSelected ? "Line" : "Arrange"
        tap("Perform", file: file, line: line)
        for l in labels { tap(l, file: file, line: line) }
        tap(back, file: file, line: line)
    }
    /// To a stage, if not already there.
    private func to(_ stage: String, file: StaticString = #filePath, line: UInt = #line) {
        if !button(stage).waitForExistence(timeout: 10) || !button(stage).isSelected { tap(stage, wait: 10, file: file, line: line) }
    }
    private func stillPlaying(file: StaticString = #filePath, line: UInt = #line) {
        XCTAssertTrue(button("Stop").waitForExistence(timeout: 3), "the scene stopped", file: file, line: line)
    }

    /// A piece: the Compose ensemble saved under a name, changed, then opened again from Scenes as it was saved.
    func testPieces() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        to("Arrange")
        app.buttons["Add a player"].firstMatch.tap()
        app.buttons["add.Phase pair"].firstMatch.tap()
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        app.buttons["Save the piece"].firstMatch.tap()
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "UI piece")
        app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap()
        let piece = app.staticTexts["compose.piece"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'UI piece'"), evaluatedWith: piece)
        waitForExpectations(timeout: 5)
        add("Canon")
        XCTAssertTrue(app.buttons["player.Canon"].firstMatch.waitForExistence(timeout: 5))
        tap("Library")
        let row = app.buttons["piece.UI piece"].firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: 5), "the piece is not listed")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-pieces.png"))
        row.tap()
        XCTAssertTrue(button("Line").waitForExistence(timeout: 10) && button("Line").isSelected, "the piece did not open on Line")
        to("Arrange")
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 10), "the piece did not open")
        XCTAssertFalse(app.buttons["player.Canon"].firstMatch.exists, "the piece opened with a player added after it was saved")
        stillPlaying()
        tap("Library")
        row.press(forDuration: 1.2)
        tap("Delete…")
        let confirm = app.buttons.matching(NSPredicate(format: "label == 'Delete'")).firstMatch
        XCTAssertTrue(confirm.waitForExistence(timeout: 3))
        confirm.tap()
        XCTAssertFalse(row.waitForExistence(timeout: 2) && row.isHittable, "the piece is still listed")
        tap("Line")
    }

    /// Save's shuffle puts in a name chosen at random, another each time, and the piece is saved under it.
    func testPieceName() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        tap("Save the piece")
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        let shuffle = app.buttons["ask.suggest"].firstMatch
        XCTAssertTrue(shuffle.waitForExistence(timeout: 5))
        let before = field.value as? String ?? ""
        shuffle.tap()
        let first = field.value as? String ?? ""
        XCTAssertFalse(first.isEmpty)
        XCTAssertNotEqual(first, before)
        shuffle.tap()
        let second = field.value as? String ?? ""
        XCTAssertFalse(second.isEmpty)
        XCTAssertNotEqual(second, first)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-piecename.png"))
        app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap()
        let m = app.staticTexts["app.message"].firstMatch
        XCTAssertTrue(m.waitForExistence(timeout: 5))
        XCTAssertEqual(m.label, "Saved “\(second)”")
    }

    /// Saving that fails (`-failWrites`: every write fails, as a full disk would): never reported as saved, nothing
    /// added to the Library, the copy saved before kept; a passage not kept says so. Then, writing again, the Library
    /// read afresh holds the piece as first saved, and nothing of the failed saves.
    func testSaveFailure() {
        func save(_ name: String) {
            tap("Save the piece")
            let field = app.textFields["ask.field"].firstMatch
            XCTAssertTrue(field.waitForExistence(timeout: 5))
            replaceText(field, with: name)
            app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap()
        }
        func message(_ prefix: String, file: StaticString = #filePath, line: UInt = #line) {
            let m = app.staticTexts["app.message"].firstMatch
            XCTAssertTrue(m.waitForExistence(timeout: 5), "no message", file: file, line: line)
            XCTAssertTrue(m.label.hasPrefix(prefix), "“\(m.label)” is not “\(prefix)…”", file: file, line: line)
            m.tap()
        }
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        save("Kept piece")
        message("Saved “Kept piece”")

        app.terminate()
        app.launchArguments = ["-freshEnsemble", "-failWrites"]
        app.launch()
        tap("Line", wait: 10)
        add("Canon")
        save("Kept piece")                                   // over the one saved: fails, that one kept
        message("Not saved: “Kept piece” could not be written")
        save("Lost piece")                                   // a new one: fails, nothing added
        message("Not saved: “Lost piece” could not be written")
        tap("Library")
        XCTAssertTrue(app.buttons["piece.Kept piece"].firstMatch.waitForExistence(timeout: 5), "the piece saved before is gone")
        XCTAssertFalse(app.buttons["piece.Lost piece"].firstMatch.exists, "a piece not written is listed")
        tap("Play")
        tap("Perform")
        tap("Keep this passage")
        let status = app.staticTexts["passage.status"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Not kept: the passage could not be written'"), evaluatedWith: status)
        waitForExpectations(timeout: 10)
        tap("Stop")

        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Library", wait: 10)
        let kept = app.buttons["piece.Kept piece"].firstMatch
        XCTAssertTrue(kept.waitForExistence(timeout: 5), "the piece saved before is gone")
        XCTAssertFalse(app.buttons["piece.Lost piece"].firstMatch.exists, "a piece not written is listed")
        kept.tap()
        to("Arrange")
        XCTAssertTrue(app.buttons["player.Melody"].firstMatch.waitForExistence(timeout: 10), "the piece did not open")
        XCTAssertFalse(app.buttons["player.Canon"].firstMatch.exists, "the piece holds what a failed save had")
        tap("Library")
        kept.press(forDuration: 1.2)
        tap("Delete…")
        let confirm = app.buttons.matching(NSPredicate(format: "label == 'Delete'")).firstMatch
        XCTAssertTrue(confirm.waitForExistence(timeout: 3))
        confirm.tap()
    }

    /// Performance as the stage for the Compose piece: its players, mute and solo there and on Compose, no scene saving.
    func testStage() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        to("Arrange")
        app.buttons["Add a player"].firstMatch.tap()
        app.buttons["add.Phase pair"].firstMatch.tap()
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        tap("Play")
        tap("Perform")
        XCTAssertTrue(app.staticTexts["stage.piece"].firstMatch.waitForExistence(timeout: 5), "no piece on the stage")
        XCTAssertTrue(app.otherElements["stage.Melody"].firstMatch.exists || app.staticTexts["stage.Melody"].firstMatch.exists, "no Melody row")
        XCTAssertFalse(beginning("Save…").exists, "the stage saves scenes")
        stillPlaying()
        // the tempo dragged up, the meter to 5/4 (the music goes on), a key chosen outright
        let tempo = app.descendants(matching: .any)["drag.Tempo"].firstMatch
        XCTAssertTrue(tempo.waitForExistence(timeout: 5))
        let from = tempo.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
        from.press(forDuration: 0.05, thenDragTo: from.withOffset(CGVector(dx: 0, dy: -80)))
        XCTAssertTrue((tempo.value as? String ?? "").hasPrefix("100"), "tempo after the drag: \(tempo.value ?? "")")
        // conducting the phasing copy: a step ahead lands (after a meter change and after a key change too)
        let phase = app.staticTexts["conduct.Phase"].firstMatch
        XCTAssertTrue(phase.waitForExistence(timeout: 5), "no conducting under Phase")
        func steps(_ word: String, to label: String, _ when: String) {
            tap("Phase: \(word)")
            var at = ""
            for _ in 0..<50 where !at.hasPrefix(label) { at = phase.label; usleep(300_000) }
            XCTAssertTrue(at.hasPrefix(label), "Phase \(when): \(at)")
        }
        steps("ahead", to: "1 step ahead", "first")
        tap("More beats")
        let meter = app.descendants(matching: .any)["drag.Meter"].firstMatch
        expectation(for: NSPredicate(format: "value BEGINSWITH '5 beats'"), evaluatedWith: meter)
        waitForExpectations(timeout: 3)
        sleep(4)
        stillPlaying()
        // a new meter starts the music again from its start: the copy in unison, then directed again
        XCTAssertTrue(phase.label.hasPrefix("In unison"), "after the meter: \(phase.label)")
        steps("ahead", to: "1 step ahead", "after the meter")
        app.buttons["key"].firstMatch.tap()
        app.buttons["key.tonic.2"].firstMatch.tap()                            // D
        app.buttons["key.mode.dorian"].firstMatch.tap()
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()   // close the panel: outside it
        XCTAssertTrue(app.buttons["key.mode.dorian"].firstMatch.waitForNonExistence(timeout: 3), "the key panel stayed open")
        let key = app.buttons["key"].firstMatch
        var seen = ""
        for _ in 0..<40 where !seen.contains("D Dorian") { seen = key.label; usleep(300_000) }
        XCTAssertTrue(seen.contains("D Dorian"), "the key: \(seen)")
        sleep(4)
        stillPlaying()
        steps("back", to: "In unison", "after the key")
        tap("Hold all")
        tap("Return all")
                tap("Mute Phase")
        XCTAssertTrue(button("Unmute Phase").waitForExistence(timeout: 3))
        tap("Solo Melody")
        XCTAssertTrue(button("End the solo").waitForExistence(timeout: 3))
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-stage.png"))
        tap("End the solo")
        tap("Unmute Phase")
        tap("Arrange")
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        stillPlaying()
        tap("Library")
        XCTAssertTrue(app.staticTexts["Your pieces"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.staticTexts["Your scenes"].firstMatch.exists, "the old scenes are still listed")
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

    func testPreviewSoundChoice() {
        tap("Play")                                                   // while it plays, as it is used
        for name in ["Soft mallets", "Sine", "Electric piano"] {        // ends as the default
            tap("Settings")
            tap(name)
            sleep(1)
            tap("Settings")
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
        tap("Perform")
        tap("Changes: on the next bar")
        tap("On the next beat")
        sleep(1)
        XCTAssertTrue(button("Changes: on the next beat").waitForExistence(timeout: 3))
        tap("Changes: on the next beat")
        tap("On the next bar")
    }

    /// The App Store's screenshots: run only with NUMERUS_SHOTS set to a folder (TEST_RUNNER_NUMERUS_SHOTS=…
    /// on the xcodebuild line), on a 13-inch iPad simulator. Each stage is shot while the piece plays.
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
        // a piece put in the Library beforehand (docs/APPSTORE.md), if there is one: chords, players and a form
        tap("Library", wait: 10)
        let piece = app.buttons["piece.\(ProcessInfo.processInfo.environment["NUMERUS_SHOTS_PIECE"] ?? "Sections")"].firstMatch
        if piece.waitForExistence(timeout: 5) { piece.tap() }
        to("Line")
        tap("Play")
        stillPlaying()
        shot("1-line")
        tap("Arrange"); shot("2-arrange")
        tap("Form"); shot("3-form")
        tap("Perform"); shot("4-perform")
        tap("Library"); shot("5-library")
        tap("Perform")
        // Drift on its orbits: the line, two of its bars, and notes, each at its own period (if there is voice room)
        tap("Arrange")
        let plus = app.buttons["Add a player"].firstMatch
        guard plus.waitForExistence(timeout: 5) else { return }
        plus.tap()
        let drift = app.buttons["add.Drift"].firstMatch
        guard drift.waitForExistence(timeout: 5) else { return }
        drift.tap()
        guard app.staticTexts["drift.summary"].firstMatch.waitForExistence(timeout: 5) else { return }
        app.buttons["drift.sounds.1"].firstMatch.tap()
        app.buttons["drift.element.1"].firstMatch.tap()
        app.buttons["drift.sounds.2"].firstMatch.tap()
        if app.buttons["drift.to.1"].firstMatch.waitForExistence(timeout: 3) { app.buttons["drift.to.1"].firstMatch.tap() }
        sleep(4)                                                          // the edits land at the bar line
        tap("The orbits")
        XCTAssertTrue(app.descendants(matching: .any)["drift.orbit.0"].firstMatch.waitForExistence(timeout: 5))
        shot("6-drift")
        app.buttons["drift.keep"].firstMatch.tap()
    }

    /// The Compose page: generate, adopt at the bar line, develop, simplify, answer, hold, undo, keep, and a
    /// second voice with a phrase of its own; the music plays on throughout.
    func testHarmonizeAndKey() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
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

        tap("Perform")                                                 // the key is set on the stage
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
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()   // close the panel: outside it
        tap("Line")
        if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        let generate = app.buttons["lane0.Generate"].firstMatch
        XCTAssertTrue(generate.waitForExistence(timeout: 10), "Compose did not come back")
        generate.tap()
        stillPlaying()
    }

    func testNotation() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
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
        app.buttons["player.Melody"].firstMatch.tap()                     // its process is set on Arrange
        app.buttons["lane0.process.Grow cells"].firstMatch.tap()
        onStage("Melody: ahead")
        sleep(5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-staff3.png"))
        tap("Perform")
        tap("Export score")
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-share.png"))
    }

    func testProcess() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        func p(_ name: String) {
            to("Arrange")                                                  // the melody's process is set on Arrange
            if !app.buttons["lane0.process.\(name)"].firstMatch.exists { app.buttons["player.Melody"].firstMatch.tap() }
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
        onStage("Melody: hold")
        shows("staying")
        tap("Fewer repeats")                                               // one cycle each stage
        onStage("Melody: go")
        let before = state.label
        expectation(for: NSPredicate(format: "label != %@", before), evaluatedWith: state)
        waitForExpectations(timeout: 15)                                   // it moved on by itself
        onStage("Melody: reverse")
        shows("shrinking")
        onStage("Melody: return")
        shows("As written")
        onStage("Melody: ahead")
        shows("Cells repeated")
        p("Build up")
        shows(" notes")
        p("Another order")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-process.png"))
        onStage("Melody: return")
        shows("All ")
        onStage("Melody: back")
        shows(" of ")
        lane0("Develop")
        stillPlaying()
        p("As it is")
        XCTAssertFalse(state.waitForExistence(timeout: 2))
        stillPlaying()
    }
    /// Interference: two ostinatos and a coincidence player that sounds where they meet; a cycle moved by a
    /// sixteenth and by dragging; then a phasing copy against the melody.
    func testInterference() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        to("Arrange")
        app.buttons["Add a player"].firstMatch.tap()
        app.buttons["add.Interference"].firstMatch.tap()
        let co = app.buttons["player.Coincidence"].firstMatch
        XCTAssertTrue(co.waitForExistence(timeout: 5))
        co.tap()
        let field = app.otherElements["interference.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5), "no interference field")
        let summary = app.staticTexts["interference.summary"].firstMatch
        XCTAssertTrue(summary.label.contains("every 3 bars"), "16 and 12 sixteenths line up every 3 bars: \(summary.label)")
        // it is heard: the coincidence player sounds where the two ostinatos meet
        var heard = false, seen: [String] = []
        let until = Date().addingTimeInterval(25)
        while !heard && Date() < until {
            let v = (co.value as? String) ?? "?"
            seen.append(v)
            heard = v == "sounding"
        }
        XCTAssertTrue(heard, "the coincidence player never sounded: \(Set(seen)) over \(seen.count) reads")
        app.swipeUp(); app.swipeUp()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-interference.png"))
        let before = summary.label
        var moved = false
        for _ in 0..<6 where !moved {
            app.buttons["interference.later"].firstMatch.tap()
            moved = summary.label != before
        }
        XCTAssertTrue(moved, "moving a cycle moves the meetings: \(before)")
        // dragged: the B row, two sixteenths' worth to the left
        let y = 116.0 / 214.0
        field.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: y))
            .press(forDuration: 0.05, thenDragTo: field.coordinate(withNormalizedOffset: CGVector(dx: 0.47, dy: y)))
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-interference-moved.png"))
        stillPlaying()
        // a phasing copy against the melody, and a coincidence of the two
        app.buttons["Add a player"].firstMatch.tap()
        app.buttons["add.Phase pair"].firstMatch.tap()
        add("Coincidence")
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        XCTAssertTrue(summary.label.hasPrefix("They meet"), summary.label)
        XCTAssertTrue(app.buttons["interference.later"].firstMatch.exists, "the phasing copy can be moved")
        app.swipeUp(); app.swipeUp()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-interference-phase.png"))
        stillPlaying()
    }

    /// A player added from "+".
    /// Opens a panel's refinements (Arrange: More), if they are not open.
    private func more(_ panel: String) {
        let b = app.buttons["\(panel).more"].firstMatch
        XCTAssertTrue(b.waitForExistence(timeout: 5), "no More on \(panel)")
        for _ in 0..<3 where !b.isHittable { app.swipeUp() }
        if b.label == "More" { b.tap() }
    }
    private func add(_ name: String) {
        to("Arrange")
        let plus = app.buttons["Add a player"].firstMatch
        XCTAssertTrue(plus.waitForExistence(timeout: 5), "no +")
        plus.tap()
        let b = app.buttons["add.\(name)"].firstMatch
        XCTAssertTrue(b.waitForExistence(timeout: 5), "no \(name) to add")
        // the player is there: one more player than before (a second of a kind is numbered). The players are the
        // buttons named "player.…"; a player's settings use the same prefix, but as text.
        let players = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'player.'"))
        let before = players.count
        b.tap()
        if name == "Phase pair" {                       // a line-up: the melody and a Phase, in place of the players before
            XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5), "Phase pair did not join")
            XCTAssertEqual(players.count, 2, "Phase pair did not replace the players")
            return
        }
        let more = NSPredicate { _, _ in players.count > before }
        // a long panel can scroll the players out of view: back to the top before counting again
        if XCTWaiter().wait(for: [XCTNSPredicateExpectation(predicate: more, object: nil)], timeout: 3) != .completed {
            for _ in 0..<3 { app.swipeDown() }
        }
        XCTAssertEqual(XCTWaiter().wait(for: [XCTNSPredicateExpectation(predicate: more, object: nil)], timeout: 5), .completed,
                       "\(name) did not join: \(app.staticTexts["ensemble.noRoom"].firstMatch.exists ? app.staticTexts["ensemble.noRoom"].firstMatch.label : "no message")")
    }

    /// The ensemble: players added, set live, removed; a line-up; the performance recorded and exported.
    func testEnsemble() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        to("Arrange")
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
        for _ in 0..<21 { tap("Interval up") }                                 // an octave below to two above
        XCTAssertEqual(app.descendants(matching: .any)["canon.interval"].firstMatch.label, "2 octaves")
        XCTAssertEqual(app.staticTexts["canon.direction"].firstMatch.label, "above")
        add("Phase")
        XCTAssertTrue(app.staticTexts["phase.offset"].firstMatch.waitForExistence(timeout: 5))
        let coming = app.staticTexts.matching(NSPredicate(format: "label == 'coming in'")).firstMatch
        expectation(for: NSPredicate(format: "exists == false"), evaluatedWith: coming)
        waitForExpectations(timeout: 20)                                   // it came in where the melody comes round
        onStage("Phase: ahead", "Mute Phase", "Solo Phase")
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ensemble.png"))
        onStage("End the solo")
        app.buttons["player.Canon"].firstMatch.tap()
        app.buttons["Remove Canon"].firstMatch.tap()
        XCTAssertFalse(app.buttons["player.Canon"].firstMatch.waitForExistence(timeout: 2))
        onStage("Record")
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
        tap("Perform")
        tap("Stop recording")
        tap("Export score")
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-export.png"))
    }

    /// Every page as it is drawn, for looking at (the house style: ink, rules not boxes): /tmp/numerus-page-*.png.
    func testPagesShots() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        func shot(_ name: String) {
            sleep(1)
            try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-page-\(name).png"))
        }
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        shot("line-controls")
        tap("Studies"); shot("line-studies")
        tap("Score"); shot("line-score")
        app.buttons["Controls"].firstMatch.tap()
        add("Ostinato"); shot("arrange-ostinato")
        add("Phase"); shot("arrange-phase")
        add("Harmonize"); shot("arrange-harmony")
        add("Coincidence"); shot("arrange-coincide")
        tap("Form"); shot("form")
        tap("Perform"); shot("perform")
        tap("Library"); shot("library")
        tap("Stop")
        // New piece: from the Library, after asking, to a bare Line.
        app.buttons["library.new"].firstMatch.tap()
        let fresh = app.buttons.matching(NSPredicate(format: "label == 'From a line'")).firstMatch
        XCTAssertTrue(fresh.waitForExistence(timeout: 5))
        fresh.tap()
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        XCTAssertFalse(app.buttons["line.whose.1"].exists)
        // from a line: the melody alone, nothing else joins
        to("Arrange")
        XCTAssertTrue(app.buttons["player.Melody"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertEqual(app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'player.'")).count, 1, "more than the melody in a piece from a line")
    }

    /// Relationships on Arrange: a player makes room for the melody, then much; turned round from the other side;
    /// gone with the player.
    func testRelations() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Ostinato")
        let room = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'relation.' AND identifier ENDSWITH '.0.0'")).firstMatch
        XCTAssertTrue(room.waitForExistence(timeout: 5), "no Listens to")
        let ost = room.identifier.split(separator: ".")[1]                 // the ostinato's id
        room.tap()
        let summary = app.descendants(matching: .any)["relations.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        XCTAssertTrue(summary.label.contains("Ostinato makes room for Melody"), summary.label)
        let much = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'relation.' AND identifier ENDSWITH '.0.much'")).firstMatch
        XCTAssertTrue(much.waitForExistence(timeout: 3))
        much.tap()
        XCTAssertTrue(app.descendants(matching: .any)["relations.summary"].firstMatch.label.contains("much"))
        sleep(4)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused the relation: \(app.staticTexts["compose.error"].firstMatch.label)")
        // from the melody's side: it swells with the ostinato, which turns the first round
        app.buttons["player.Melody"].firstMatch.tap()
        let swell = app.buttons["relation.0.\(ost).1"].firstMatch
        XCTAssertTrue(swell.waitForExistence(timeout: 5))
        swell.tap()
        XCTAssertTrue(app.descendants(matching: .any)["relations.summary"].firstMatch.label.contains("Melody swells with Ostinato"))
        XCTAssertFalse(app.descendants(matching: .any)["relations.summary"].firstMatch.label.contains("makes room"))
        sleep(3)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists)
        tap("Stop")
    }

    /// Direction on Perform: Activity moved by hand stays where it is when a player is added; a movement recorded
    /// over four bars then loops by itself; forgotten; back to as written.
    func testDirection() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        to("Perform")
        let activity = app.otherElements["direction.Activity"].firstMatch
        XCTAssertTrue(activity.waitForExistence(timeout: 5), "no Activity")
        let word = app.staticTexts["direction.Activity.word"].firstMatch
        XCTAssertTrue(word.label.hasPrefix("as written"), word.label)
        activity.coordinate(withNormalizedOffset: CGVector(dx: 0.1, dy: 0.5)).press(forDuration: 0.1)
        sleep(1)
        XCTAssertTrue(word.label.contains("restrained"), word.label)
        add("Ostinato")                                                  // the arrangement changes: the direction does not
        sleep(4)
        to("Perform")
        XCTAssertTrue(app.staticTexts["direction.Activity.word"].firstMatch.label.contains("restrained"),
                      app.staticTexts["direction.Activity.word"].firstMatch.label)
        app.buttons["direction.record.4"].firstMatch.tap()
        let status = app.staticTexts["direction.status"].firstMatch
        XCTAssertTrue(status.label.contains("Recording"), status.label)
        sleep(4)
        activity.coordinate(withNormalizedOffset: CGVector(dx: 0.2, dy: 0.5))
            .press(forDuration: 0.2, thenDragTo: activity.coordinate(withNormalizedOffset: CGVector(dx: 0.9, dy: 0.5)), withVelocity: 120, thenHoldForDuration: 0.2)
        let moving = NSPredicate(format: "label CONTAINS 'Moving by itself: Activity'")
        expectation(for: moving, evaluatedWith: status)
        waitForExpectations(timeout: 25)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists)
        app.buttons["direction.forget"].firstMatch.tap()
        sleep(1)
        XCTAssertFalse(status.label.contains("Moving"), status.label)
        app.buttons["direction.reset"].firstMatch.tap()
        sleep(1)
        XCTAssertTrue(app.staticTexts["direction.Activity.word"].firstMatch.label.hasPrefix("as written"))
        app.buttons["direction.recall"].firstMatch.tap()
        stillPlaying()
        tap("Stop")
    }

    /// Drifting or holding, at a glance: the mark by the transport on every page, and each player's on Perform,
    /// follow Go and Hold.
    func testMotion() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Ostinato")
        let summary = app.buttons["motion.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5), "no drifting/holding mark")
        XCTAssertEqual(summary.label, "Every process holding")
        tap("Perform")
        tap("Ostinato: go")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Ostinato drifting'"), evaluatedWith: summary)
        waitForExpectations(timeout: 5)
        let row = app.descendants(matching: .any)["stage.Ostinato"].firstMatch
        XCTAssertTrue(row.label.contains("drifting"), "the row does not say it drifts: \(row.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-motion.png"))
        tap("Ostinato: hold")
        expectation(for: NSPredicate(format: "label == 'Every process holding'"), evaluatedWith: summary)
        waitForExpectations(timeout: 5)
        XCTAssertTrue(row.label.contains("holding"))
        tap("Arrange")
        summary.tap()                                                      // to Perform, where it is directed
        XCTAssertTrue(button("Perform").isSelected)
        tap("Stop")
    }

    /// A Pulse's notes: which note one tone plays, which chord tone the harmony gives, and a cycle of its own notes;
    /// and a piece begun from a pulse opens on Arrange with its own notes to change.
    func testPulseNotes() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Pulse")
        XCTAssertTrue(app.staticTexts["pulse.summary"].firstMatch.waitForExistence(timeout: 5), "no Pulse settings")
        let tone = app.buttons["pulse.tone.4"].firstMatch
        XCTAssertTrue(tone.waitForExistence(timeout: 3), "no choice of note for one tone")
        XCTAssertTrue(app.buttons["pulse.tone.0"].firstMatch.isSelected, "one tone is not the tonic to begin with")
        tone.tap()
        XCTAssertTrue(tone.isSelected)
        app.buttons["pulse.plays.2"].firstMatch.tap()
        let third = app.buttons["pulse.chordtone.1"].firstMatch
        XCTAssertTrue(third.waitForExistence(timeout: 3), "no choice of chord tone")
        third.tap()
        XCTAssertTrue(third.isSelected)
        app.buttons["pulse.plays.3"].firstMatch.tap()
        let first = app.buttons["pulse.note.0"].firstMatch
        XCTAssertTrue(first.waitForExistence(timeout: 3), "no notes of its own")
        XCTAssertTrue(first.label.hasPrefix("1 "), first.label)
        app.buttons["pulse.add.2"].firstMatch.tap()
        app.buttons["pulse.add.4"].firstMatch.tap()
        XCTAssertTrue(app.buttons["pulse.note.2"].firstMatch.waitForExistence(timeout: 3), "a note added did not join the cycle")
        first.tap()                                                         // the first taken out: 3 and 5 are left
        XCTAssertTrue(app.buttons["pulse.note.2"].firstMatch.waitForNonExistence(timeout: 3))
        XCTAssertTrue(app.buttons["pulse.note.0"].firstMatch.label.hasPrefix("3 "), app.buttons["pulse.note.0"].firstMatch.label)
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, app.staticTexts["compose.error"].firstMatch.label)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-pulse-notes.png"))
        // from a pulse: Arrange, its own notes
        tap("Stop")
        tap("Library")
        app.buttons["library.new"].firstMatch.tap()
        tap("From a pulse")
        XCTAssertTrue(app.staticTexts["pulse.summary"].firstMatch.waitForExistence(timeout: 5), "a piece from a pulse did not open on its Pulse")
        XCTAssertTrue(app.buttons["pulse.plays.3"].firstMatch.isSelected, "a piece from a pulse does not play notes of its own")
        XCTAssertTrue(app.buttons["pulse.note.3"].firstMatch.exists, "not the four notes it begins with")
    }

    /// Drift: elements that return at their own periods. What each sounds and how often, on Arrange; on the orbits,
    /// a drag along an orbit moves where it sounds, Undo takes it back, Keep keeps it, Back lets it go.
    func testDrift() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Drift")
        let summary = app.staticTexts["drift.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5), "no Drift settings")
        XCTAssertTrue(summary.label.contains("every") && summary.label.contains("together again"), summary.label)
        app.buttons["drift.note.4"].firstMatch.tap()                        // the fifth with the tonic: an interval
        expectation(for: NSPredicate(format: "label CONTAINS '+'"), evaluatedWith: summary)
        waitForExpectations(timeout: 3)
        let period = app.buttons["drift.period.0"].firstMatch
        period.tap()
        XCTAssertTrue(period.isSelected)
        app.buttons["drift.period.5"].firstMatch.tap()
        app.buttons["drift.at.0"].firstMatch.tap()
        XCTAssertTrue(app.buttons["drift.at.0"].firstMatch.isSelected)
        tap("The orbits")
        let orbit = app.descendants(matching: .any)["drift.orbit.0"].firstMatch
        let centre = app.descendants(matching: .any)["drift.centre"].firstMatch
        let line = app.staticTexts["drift.line.0"].firstMatch
        XCTAssertTrue(orbit.waitForExistence(timeout: 5), "no orbits")
        XCTAssertTrue(line.label.contains("at 0.0 s"), line.label)
        // a drag along the first orbit, from its bottom a tenth of the way round
        func drag() {
            let o = app.coordinate(withNormalizedOffset: .zero)
            let c = CGPoint(x: centre.frame.midX, y: centre.frame.midY)
            let r = Double(c.y - orbit.frame.midY)
            func at(_ f: Double) -> XCUICoordinate {
                let a = f * 2 * .pi - .pi / 2
                return o.withOffset(CGVector(dx: Double(c.x) + r * cos(a), dy: Double(c.y) + r * sin(a)))
            }
            at(0.5).press(forDuration: 0.05, thenDragTo: at(0.6), withVelocity: .slow, thenHoldForDuration: 0.05)
        }
        drag()
        expectation(for: NSPredicate(format: "NOT (label CONTAINS 'at 0.0 s')"), evaluatedWith: line)
        waitForExpectations(timeout: 3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-drift-orbits.png"))
        app.buttons["drift.undo"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label CONTAINS 'at 0.0 s'"), evaluatedWith: line)
        waitForExpectations(timeout: 3)
        drag()
        expectation(for: NSPredicate(format: "NOT (label CONTAINS 'at 0.0 s')"), evaluatedWith: line)
        waitForExpectations(timeout: 3)
        app.buttons["drift.keep"].firstMatch.tap()
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["drift.at.0"].firstMatch.isSelected, "the place moved on the orbits was not kept")
        // Back lets go of what was tried
        app.buttons["drift.at.0"].firstMatch.tap()
        tap("The orbits")
        XCTAssertTrue(orbit.waitForExistence(timeout: 5))
        drag()
        expectation(for: NSPredicate(format: "NOT (label CONTAINS 'at 0.0 s')"), evaluatedWith: line)
        waitForExpectations(timeout: 3)
        app.buttons["drift.back"].firstMatch.tap()
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["drift.at.0"].firstMatch.isSelected, "Back kept the place tried")
        app.buttons["drift.add"].firstMatch.tap()
        XCTAssertTrue(app.buttons["drift.element.3"].firstMatch.waitForExistence(timeout: 3), "no fourth element")
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, app.staticTexts["compose.error"].firstMatch.label)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-drift.png"))
    }

    /// MIDI in: from Settings, what has come in, live; Done closes it.
    func testMidiIn() {
        let settings = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Settings'")).firstMatch
        XCTAssertTrue(settings.waitForExistence(timeout: 10))
        settings.tap()
        tap("MIDI in…")
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label ==[c] 'Follow MIDI clock in'")).firstMatch.waitForExistence(timeout: 5), "no MIDI in")
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label ==[c] 'Listening to'")).firstMatch.exists)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-midi-in.png"))
        tap("Done")
        XCTAssertFalse(app.staticTexts.matching(NSPredicate(format: "label ==[c] 'Listening to'")).firstMatch.waitForExistence(timeout: 2), "MIDI in did not close")
    }

    /// Meters of eighths: a new piece begun in 7/8 from chords (each chord two bars of seven eighths, a chord made a
    /// bar and then an eighth shorter), playing; on Perform the meter goes on to 9/8 and back to 6/8 and the music plays on.
    func testMeters() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Library", wait: 10)
        app.buttons["library.new"].firstMatch.tap()
        let seven = app.buttons["new.meter.7-8"].firstMatch
        XCTAssertTrue(seven.waitForExistence(timeout: 5), "no meter to choose for a new piece")
        seven.tap()
        tap("From chords")
        XCTAssertTrue(button("Line").waitForExistence(timeout: 10) && button("Line").isSelected, "the new piece did not open on Line")
        addTeardownBlock { [app] in                          // Line's surface is kept between launches: back to Controls
            guard let app else { return }
            if !app.buttons["Line"].firstMatch.isSelected { app.buttons["Line"].firstMatch.tap() }
            if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        }
        tap("Chords")
        let first = app.buttons["chords.chord.0"].firstMatch
        XCTAssertTrue(first.waitForExistence(timeout: 5), "no chords written")
        XCTAssertTrue(first.label.contains("2 bars"), "a chord of the starting progression: \(first.label)")
        first.tap()
        tap("Shorter")                                                         // a whole bar shorter, then an eighth
        expectation(for: NSPredicate(format: "label CONTAINS '1 bar'"), evaluatedWith: first)
        waitForExpectations(timeout: 3)
        tap("Shorter")
        expectation(for: NSPredicate(format: "label CONTAINS '6 eighths'"), evaluatedWith: first)
        waitForExpectations(timeout: 3)
        tap("Play")
        let where_ = app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'Bar ' AND label CONTAINS 'eighth'")).firstMatch
        XCTAssertTrue(where_.waitForExistence(timeout: 5), "the transport does not count eighths")
        tap("Perform")
        let meter = app.descendants(matching: .any)["drag.Meter"].firstMatch
        XCTAssertTrue(meter.waitForExistence(timeout: 5))
        XCTAssertTrue((meter.value as? String ?? "").hasPrefix("7 eighths"), "the meter on Perform: \(meter.value ?? "")")
        tap("More beats")
        expectation(for: NSPredicate(format: "value BEGINSWITH '9 eighths'"), evaluatedWith: meter)
        waitForExpectations(timeout: 3)
        tap("Fewer beats")
        tap("Fewer beats")
        expectation(for: NSPredicate(format: "value BEGINSWITH '6 eighths'"), evaluatedWith: meter)
        waitForExpectations(timeout: 3)
        sleep(4)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-meters.png"))
    }

    /// Drift with the line from Line: one element the whole line, one a part of it (bars); a new line on Line is
    /// taken up; with no line the elements are silent and the scene plays on; the orbits open.
    func testDriftLine() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Drift")
        let summary = app.staticTexts["drift.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5), "no Drift settings")
        app.buttons["drift.sounds.1"].firstMatch.tap()                      // element 1: the line
        expectation(for: NSPredicate(format: "label BEGINSWITH '1: the line every'"), evaluatedWith: summary)
        waitForExpectations(timeout: 3)
        XCTAssertTrue(app.staticTexts["drift.phraseLength"].firstMatch.exists, "a phrase element shows its own length")
        XCTAssertFalse(app.buttons["drift.length.0"].firstMatch.exists, "Sounds for is shown for a phrase")
        let notes = app.staticTexts["drift.phraseNotes"].firstMatch
        XCTAssertTrue(notes.waitForExistence(timeout: 3), "no notes of the line")
        let before = notes.label
        app.buttons["drift.period.0"].firstMatch.tap()                      // 8 beats: shorter than a line of bars
        XCTAssertTrue(app.staticTexts["drift.lengthened"].firstMatch.waitForExistence(timeout: 3), "the period was not lengthened")
        app.buttons["drift.element.1"].firstMatch.tap()                     // element 2: part of the line, bar 1
        app.buttons["drift.sounds.2"].firstMatch.tap()
        XCTAssertTrue(app.buttons["drift.from.0"].firstMatch.waitForExistence(timeout: 3), "no bars to choose")
        XCTAssertTrue(app.buttons["drift.from.0"].firstMatch.isSelected)
        expectation(for: NSPredicate(format: "label CONTAINS '2: bar 1 every'"), evaluatedWith: summary)
        waitForExpectations(timeout: 3)
        if app.buttons["drift.to.1"].firstMatch.exists {
            app.buttons["drift.to.1"].firstMatch.tap()
            expectation(for: NSPredicate(format: "label CONTAINS '2: bars 1–2 every'"), evaluatedWith: summary)
            waitForExpectations(timeout: 3)
        }
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, app.staticTexts["compose.error"].firstMatch.label)
        // a new line on Line: the Drift sounds it
        app.buttons["drift.element.0"].firstMatch.tap()
        var after = before
        for _ in 0..<4 where after == before {
            to("Line")
            let gen = app.buttons["lane0.Generate"].firstMatch
            XCTAssertTrue(gen.waitForExistence(timeout: 5))
            gen.tap()
            sleep(1)
            to("Arrange")
            XCTAssertTrue(notes.waitForExistence(timeout: 5), "the Drift's line is gone")
            after = notes.label
        }
        XCTAssertNotEqual(after, before, "the Drift did not take up the new line")
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, app.staticTexts["compose.error"].firstMatch.label)
        // the orbits: the phrase elements on them
        tap("The orbits")
        XCTAssertTrue(app.descendants(matching: .any)["drift.orbit.1"].firstMatch.waitForExistence(timeout: 5), "no orbits")
        XCTAssertTrue(app.staticTexts["drift.line.0"].firstMatch.label.contains("the line"), app.staticTexts["drift.line.0"].firstMatch.label)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-drift-line-orbits.png"))
        app.buttons["drift.keep"].firstMatch.tap()
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        // no line: a piece from a pulse; a Drift sounding the line is silent, and says so
        tap("Stop")
        tap("Library")
        app.buttons["library.new"].firstMatch.tap()
        tap("From a pulse")
        XCTAssertTrue(app.staticTexts["pulse.summary"].firstMatch.waitForExistence(timeout: 5))
        tap("Play")
        add("Drift")
        XCTAssertTrue(summary.waitForExistence(timeout: 5))
        app.buttons["drift.sounds.1"].firstMatch.tap()
        XCTAssertTrue(app.staticTexts["drift.silent"].firstMatch.waitForExistence(timeout: 3), "no word that it waits for a line")
        expectation(for: NSPredicate(format: "label CONTAINS 'silent'"), evaluatedWith: summary)
        waitForExpectations(timeout: 3)
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, app.staticTexts["compose.error"].firstMatch.label)
        tap("The orbits")
        XCTAssertTrue(app.descendants(matching: .any)["drift.orbit.0"].firstMatch.waitForExistence(timeout: 5), "no orbits with no line")
        app.buttons["drift.keep"].firstMatch.tap()
    }

    /// The Pulse surface: a tap on a ring moves it to the next division; a stroke round it draws its breath; Undo
    /// takes the stroke back; Keep keeps what was drawn; Back lets go of what was tried.
    func testPulseRings() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Pulse")
        XCTAssertTrue(app.staticTexts["pulse.summary"].firstMatch.waitForExistence(timeout: 5), "no Pulse settings")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-pulse-entry.png"))
        tap("The rings")
        let ring = app.descendants(matching: .any)["pulse.ring.0"].firstMatch
        let centre = app.descendants(matching: .any)["pulse.centre"].firstMatch
        let layer = app.staticTexts["pulse.layer.0"].firstMatch
        XCTAssertTrue(ring.waitForExistence(timeout: 5), "no rings")
        XCTAssertTrue(layer.label.contains("eighths"), layer.label)
        ring.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).tap()
        expectation(for: NSPredicate(format: "label CONTAINS 'triplet eighths'"), evaluatedWith: layer)
        waitForExpectations(timeout: 3)
        // a stroke from the top of the ring a sixth of the way round it, bowing out
        func stroke() {
            let o = app.coordinate(withNormalizedOffset: .zero)
            let c = CGPoint(x: centre.frame.midX, y: centre.frame.midY)
            let r = c.y - ring.frame.midY
            func at(_ f: Double, _ out: Double) -> XCUICoordinate {
                let a = f * 2 * .pi - .pi / 2, rr = Double(r) * (1 + out)
                return o.withOffset(CGVector(dx: Double(c.x) + rr * cos(a), dy: Double(c.y) + rr * sin(a)))
            }
            at(0.02, -0.06).press(forDuration: 0.05, thenDragTo: at(0.18, 0.06), withVelocity: .slow, thenHoldForDuration: 0.05)
        }
        stroke()
        expectation(for: NSPredicate(format: "label CONTAINS 'drawn'"), evaluatedWith: layer)
        waitForExpectations(timeout: 3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-pulse-rings.png"))
        app.buttons["pulse.undo"].firstMatch.tap()
        expectation(for: NSPredicate(format: "NOT (label CONTAINS 'drawn')"), evaluatedWith: layer)
        waitForExpectations(timeout: 3)
        stroke()
        expectation(for: NSPredicate(format: "label CONTAINS 'drawn'"), evaluatedWith: layer)
        waitForExpectations(timeout: 3)
        app.buttons["pulse.keep"].firstMatch.tap()
        XCTAssertTrue(button("Drawn").waitForExistence(timeout: 5), "the drawn breath was not kept")
        XCTAssertTrue(button("Triplet eighths").isSelected)
        // Back: what was tried is let go
        tap("The rings")
        XCTAssertTrue(ring.waitForExistence(timeout: 5))
        ring.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).tap()
        expectation(for: NSPredicate(format: "label CONTAINS 'sixteenths'"), evaluatedWith: layer)
        waitForExpectations(timeout: 3)
        app.buttons["pulse.back"].firstMatch.tap()
        XCTAssertTrue(button("Triplet eighths").waitForExistence(timeout: 5))
        XCTAssertTrue(button("Triplet eighths").isSelected, "Back kept the division tried")
        // the breath on a controller; a second layer interlocked with the first
        more("pulse")
        tap("Expression (CC 11)")
        XCTAssertTrue(button("Expression (CC 11)").isSelected)
        tap("Two and a rest")
        tap("Add a layer")
        XCTAssertTrue(button("Layer 2").waitForExistence(timeout: 3))
        tap("Interlock with layer 1")
        XCTAssertTrue(button("Interlock with layer 1").isSelected)
        XCTAssertTrue(button("1").isSelected, "not begun where it fills the rests")
        sleep(3)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused the drawn breath: \(app.staticTexts["compose.error"].firstMatch.label)")
    }

    /// A held Pulse belongs to the piece: an arrangement kept without it brings it along; switched to this
    /// arrangement only, it goes with the arrangement.
    func testPulseHeld() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        func keep(_ name: String) {
            to("Arrange")
            app.buttons["arrangement.keep"].firstMatch.tap()
            let field = app.textFields["ask.field"].firstMatch
            XCTAssertTrue(field.waitForExistence(timeout: 5))
            replaceText(field, with: name)
            app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
            XCTAssertTrue(app.descendants(matching: .any)["arrangement.\(name)"].firstMatch.waitForExistence(timeout: 5), "“\(name)” not kept")
        }
        func open(_ name: String) { app.descendants(matching: .any)["arrangement.\(name)"].firstMatch.tap(); sleep(1) }
        let pulse = app.buttons["player.Pulse"].firstMatch
        keep("Without")
        add("Pulse")
        XCTAssertTrue(app.staticTexts["pulse.summary"].firstMatch.waitForExistence(timeout: 5), "no Pulse settings")
        more("pulse")
        XCTAssertTrue(button("Held").isSelected, "a Pulse is not held through the piece at first")
        keep("With")
        open("Without")
        XCTAssertTrue(pulse.waitForExistence(timeout: 3), "the held Pulse did not come with “Without”")
        pulse.tap()
        more("pulse")
        tap("This arrangement only")
        XCTAssertTrue(button("This arrangement only").isSelected)
        open("Without")
        XCTAssertTrue(pulse.waitForNonExistence(timeout: 3), "a Pulse for this arrangement only stayed")
        open("With")
        XCTAssertTrue(pulse.waitForExistence(timeout: 3), "“With” lost its own Pulse")
    }

    /// Satie and Markov as players: added on Arrange, their manners and settings chosen while playing, and the
    /// scene taking them without an error; a new line on Line given to the Satie player.
    /// Pulse (docs/PULSE.md): a steady layer, a second in triplets against it, a breath; the scene takes it and the
    /// music plays on; up to four Pulse players.
    func testPulse() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Pulse")
        let summary = app.staticTexts["pulse.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 5), "no Pulse settings")
        XCTAssertTrue(button("Eighths").isSelected)
        XCTAssertTrue(button("Swell").isSelected)
        tap("Add a layer")
        XCTAssertTrue(button("Layer 2").waitForExistence(timeout: 3))
        tap("Triplet eighths")
        tap("The harmony")
        more("pulse")
        tap("A triad")
        tap("Two and a rest")
        expectation(for: NSPredicate(format: "label CONTAINS '2 against 3'"), evaluatedWith: summary)
        waitForExpectations(timeout: 3)
        tap("Rise, fall slowly")
        tap("16")
        tap("Length")
        XCTAssertTrue(button("Length").isSelected)
        sleep(4)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused the Pulse: \(app.staticTexts["compose.error"].firstMatch.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-pulse.png"))
        tap("Remove layer 2")
        XCTAssertFalse(button("Layer 2").waitForExistence(timeout: 2), "the layer is still there")
        // a second Pulse player (docs/STARTING_POINTS.md D4): three pulses and three breaths are two players
        add("Pulse")
        XCTAssertTrue(app.buttons["player.Pulse 2"].firstMatch.waitForExistence(timeout: 5), "no second Pulse")
        let voices = app.staticTexts["ensemble.voices"].firstMatch
        XCTAssertTrue(voices.waitForExistence(timeout: 3))
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused two Pulses: \(app.staticTexts["compose.error"].firstMatch.label)")
        add("Pulse")
        add("Pulse")
        XCTAssertTrue(app.buttons["player.Pulse 4"].firstMatch.waitForExistence(timeout: 5), "no fourth Pulse")
        let plus = app.buttons["Add a player"].firstMatch
        plus.tap()
        XCTAssertTrue(app.buttons["add.Satie"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["add.Pulse"].firstMatch.exists, "a fifth Pulse is offered")
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()
        stillPlaying()
    }

    /// A piece begun from chords (docs/STARTING_POINTS.md): the progression on Line's Chords surface, voiced by a
    /// Chords player; a chord's inversion and bass chosen, a chord added and undone; on Arrange, the Chords player's
    /// settings, and a T-voice waiting for a line until one is derived from the chords.
    func testChordsPiece() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Library", wait: 10)
        app.buttons["library.new"].firstMatch.tap()
        tap("From chords")
        XCTAssertTrue(button("Line").waitForExistence(timeout: 10) && button("Line").isSelected, "the new piece did not open on Line")
        addTeardownBlock { [app] in                          // Line's surface is kept between launches: back to Controls
            guard let app else { return }
            if !app.buttons["Line"].firstMatch.isSelected { app.buttons["Line"].firstMatch.tap() }
            if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        }
        tap("Chords")
        let first = app.buttons["chords.chord.0"].firstMatch
        XCTAssertTrue(first.waitForExistence(timeout: 5), "no chords written")
        XCTAssertTrue(app.buttons["chords.chord.3"].firstMatch.exists, "the starting progression is not four chords")
        XCTAssertTrue(app.staticTexts["chords.heard"].firstMatch.exists, "the chords are not said to be voiced")
        tap("Play")
        app.buttons["chords.chord.1"].firstMatch.tap()
        app.buttons["chords.inversion.1"].firstMatch.tap()
        let second = app.buttons["chords.chord.1"].firstMatch
        expectation(for: NSPredicate(format: "label CONTAINS 'first inv'"), evaluatedWith: second)
        waitForExpectations(timeout: 3)
        app.buttons["chords.bass.0"].firstMatch.tap()
        app.buttons["chords.add"].firstMatch.tap()
        XCTAssertTrue(app.buttons["chords.chord.4"].firstMatch.waitForExistence(timeout: 3), "no chord added")
        app.buttons["chords.undo"].firstMatch.tap()
        XCTAssertTrue(app.buttons["chords.chord.4"].firstMatch.waitForNonExistence(timeout: 3), "Undo did not take the chord away")
        sleep(3)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused the chords: \(app.staticTexts["compose.error"].firstMatch.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-chords.png"))
        to("Arrange")
        XCTAssertTrue(app.descendants(matching: .any)["arrange.needs"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["player.Chords"].firstMatch.exists, "no Chords player")
        if !app.buttons["player.Chords"].firstMatch.isSelected { app.buttons["player.Chords"].firstMatch.tap() }
        let about = app.staticTexts["chords.about"].firstMatch
        XCTAssertTrue(about.waitForExistence(timeout: 5) && about.label.contains("4 chords"), "the Chords player does not say what it voices")
        tap("Another voicing")
        add("T-voice")
        XCTAssertTrue(app.descendants(matching: .any)["itsLine"].firstMatch.waitForExistence(timeout: 5), "the T-voice does not ask for a line")
        app.buttons["itsLine.derive"].firstMatch.tap()
        XCTAssertTrue(app.descendants(matching: .any)["itsLine"].firstMatch.waitForNonExistence(timeout: 5), "no line derived from the chords")
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused: \(app.staticTexts["compose.error"].firstMatch.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-chords-arrange.png"))
    }

    /// Harmony by section (docs/SECTION_HARMONY.md): the piece's chords, edited as the piece's (said so); own chords
    /// for an arrangement, at once; kept with it and back with it; the piece's chords untouched and back in one tap.
    func testSectionChords() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Library", wait: 10)
        app.buttons["library.new"].firstMatch.tap()
        tap("From chords")
        XCTAssertTrue(button("Line").waitForExistence(timeout: 10))
        addTeardownBlock { [app] in
            guard let app else { return }
            if !app.buttons["Line"].firstMatch.isSelected { app.buttons["Line"].firstMatch.tap() }
            if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        }
        func keep(_ name: String) {
            to("Arrange")
            app.buttons["arrangement.keep"].firstMatch.tap()
            let field = app.textFields["ask.field"].firstMatch
            XCTAssertTrue(field.waitForExistence(timeout: 5))
            replaceText(field, with: name)
            app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
            XCTAssertTrue(app.descendants(matching: .any)["arrangement.\(name)"].firstMatch.waitForExistence(timeout: 5))
        }
        func chords() { to("Line"); tap("Chords") }
        let note = app.staticTexts["chords.owner.note"].firstMatch
        keep("A")
        chords()
        XCTAssertTrue(note.waitForExistence(timeout: 5))
        XCTAssertTrue(note.label.contains("editing the piece’s chords") && note.label.contains("“A”"), "an edit of the piece's chords is not said to reach A: \(note.label)")
        tap("Play")
        app.buttons["chords.owner.own"].firstMatch.tap()                 // own chords, at once: a copy, nothing heard changes
        expectation(for: NSPredicate(format: "label CONTAINS 'Own chords for “A”'"), evaluatedWith: note)
        waitForExpectations(timeout: 3)
        XCTAssertTrue(app.buttons["chords.chord.3"].firstMatch.exists, "own chords did not start as the piece's")
        app.buttons["chords.chord.3"].firstMatch.tap()
        app.buttons["chords.remove"].firstMatch.tap()
        XCTAssertTrue(app.buttons["chords.chord.3"].firstMatch.waitForNonExistence(timeout: 3))
        keep("B")
        chords()
        app.buttons["chords.owner.piece"].firstMatch.tap()               // the piece's again: untouched, four chords
        XCTAssertTrue(app.buttons["chords.chord.3"].firstMatch.waitForExistence(timeout: 3), "the piece's chords were changed by B's")
        app.buttons["chords.owner.none"].firstMatch.tap()
        XCTAssertTrue(app.buttons["chords.chord.0"].firstMatch.waitForNonExistence(timeout: 3))
        expectation(for: NSPredicate(format: "label CONTAINS 'No written chords'"), evaluatedWith: note)
        waitForExpectations(timeout: 3)
        keep("C")
        tap("Form")
        for n in ["A", "B", "C"] { app.buttons["form.add.\(n)"].firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["form.chords.0"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertEqual(app.staticTexts["form.chords.0"].firstMatch.label, "the piece’s chords")
        XCTAssertEqual(app.staticTexts["form.chords.1"].firstMatch.label, "its own chords (3)")
        XCTAssertEqual(app.staticTexts["form.chords.2"].firstMatch.label, "no chords")
        to("Arrange")
        app.descendants(matching: .any)["arrangement.B"].firstMatch.tap()   // B brought back: its own three
        chords()
        XCTAssertTrue(app.buttons["chords.chord.2"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["chords.chord.3"].firstMatch.exists, "B came back without its own chords")
        XCTAssertTrue(app.buttons["chords.owner.own"].firstMatch.isSelected)
        sleep(2)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused: \(app.staticTexts["compose.error"].firstMatch.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-section-chords.png"))
        // the full score: only while stopped; written, offered to share, and B as it was afterwards
        tap("Form")
        let score = app.buttons["form.score"].firstMatch, scoreNote = app.staticTexts["form.score.note"].firstMatch
        XCTAssertTrue(score.waitForExistence(timeout: 5))
        XCTAssertFalse(score.isEnabled, "the full score can be asked for while playing")
        tap("Stop")
        expectation(for: NSPredicate(format: "isEnabled == true"), evaluatedWith: score)
        waitForExpectations(timeout: 3)
        score.tap()
        let share = app.otherElements["ActivityListView"].firstMatch
        XCTAssertTrue(share.waitForExistence(timeout: 10), "no share sheet for the full score: \(scoreNote.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-full-score.png"))
        if app.buttons["Close"].firstMatch.exists { app.buttons["Close"].firstMatch.tap() }
        else { app.coordinate(withNormalizedOffset: CGVector(dx: 0.05, dy: 0.05)).tap() }
        XCTAssertTrue(share.waitForNonExistence(timeout: 5))
        chords()
        XCTAssertTrue(app.buttons["chords.chord.2"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["chords.chord.3"].firstMatch.exists, "after the full score, B is not as it was")
        XCTAssertTrue(app.buttons["chords.owner.own"].firstMatch.isSelected)
        // the score on Form: every section, drawn; a bar tapped plays from its section; B still as it was
        tap("Form")
        app.buttons["form.view.score"].firstMatch.tap()
        let system = app.descendants(matching: .any)["score.system.0"].firstMatch
        XCTAssertTrue(system.waitForExistence(timeout: 10), "no score on Form: \(app.staticTexts["form.score.state"].firstMatch.label)")
        XCTAssertTrue(system.label.hasPrefix("Bars 1 to"), system.label)
        sleep(1)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-form-score.png"))
        system.tap()
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused: \(app.staticTexts["compose.error"].firstMatch.label)")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-form-score-playing.png"))
        tap("Stop")
        app.buttons["form.view.sections"].firstMatch.tap()
        XCTAssertTrue(app.staticTexts["form.chords.1"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertEqual(app.staticTexts["form.chords.1"].firstMatch.label, "its own chords (3)")
    }

    func testSatieMarkov() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Satie")
        XCTAssertTrue(app.staticTexts["satie.about"].firstMatch.waitForExistence(timeout: 5), "no Satie settings")
        XCTAssertTrue(button("Gymnopédie").isSelected)
        XCTAssertTrue(button("Sometimes").isSelected)                      // as the manner has it
        tap("Gnossienne")
        XCTAssertTrue(button("Gnossienne").isSelected)
        XCTAssertTrue(button("Often").isSelected)
        tap("Ogive")
        XCTAssertTrue(button("Never").isSelected)
        tap("Sometimes")
        XCTAssertTrue(button("Sometimes").isSelected)
        sleep(4)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused Satie: \(app.staticTexts["compose.error"].firstMatch.label)")
        add("Markov")
        XCTAssertTrue(button("Its source").waitForExistence(timeout: 5), "no Markov settings")
        XCTAssertTrue(button("Its source").isSelected)
        XCTAssertTrue(button("Two notes").isSelected)
        tap("One note")
        tap("Loops")
        XCTAssertTrue(button("Loops").isSelected)
        tap("The keyboard")
        XCTAssertTrue(button("The keyboard").isSelected)
        tap("Its source")
        sleep(4)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists, "the scene refused Markov: \(app.staticTexts["compose.error"].firstMatch.label)")
        // what it heard stays when how it plays changes (material, technique, direction kept apart)
        func heard() -> Int {
            let words = app.staticTexts["markov.heard"].firstMatch.label.split(separator: " ")
            return words.count > 2 ? Int(words[2]) ?? 0 : 0
        }
        sleep(8)
        let before = heard()
        XCTAssertGreaterThan(before, 0, "Markov heard nothing: \(app.staticTexts["markov.heard"].firstMatch.label)")
        tap("Often")
        sleep(5)
        XCTAssertGreaterThanOrEqual(heard(), before, "changing how it strays forgot what it heard")
        to("Line")
        let gen = app.buttons["lane0.Generate"].firstMatch
        XCTAssertTrue(gen.waitForExistence(timeout: 5))
        gen.tap()                                                          // the Satie player takes the new line
        sleep(4)
        stillPlaying()
        XCTAssertFalse(app.staticTexts["compose.error"].firstMatch.exists)
        tap("Perform")
        XCTAssertTrue(app.staticTexts["Satie"].firstMatch.waitForExistence(timeout: 5) || button("Satie: mute").exists)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-satie.png"))
        tap("Stop")
    }

    /// The ostinato: its cycles set by hand, a delay counted into its rhythm, its development directed.
    func testOstinato() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        add("Ostinato")
        let status = app.staticTexts["ostinato.status"].firstMatch
        XCTAssertTrue(status.waitForExistence(timeout: 10), "the ostinato never came in")
        expectation(for: NSPredicate(format: "label CONTAINS 'next bar'"), evaluatedWith: status)
        waitForExpectations(timeout: 10)
        let period = app.staticTexts["ostinato.period"].firstMatch
        XCTAssertTrue(period.label.contains("15 bars"), "3 notes against accents every 5, 7 notes in 16: \(period.label)")
        tap("Seventh")
        tap("More notes")
        XCTAssertEqual(app.staticTexts["ostinato.notes"].firstMatch.label, "8")
        tap("Much")
        more("ostinato")
        tap("Up every 3rd")
        tap("Every 2nd")
        tap("⅛.")
        tap("MIDI")
        tap("Held below")
        stillPlaying()
        tap("Fewer stage repeats")
        tap("Fewer stage repeats")
        tap("Fewer stage repeats")                                          // one cycle a stage
        onStage("Ostinato: go")
        // At one cycle a stage it can be past Stage 1 by the time the tap returns: any stage counts.
        expectation(for: NSPredicate(format: "label MATCHES 'Stage [1-9].*'"), evaluatedWith: status)
        waitForExpectations(timeout: 20)                                   // it moved on by itself
        onStage("Ostinato: hold", "Ostinato: ahead", "Ostinato: return")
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
        tap("Line", wait: 10)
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
        more("ostinato")
        tap("Clash")
        tap("Step aside")
        tap("Spread evenly")
        XCTAssertFalse(app.buttons["Spread evenly"].firstMatch.exists)
        add("Harmonize")
        app.buttons["player.Ostinato"].firstMatch.tap()
        more("ostinato")
        let follow = app.buttons["Follow them"].firstMatch
        XCTAssertTrue(follow.waitForExistence(timeout: 5))
        tap("Stay in the key")
        tap("Follow them")
        sleep(4)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-ostinato-drawn.png"))
    }


    /// The Score surface: a contour drawn on the score itself, a note moved by buttons, the phase ring turned,
    /// a process stage touched, the precise settings one tap away.
    func testScoreSurface() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble", "-tapRest", "2"]                // the simulator taps about once a second
        app.launch()
        tap("Line", wait: 10)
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
        // no modes: one field for every gesture
        XCTAssertFalse(app.buttons["score.mode.Draw"].firstMatch.exists, "the modes are still there")
        XCTAssertTrue(app.staticTexts["score.hint"].firstMatch.exists)
        // a part chosen by dragging along the bar numbers, then the whole phrase again
        field.coordinate(withNormalizedOffset: CGVector(dx: 0.1, dy: 0.97)).press(forDuration: 0.05, thenDragTo: field.coordinate(withNormalizedOffset: CGVector(dx: 0.45, dy: 0.97)))
        let whole = app.buttons["Whole phrase"].firstMatch
        XCTAssertTrue(whole.waitForExistence(timeout: 3), "no part chosen along the strip")
        whole.tap()
        // three taps in a space, in time: a rhythm, tried
        for x in [0.2, 0.3, 0.4] { field.coordinate(withNormalizedOffset: CGVector(dx: x, dy: 0.07)).tap() }   // above the notes
        XCTAssertTrue(trying.waitForExistence(timeout: 5), "three taps did not make a rhythm")
        XCTAssertTrue(trying.label.contains("rhythm"), trying.label)
        app.buttons["score.Back"].firstMatch.tap()
        XCTAssertFalse(trying.waitForExistence(timeout: 1))
        // a note moved without dragging: at once, undoable
        app.buttons["score.Next note"].firstMatch.tap()
        app.buttons["score.Higher"].firstMatch.tap()
        let status = app.staticTexts["score.status"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'a note a step higher'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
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
        to("Line")
        app.buttons["Controls"].firstMatch.tap()
        XCTAssertTrue(app.buttons["lane0.Generate"].firstMatch.waitForExistence(timeout: 5))
    }

    /// The Score surface in the Studio palette (a look, for evaluation).
    func testScoreStudio() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble", "-appearance", "dark"]
        app.launch()
        tap("Line", wait: 10)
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
        tap("Line", wait: 10)
        if app.buttons["Controls"].firstMatch.waitForExistence(timeout: 5) { app.buttons["Controls"].firstMatch.tap() }
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        for name in ["Phase", "Process", "Counter-line", "Harmonize"] {
            for _ in 0..<3 where !app.buttons["Add a player"].firstMatch.isHittable { app.swipeUp() }
            add(name)
            if name == "Phase" {                                         // set the copy drifting
                XCTAssertTrue(app.staticTexts["phase.offset"].firstMatch.waitForExistence(timeout: 5))
                onStage("Phase: go", "Phase: ahead")
            }
        }
        for _ in 0..<6 { app.swipeDown() }
        to("Line")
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

    /// Arrange with Pulse, Ostinato and Canon open, light and dark, each at the top of its settings and a screen
    /// lower: written to /tmp/numerus-arrange/<tag>-…png, the tag read from /tmp/numerus-arrange/tag.txt.
    func testArrangeShots() {
        let dir = "/tmp/numerus-arrange"
        try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        let tag = ((try? String(contentsOfFile: dir + "/tag.txt", encoding: .utf8)) ?? "after").trimmingCharacters(in: .whitespacesAndNewlines)
        for (dark, side) in [(false, false), (true, false), (false, true)] {
            if side && tag == "before" { continue }
            app.terminate()
            app.launchArguments = ["-freshEnsemble"] + (dark ? ["-appearance", "dark"] : []) + (side ? ["-arrangeSide", "YES"] : [])
            app.launch()
            tap("Line", wait: 10)
            XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
            for name in ["Pulse", "Ostinato", "Canon"] {
                add(name)
                sleep(1)
                let player = app.buttons["player.\(name)"].firstMatch
                if player.exists { player.tap() }
                let label = app.staticTexts.matching(NSPredicate(format: "label == %@", name)).element(boundBy: 1)
                if label.exists { label.swipeUp(velocity: .slow) }       // the open player's settings at the top
                sleep(1)
                let base = "\(dir)/\(tag)-\(name.lowercased())-\(side ? "side" : dark ? "dark" : "light")"
                try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: base + ".png"))
                app.swipeUp(velocity: .slow)
                sleep(1)
                try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: base + "-lower.png"))
                app.swipeDown(velocity: .fast); app.swipeDown(velocity: .fast)
            }
        }
    }

    /// The ink shell (docs/UNIFIED.md): navigation in words, the player index, the focused phase space and its
    /// dismissal, targets of 44 points; screenshots of the page, light and inverted, and of the phase space.
    func testInkShell() {
        for dark in [false, true] {
            app.terminate()
            app.launchArguments = ["-freshEnsemble"] + (dark ? ["-appearance", "dark"] : [])
            app.launch()
            tap("Line", wait: 10)
            let score = app.buttons["Score"].firstMatch
            XCTAssertTrue(score.waitForExistence(timeout: 10))
            app.buttons["Controls"].firstMatch.tap()
            XCTAssertTrue(app.buttons["Controls"].firstMatch.isSelected, "surface tabs: Controls not shown as chosen")
            score.tap()
            XCTAssertTrue(score.isSelected)
            XCTAssertFalse(app.buttons["Controls"].firstMatch.isSelected)
            XCTAssertFalse(app.buttons["Touch"].firstMatch.exists, "the Touch surface is gone")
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
            onStage("Phase: ahead")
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
            to("Line")
            for _ in 0..<6 { app.swipeDown() }
            app.buttons["Controls"].firstMatch.tap()                    // leave the surface as the other tests expect it
        }
    }

    func testKeyMotion() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        tap("Play")
        tap("Perform")                                                 // the key is directed on the stage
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
        tap("Arrange")
        XCTAssertTrue(app.buttons["Add a player"].firstMatch.waitForExistence(timeout: 5))
        add("Harmonize")                                                   // read veiled: no thirds
        sleep(4)
        stillPlaying()
    }

    func testVocabulary() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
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
        to("Line")
        tap("Standard")
        lane0("Generate")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'New' AND NOT (label CONTAINS 'leaning')"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
    }

    /// Arrange: every player, the melody and chords included, muted or soloed from the ensemble without opening it.
    func testMuteSolo() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        add("Chords")
        let melody = app.buttons["player.Melody"].firstMatch, chords = app.buttons["player.Chords"].firstMatch
        XCTAssertTrue(chords.waitForExistence(timeout: 5))
        func value(_ e: XCUIElement) -> String { e.value as? String ?? "" }
        let muteMelody = app.buttons["mute.Melody"].firstMatch, soloChords = app.buttons["solo.Chords"].firstMatch
        XCTAssertTrue(muteMelody.exists && soloChords.exists && app.buttons["mute.Chords"].firstMatch.exists && app.buttons["solo.Melody"].firstMatch.exists)
        muteMelody.tap()
        XCTAssertTrue(muteMelody.isSelected)
        XCTAssertEqual(value(melody), "muted")
        muteMelody.tap()
        XCTAssertNotEqual(value(melody), "muted")
        soloChords.tap()
        XCTAssertTrue(soloChords.isSelected)
        XCTAssertEqual(value(melody), "muted", "a solo silences the others")
        XCTAssertNotEqual(value(chords), "muted")
        soloChords.tap()
        XCTAssertNotEqual(value(melody), "muted")
        app.buttons["mute.Chords"].firstMatch.tap()
        XCTAssertEqual(value(chords), "muted")
    }

    /// Drawings in place of words: the techniques drawn in Add player and over a player's panel; the canon's interval
    /// in the key's own steps, by name; every scale in the key panel, Messiaen's modes among them, each drawn.
    func testVisuals() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        let dir = "/tmp/numerus-visual"
        try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        func shot(_ n: String) { try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "\(dir)/\(n).png")) }
        to("Arrange")
        let plus = app.buttons["Add a player"].firstMatch
        XCTAssertTrue(plus.waitForExistence(timeout: 10))
        plus.tap()
        XCTAssertTrue(app.buttons["add.Canon"].firstMatch.waitForExistence(timeout: 5))
        shot("add")
        app.buttons["add.Canon"].firstMatch.tap()
        XCTAssertTrue(app.buttons["player.Canon"].firstMatch.waitForExistence(timeout: 5))
        if !app.descendants(matching: .any)["canon.interval"].firstMatch.waitForExistence(timeout: 2) { app.buttons["player.Canon"].firstMatch.tap() }
        let interval = app.descendants(matching: .any)["canon.interval"].firstMatch
        let direction = app.staticTexts["canon.direction"].firstMatch
        XCTAssertTrue(interval.waitForExistence(timeout: 5))
        XCTAssertEqual(interval.label, "octave")
        XCTAssertEqual(direction.label, "below")
        for _ in 0..<3 { tap("Interval up") }                                  // an octave below, three steps up: a 5th below
        XCTAssertEqual(interval.label, "5th")
        XCTAssertEqual(direction.label, "below")
        for _ in 0..<6 { tap("Interval up") }                                  // through unison to a 3rd above
        XCTAssertEqual(interval.label, "3rd")
        XCTAssertEqual(direction.label, "above")
        let room = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'relation.' AND identifier ENDSWITH '.0.0'")).firstMatch
        XCTAssertTrue(room.waitForExistence(timeout: 3), "no Listens to")
        room.tap()
        let map = app.descendants(matching: .any)["relations.summary"].firstMatch
        XCTAssertTrue(map.waitForExistence(timeout: 3), "the ensemble's ties are not drawn")
        XCTAssertTrue(map.label.contains("Canon follows Melody") && map.label.contains("Canon makes room for Melody"), map.label)
        shot("canon")
        tap("Play")
        to("Perform")
        let key = app.buttons["key"].firstMatch
        XCTAssertTrue(key.waitForExistence(timeout: 5))
        key.tap()
        let fifths = app.descendants(matching: .any)["key.fifths"].firstMatch
        XCTAssertTrue(fifths.waitForExistence(timeout: 5), "no circle of fifths")
        XCTAssertTrue(fifths.label.contains("at home, A"), fifths.label)
        app.buttons["Up a fifth"].firstMatch.tap()                              // E, at the next bar line: a step round the circle
        var circle = ""
        for _ in 0..<50 where !circle.contains("now E") { circle = fifths.label; usleep(200_000) }
        XCTAssertTrue(circle.contains("home A") && circle.contains("now E"), circle)
        shot("key")
        let more = app.buttons["key.more"].firstMatch
        XCTAssertTrue(more.waitForExistence(timeout: 5), "no More scales")
        more.tap()
        let m3 = app.buttons["scale.messiaen-3"].firstMatch
        let list = app.descendants(matching: .any)["scales"].firstMatch
        XCTAssertTrue(list.waitForExistence(timeout: 5), "no list of scales")
        shot("scales-top")
        XCTAssertTrue(m3.exists, "Messiaen's mode 3 is not offered")
        for _ in 0..<8 where !m3.isHittable { list.swipeUp() }
        shot("scales")
        m3.tap()
        XCTAssertTrue(m3.waitForNonExistence(timeout: 3), "choosing a scale did not close the list")
        XCTAssertTrue(app.buttons["key.mode.other"].firstMatch.waitForExistence(timeout: 3), "the chosen scale is not shown as chosen")
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.03, dy: 0.97)).tap()
        var seen = ""
        for _ in 0..<40 where !seen.contains("E Messiaen mode 3") { seen = key.label; usleep(300_000) }
        XCTAssertTrue(seen.contains("E Messiaen mode 3"), "the key: \(seen)")
        sleep(3)
        stillPlaying()
    }

    /// A player's gate: set on Arrange by tapping along its bar, past the whole value to overlap, back to as written;
    /// ridden on Perform, where the rolls show the notes shorten and lengthen.
    func testGate() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        let dir = "/tmp/numerus-visual"
        try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        func shot(_ n: String) { try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "\(dir)/\(n).png")) }
        to("Arrange")
        app.buttons["player.Melody"].firstMatch.tap()
        let gate = app.descendants(matching: .any)["gate.Melody"].firstMatch
        XCTAssertTrue(gate.waitForExistence(timeout: 10), "no gate on the player")
        XCTAssertEqual(gate.value as? String, "as written")
        func at(_ percent: Double) { gate.coordinate(withNormalizedOffset: CGVector(dx: percent / 150, dy: 0.5)).tap() }
        at(50)
        XCTAssertTrue(["49%", "50%", "51%"].contains(gate.value as? String ?? ""), "\(gate.value ?? "")")
        tap("Play")
        at(130)
        let v = Int((gate.value as? String ?? "").dropLast()) ?? 0
        XCTAssertTrue((127...133).contains(v), "past the whole value: \(v)")
        shot("gate-arrange")
        app.buttons["gate.written.Melody"].firstMatch.tap()
        XCTAssertEqual(gate.value as? String, "as written")
        to("Perform")
        let ride = app.descendants(matching: .any)["gate.Melody"].firstMatch
        XCTAssertTrue(ride.waitForExistence(timeout: 5), "no gate on Perform")
        ride.coordinate(withNormalizedOffset: CGVector(dx: 20.0 / 150, dy: 0.5)).tap()
        sleep(6)
        shot("gate-short")
        ride.coordinate(withNormalizedOffset: CGVector(dx: 100.0 / 150, dy: 0.5)).tap()
        XCTAssertEqual(ride.value as? String, "100%")
        sleep(6)
        shot("gate-full")
        stillPlaying()
        to("Arrange")
        XCTAssertEqual(app.descendants(matching: .any)["gate.Melody"].firstMatch.value as? String, "100%", "the gate set on Perform is the player's")
    }

    /// The manual is in the app: opened from the Library and from Settings, its pages shown, Done closes it.
    func testManual() {
        tap("Library", wait: 10)
        let open = app.buttons["manual.open"].firstMatch
        XCTAssertTrue(open.waitForExistence(timeout: 5), "no Manual on the Library")
        open.tap()
        let pages = app.descendants(matching: .any)["manual.pages"].firstMatch
        XCTAssertTrue(pages.waitForExistence(timeout: 5), "the manual's pages are not shown")
        XCTAssertTrue(app.buttons["manual.share"].firstMatch.exists, "no Share")
        tap("Done")
        XCTAssertFalse(pages.waitForExistence(timeout: 2), "Done did not close the manual")
        to("Line")                                                         // away from the Library's own Manual row
        let settings = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Settings'")).firstMatch
        XCTAssertTrue(settings.waitForExistence(timeout: 5))
        settings.tap()
        tap("Manual")
        let shown = pages.waitForExistence(timeout: 5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-manual.png"))
        XCTAssertTrue(shown, "Settings → Manual did not open it")
        tap("Done")
    }

    func testEnsembleKept() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        add("Ostinato")
        tap("Seventh")
        XCTAssertTrue(app.buttons["player.Ostinato"].firstMatch.waitForExistence(timeout: 5))
        sleep(3)                                                           // written a moment after the change
        app.terminate()
        app.launchArguments = []
        app.launch()
        tap("Arrange", wait: 10)
        let tile = app.buttons["player.Ostinato"].firstMatch
        XCTAssertTrue(tile.waitForExistence(timeout: 10), "the ensemble was not kept")
        let seventh = app.buttons["Seventh"].firstMatch
        if !seventh.waitForExistence(timeout: 3) { tile.tap() }           // its panel may already be open
        XCTAssertTrue(seventh.waitForExistence(timeout: 5))
        XCTAssertTrue(seventh.isSelected, "the ostinato's notes were not kept")
        tap("Play")
        stillPlaying()
    }

    /// The stages in order, each saying what it is for, what it needs and hands on; Form waiting; the Library.
    func testStages() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        let purpose = app.staticTexts["stage.purpose"].firstMatch
        XCTAssertTrue(purpose.waitForExistence(timeout: 10))
        XCTAssertTrue(purpose.label.hasPrefix("Make the line"), purpose.label)
        XCTAssertFalse(app.buttons["Add a player"].firstMatch.exists, "players are set on Arrange, not Line")
        XCTAssertFalse(app.buttons["lane0.process.Grow cells"].firstMatch.exists, "the melody's process is set on Arrange")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-line.png"))
        tap("Next: Arrange")
        XCTAssertTrue(button("Arrange").isSelected)
        XCTAssertFalse(app.staticTexts["stage.needs"].firstMatch.exists, "the needs line is gone")
        XCTAssertTrue(app.buttons["Add a player"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["lane0.Generate"].firstMatch.exists, "the line is made on Line, not Arrange")
        app.buttons["player.Melody"].firstMatch.tap()
        XCTAssertFalse(app.buttons["Remove Melody"].firstMatch.waitForExistence(timeout: 1), "the melody cannot be removed")
        XCTAssertTrue(app.buttons["lane0.process.Grow cells"].firstMatch.waitForExistence(timeout: 5), "no process for the melody")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-arrange.png"))
        tap("Next: Form")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Put arrangements in order'"), evaluatedWith: purpose)
        waitForExpectations(timeout: 5)
        tap("Next: Perform")
        XCTAssertTrue(app.staticTexts["stage.piece"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(purpose.label.hasPrefix("Play the piece"), purpose.label)
        XCTAssertFalse(app.buttons["stage.next"].firstMatch.exists, "Perform is the last stage")
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-perform.png"))
        tap("Library")
        XCTAssertTrue(app.staticTexts["Your pieces"].firstMatch.waitForExistence(timeout: 5))
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-library.png"))
    }

    /// Form: two arrangements saved, made sections (the first two bars long, over a bar into the second), played
    /// on Perform from the first; the second comes by itself; a section asked for by a tap lands at the bar line.
    /// A passage kept while playing, opened again from the Library: Play goes on from its bar, not from the start.
    func testPassage() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        to("Perform")
        tap("Play")
        let position = app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'Bar '")).firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Bar 4,'"), evaluatedWith: position)
        waitForExpectations(timeout: 20)
        app.buttons["passage.keep"].firstMatch.tap()
        let status = app.staticTexts["passage.status"].firstMatch
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Kept:'"), evaluatedWith: status)
        waitForExpectations(timeout: 15)
        let kept = Int(status.label.components(separatedBy: "bar ").last?.components(separatedBy: ".").first ?? "") ?? 0
        XCTAssertGreaterThanOrEqual(kept, 4, status.label)
        tap("Stop")
        tap("Library")
        let row = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'passage.Untitled piece, bar \(kept)'")).firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: 5), "the passage is not in the Library")
        row.tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Opened:'"), evaluatedWith: status)
        waitForExpectations(timeout: 10)
        tap("Play")
        stillPlaying()
        sleep(1)
        let bar = Int(position.label.dropFirst(4).components(separatedBy: ",").first ?? "") ?? 0
        XCTAssertGreaterThanOrEqual(bar, kept, "it played from bar \(bar), not from the passage's bar \(kept)")
        tap("Stop")
    }

    /// How the line holds up: the ensemble played through offline, 64 bars, and what it says.
    func testWear() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        let go = app.buttons["line.wear"].firstMatch
        XCTAssertTrue(go.waitForExistence(timeout: 5))
        go.tap()
        let summary = app.staticTexts["line.wear.summary"].firstMatch
        XCTAssertTrue(summary.waitForExistence(timeout: 20), "no result")
        XCTAssertFalse(summary.label.isEmpty)
        let melody = app.descendants(matching: .any)["line.wear.part.0"].firstMatch
        XCTAssertTrue(melody.exists)
        XCTAssertFalse(melody.label.contains("silent"), melody.label)       // the line itself was heard
        XCTAssertTrue(melody.label.contains("3–64 repeats every 2 bars"), melody.label)   // a 2-bar line, let play
        XCTAssertTrue(summary.label.hasPrefix("64 bars:"), summary.label)
        XCTAssertTrue(summary.label.contains("repeating"), summary.label)
        XCTAssertFalse(app.staticTexts["line.wear.advice"].firstMatch.exists)   // it describes; it does not advise
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-wear.png"))
        app.buttons["Generate"].firstMatch.tap()                           // another line: what was tried is gone
        XCTAssertTrue(summary.waitForNonExistence(timeout: 5))
    }

    /// Section transitions: Accumulate lets the next section's new players in one at a time, Dissolve lets the
    /// players not in the next leave first, Suspend rests over a held fifth before the next arrives.
    func testTransitions() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        func keep(_ name: String) {
            to("Arrange")
            app.buttons["arrangement.keep"].firstMatch.tap()
            let field = app.textFields["ask.field"].firstMatch
            XCTAssertTrue(field.waitForExistence(timeout: 5))
            replaceText(field, with: name)
            app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
            XCTAssertTrue(app.descendants(matching: .any)["arrangement.\(name)"].firstMatch.waitForExistence(timeout: 5), "“\(name)” not kept")
        }
        keep("Quiet")
        add("Phase pair")
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        keep("Full")
        tap("Form")
        app.buttons["form.add.Quiet"].firstMatch.tap()
        app.buttons["form.add.Full"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.section.1"].firstMatch.waitForExistence(timeout: 5))
        for _ in 0..<6 { app.buttons["Fewer bars in Quiet"].firstMatch.tap() }
        app.buttons["form.into.0.2"].firstMatch.tap()
        app.buttons["form.way.0.accumulate"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.way.0.accumulate"].firstMatch.isSelected)
        XCTAssertTrue(app.staticTexts["form.way.0.meaning"].firstMatch.label.hasPrefix("Accumulate"), app.staticTexts["form.way.0.meaning"].firstMatch.label)
        app.buttons["Again from the first"].firstMatch.tap()
        app.buttons["form.into.1.2"].firstMatch.tap()
        app.buttons["form.way.1.dissolve"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.way.1.dissolve"].firstMatch.isSelected)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-transitions.png"))
        app.buttons["form.toPerform"].firstMatch.tap()
        let at = app.staticTexts["sections.where"].firstMatch
        XCTAssertTrue(at.waitForExistence(timeout: 5))
        app.buttons["sections.first"].firstMatch.tap()
        stillPlaying()
        expectation(for: NSPredicate(format: "label CONTAINS 'still to come in'"), evaluatedWith: at)    // Full, its Phase held back
        waitForExpectations(timeout: 20)
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Full: bar' AND NOT (label CONTAINS 'still to come in')"), evaluatedWith: at)
        waitForExpectations(timeout: 20)                                   // and let in
        expectation(for: NSPredicate(format: "label BEGINSWITH 'To Quiet: dissolving'"), evaluatedWith: at)
        waitForExpectations(timeout: 40)                                   // the Phase leaves before Quiet comes again
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Quiet: bar'"), evaluatedWith: at)
        waitForExpectations(timeout: 20)
        stillPlaying()
        tap("Stop")
        tap("Form")
        app.buttons["form.way.0.suspend"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.way.0.suspend"].firstMatch.isSelected)
        app.buttons["form.toPerform"].firstMatch.tap()
        XCTAssertTrue(at.waitForExistence(timeout: 5))
        app.buttons["sections.first"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'To Full: suspended,'"), evaluatedWith: at)
        waitForExpectations(timeout: 20)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-suspended.png"))
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Full: bar'"), evaluatedWith: at)
        waitForExpectations(timeout: 20)
        stillPlaying()
        tap("Stop")
    }

    /// A section with no line (a piece begun from chords): Enter its territory opens nothing, and says why.
    func testTerritoryNoLine() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Library", wait: 10)
        app.buttons["library.new"].firstMatch.tap()
        tap("From chords")
        to("Arrange")
        app.buttons["arrangement.keep"].firstMatch.tap()
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "Chords only")
        app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
        tap("Form")
        app.buttons["form.add.Chords only"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.section.0"].firstMatch.waitForExistence(timeout: 5))
        tap("form.territory.0")
        let m = app.staticTexts["app.message"].firstMatch
        XCTAssertTrue(m.waitForExistence(timeout: 5))
        XCTAssertTrue(m.label.hasPrefix("Not opened:"), m.label)
        XCTAssertTrue(m.label.contains("has no line"), m.label)
        XCTAssertFalse(app.descendants(matching: .any)["territory.place"].firstMatch.exists)
    }

    /// The territory: entered from Form, a place the same music whichever way it is reached, Undo, Home, Back
    /// leaving the section as it was, Keep leaving its departure on Form.
    func testTerritory() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Arrange")
        app.buttons["arrangement.keep"].firstMatch.tap()
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "Ground")
        app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
        tap("Form")
        app.buttons["form.add.Ground"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.section.0"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(app.descendants(matching: .any)["Departure: Home"].firstMatch.exists)
        tap("form.territory.0")
        let place = app.descendants(matching: .any)["territory.place"].firstMatch
        XCTAssertTrue(place.waitForExistence(timeout: 5))
        XCTAssertEqual(place.label, "Home")
        let home = place.value as? String
        func go(_ x: Int, _ y: Int) { app.descendants(matching: .any)["territory.\(x).\(y)"].firstMatch.tap() }
        func at(_ label: String) { expectation(for: NSPredicate(format: "label == %@", label), evaluatedWith: place); waitForExpectations(timeout: 5) }
        go(1, 0); at("R1"); go(1, 1); at("H1 · R1")
        let viaRhythm = place.value as? String
        go(0, 0); at("Home")
        XCTAssertEqual(place.value as? String, home, "Home is not what it was")
        go(0, 1); at("H1"); go(1, 1); at("H1 · R1")
        XCTAssertEqual(place.value as? String, viaRhythm, "a place depends on the way it was reached")
        go(-2, 0); at("T2"); go(0, -2); at("M2")
        XCTAssertFalse(app.staticTexts["territory.words"].firstMatch.label.isEmpty)
        let state = app.staticTexts["territory.state"].firstMatch
        expectation(for: NSPredicate(format: "label == 'sounding'"), evaluatedWith: state)
        waitForExpectations(timeout: 10)
        stillPlaying()
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-a.png"))
        let inv = app.buttons["territory.invert"].firstMatch
        let was = inv.label
        tap("territory.invert")
        expectation(for: NSPredicate(format: "label != %@", was), evaluatedWith: inv)
        waitForExpectations(timeout: 5)
        go(-1, 2); at("H2 · T1")
        expectation(for: NSPredicate(format: "label == 'sounding'"), evaluatedWith: state)
        waitForExpectations(timeout: 10)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-b.png"))
        tap("territory.invert")
        sleep(1)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-c.png"))
        XCUIDevice.shared.orientation = .landscapeLeft
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-d.png"))
        XCUIDevice.shared.orientation = .portrait
        sleep(2)
        tap("territory.undo"); at("M2")
        tap("territory.home"); at("Home")
        go(1, 2); at("H2 · R1")
        tap("territory.back")
        XCTAssertTrue(app.buttons["form.section.0"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(app.descendants(matching: .any)["Departure: Home"].firstMatch.exists, "Back kept a departure")
        tap("form.territory.0")
        XCTAssertTrue(place.waitForExistence(timeout: 5))
        XCTAssertEqual(place.label, "Home")
        // two fingers: spreading goes out a terrace at a time, turning walks round it, pinching comes back Home
        let surface = app.windows.firstMatch
        surface.pinch(withScale: 2.4, velocity: 1)
        expectation(for: NSPredicate(format: "label != 'Home'"), evaluatedWith: place)
        waitForExpectations(timeout: 5)
        let spread = place.label
        surface.rotate(-0.9, withVelocity: -1)
        expectation(for: NSPredicate(format: "label != %@", spread), evaluatedWith: place)
        waitForExpectations(timeout: 5)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-e.png"))
        surface.pinch(withScale: 0.15, velocity: -2)
        at("Home")
        // one finger draws: a stroke through several places ends on the last, and one Undo takes the stroke back
        app.descendants(matching: .any)["territory.0.0"].firstMatch
            .press(forDuration: 0.2, thenDragTo: app.descendants(matching: .any)["territory.2.1"].firstMatch)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-territory-f.png"))
        at("H1 · R2")
        tap("territory.undo"); at("Home")
        go(0, -1); at("M1"); go(1, -1); at("M1 · R1")
        tap("territory.keep")
        XCTAssertTrue(app.buttons["form.section.0"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(app.descendants(matching: .any)["Departure: M1 · R1"].firstMatch.waitForExistence(timeout: 3), "Keep left no departure")
        to("Arrange")
        XCTAssertTrue(app.descendants(matching: .any)["arrangement.Ground"].firstMatch.waitForExistence(timeout: 5), "the source arrangement went")
        tap("Form")
        tap("form.context.0")
        stillPlaying()
        tap("Stop")
    }

    func testForm() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        XCTAssertTrue(app.staticTexts["lane0.status"].firstMatch.waitForExistence(timeout: 10))
        func keep(_ name: String) {
            to("Arrange")
            app.buttons["arrangement.keep"].firstMatch.tap()
            let field = app.textFields["ask.field"].firstMatch
            XCTAssertTrue(field.waitForExistence(timeout: 5))
            replaceText(field, with: name)
            app.buttons.matching(NSPredicate(format: "label == 'Keep'")).firstMatch.tap()
            XCTAssertTrue(arrangement(name).waitForExistence(timeout: 5), "“\(name)” not kept")
        }
        func arrangement(_ name: String) -> XCUIElement { app.descendants(matching: .any)["arrangement.\(name)"].firstMatch }
        tap("Form")
        XCTAssertTrue(app.staticTexts["form.needs"].firstMatch.waitForExistence(timeout: 5), "Form does not say it needs an arrangement")
        keep("Form A")
        add("Phase pair")
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        keep("Form B")
        arrangement("Form A").tap()                                        // opened: what plays is Form A again
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForNonExistence(timeout: 5), "Form A opened still has its Phase")
        arrangement("Form B").tap()
        XCTAssertTrue(app.buttons["player.Phase"].firstMatch.waitForExistence(timeout: 5))
        tap("Form")
        app.buttons["form.add.Form A"].firstMatch.tap()
        app.buttons["form.add.Form B"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.section.1"].firstMatch.waitForExistence(timeout: 5))
        let bars = app.staticTexts["form.bars.0"].firstMatch
        for _ in 0..<6 { app.buttons["Fewer bars in Form A"].firstMatch.tap() }
        XCTAssertEqual(bars.label, "2 bars")
        app.buttons["form.into.0.1"].firstMatch.tap()
        XCTAssertTrue(app.buttons["form.into.0.1"].firstMatch.isSelected)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-form.png"))
        for (b, w) in [(4, "suspend"), (8, "accumulate")] {                       // the drawn ways, for a look
            app.buttons["form.into.0.\(b)"].firstMatch.tap()
            app.buttons["form.way.0.\(w)"].firstMatch.tap()
            try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-form-\(w).png"))
        }
        app.buttons["form.into.0.1"].firstMatch.tap()
        app.buttons["form.way.0.crossfade"].firstMatch.tap()
        app.buttons["form.toPerform"].firstMatch.tap()
        let at = app.staticTexts["sections.where"].firstMatch
        XCTAssertTrue(at.waitForExistence(timeout: 5))
        app.buttons["sections.first"].firstMatch.tap()
        stillPlaying()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Form A: bar'"), evaluatedWith: at)
        waitForExpectations(timeout: 10)
        XCTAssertFalse(app.otherElements["stage.Phase"].firstMatch.exists || app.staticTexts["stage.Phase"].firstMatch.exists, "Form A has no Phase")
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Form B: bar'"), evaluatedWith: at)
        waitForExpectations(timeout: 30)                                   // it moved on by itself
        XCTAssertTrue(app.staticTexts["conduct.Phase"].firstMatch.waitForExistence(timeout: 10), "Form B's Phase is not on the stage")
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-sections.png"))
        app.buttons["sections.0"].firstMatch.tap()                         // back to the first, at the bar line
        expectation(for: NSPredicate(format: "label BEGINSWITH 'Form A: bar'"), evaluatedWith: at)
        waitForExpectations(timeout: 15)
        stillPlaying()
        tap("Stop")
        // the piece saved keeps its arrangements and its form; opened again, they are there
        app.buttons["Save the piece"].firstMatch.tap()
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "Form piece")
        let asNew = app.buttons["Save as a new piece"].firstMatch
        if asNew.waitForExistence(timeout: 1) { asNew.tap() } else { app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap() }
        tap("Library")
        let row = app.buttons["piece.Form piece"].firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: 5))
        row.tap()
        to("Arrange")
        XCTAssertTrue(arrangement("Form A").waitForExistence(timeout: 5), "the piece opened without its arrangements")
        XCTAssertTrue(arrangement("Form B").exists)
        tap("Form")
        XCTAssertTrue(app.buttons["form.section.1"].firstMatch.waitForExistence(timeout: 5), "the piece opened without its form")
        // an arrangement removed from its ⋯, in sight (no hold); its section on Form stays
        to("Arrange")
        app.buttons["arrangement.more.Form B"].firstMatch.tap()
        let remove = app.buttons.matching(NSPredicate(format: "label == 'Remove'")).firstMatch
        XCTAssertTrue(remove.waitForExistence(timeout: 5))
        remove.tap()
        XCTAssertTrue(arrangement("Form B").waitForNonExistence(timeout: 5), "Form B not removed")
        XCTAssertTrue(arrangement("Form A").exists)
        tap("Form")
        XCTAssertTrue(app.buttons["form.section.1"].firstMatch.waitForExistence(timeout: 5), "the section went with its arrangement")
        // the quick start on the Library: closed while there are pieces; opens and closes
        tap("Library")
        let guide = app.buttons["quickstart"].firstMatch
        XCTAssertTrue(guide.waitForExistence(timeout: 5))
        XCTAssertFalse(app.descendants(matching: .any)["quickstart.steps"].exists)
        guide.tap()
        XCTAssertTrue(app.descendants(matching: .any)["quickstart.steps"].firstMatch.waitForExistence(timeout: 5))
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-quickstart.png"))
        guide.tap()
        XCTAssertTrue(app.descendants(matching: .any)["quickstart.steps"].firstMatch.waitForNonExistence(timeout: 5))
        // leave no pieces behind
        tap("Library")
        XCTAssertTrue(row.waitForExistence(timeout: 5))
        row.press(forDuration: 1.2)
        tap("Delete…")
        app.buttons.matching(NSPredicate(format: "label == 'Delete'")).firstMatch.tap()
        XCTAssertFalse(row.waitForExistence(timeout: 2) && row.isHittable)
    }

    /// Editing on Line, with no mode chosen: a note removed, one added by a tap in an empty place, one moved up;
    /// each lands at once.
    func testEditLine() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        app.buttons["Score"].firstMatch.tap()
        let field = app.otherElements["score.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 10))
        let count = app.staticTexts["score.move.note"].firstMatch
        XCTAssertTrue(count.waitForExistence(timeout: 5))
        func notes() -> Int { Int(count.label.components(separatedBy: " of ").last ?? "") ?? -1 }
        let status = app.staticTexts["score.status"].firstMatch
        let n0 = notes()
        XCTAssertGreaterThan(n0, 1)
        app.buttons["score.Remove"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label ENDSWITH %@", "of \(n0 - 1)"), evaluatedWith: count)
        waitForExpectations(timeout: 5)
        XCTAssertTrue(status.label.hasPrefix("a note removed"), status.label)
        // a tap high in the field, where no note is: a note added (on a note's own beat, that note takes the pitch)
        field.coordinate(withNormalizedOffset: CGVector(dx: 0.52, dy: 0.06)).tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'a note added'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
        XCTAssertGreaterThanOrEqual(notes(), n0 - 1)
        app.buttons["score.Higher"].firstMatch.tap()
        expectation(for: NSPredicate(format: "label BEGINSWITH 'a note a step higher'"), evaluatedWith: status)
        waitForExpectations(timeout: 5)
        tap("Play")
        sleep(2)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-edit.png"))
        stillPlaying()
        app.buttons["Controls"].firstMatch.tap()                           // as the other tests expect it
    }

    /// The first launch: the welcome's choices make the first piece (key, tempo, meter), then the tour goes round
    /// every stop and ends; it can be taken again from Settings.
    func testWelcome() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble", "-welcome"]
        app.launch()
        let dir = "/tmp/numerus-visual"
        try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
        func shot(_ n: String) { try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "\(dir)/\(n).png")) }
        let begin = app.buttons["welcome.tour"].firstMatch
        XCTAssertTrue(begin.waitForExistence(timeout: 10), "no welcome")
        app.buttons["welcome.tonic.D"].firstMatch.tap()
        app.buttons["welcome.mode.Dorian"].firstMatch.tap()
        app.buttons["Faster"].firstMatch.tap()
        app.buttons["Faster"].firstMatch.tap()
        XCTAssertEqual(app.staticTexts["welcome.tempo"].firstMatch.label, "88 bpm")
        app.buttons["new.meter.3-4"].firstMatch.tap()
        app.buttons["welcome.character.Driving"].firstMatch.tap()
        shot("welcome")
        if !begin.isHittable { app.swipeUp() }
        begin.tap()
        XCTAssertTrue(begin.waitForNonExistence(timeout: 5), "the welcome stayed")
        let key = app.buttons["compose.setting"].firstMatch                // the piece as chosen, before it plays
        XCTAssertTrue(key.waitForExistence(timeout: 10))
        expectation(for: NSPredicate(format: "value == %@", "D dorian, 88 bpm, 3/4"), evaluatedWith: key)
        waitForExpectations(timeout: 5)
        shot("welcome-begun")
        let title = app.staticTexts["tour.title"].firstMatch
        XCTAssertTrue(title.waitForExistence(timeout: 5), "no tour")
        let titles = ["Press Play", "This is your line", "Develop it", "One note at a time", "Invite the players", "Give it a form",
                      "Steer it live", "Where the notes go", "Keep what you make"]
        for (k, t) in titles.enumerated() {
            XCTAssertEqual(title.label, t)
            if k == 0 { tap("Play") }                                     // the page can be used under the tour
            shot("tour-\(k + 1)")
            app.buttons["tour.next"].firstMatch.tap()
            if k < titles.count - 1 {
                expectation(for: NSPredicate(format: "label == %@", titles[k + 1]), evaluatedWith: title)
                waitForExpectations(timeout: 5)
            }
        }
        XCTAssertTrue(title.waitForNonExistence(timeout: 5), "the tour did not end")
        XCTAssertTrue(app.otherElements["score.field"].firstMatch.waitForExistence(timeout: 5), "not back on the line")
        stillPlaying()
        // again from Settings, and ended part way
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Settings'")).firstMatch.tap()
        tap("Tour")
        XCTAssertTrue(title.waitForExistence(timeout: 5))
        XCTAssertEqual(title.label, "Press Play")
        app.buttons["tour.end"].firstMatch.tap()
        XCTAssertTrue(title.waitForNonExistence(timeout: 5))
        app.buttons["Controls"].firstMatch.tap()                           // as the other tests expect it
    }

    /// The chosen note on Line: accented and back, an octave up and down, rested and brought back; then Home, the
    /// line as it began.
    func testLineEdits() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        to("Line")
        app.buttons["Score"].firstMatch.tap()
        let count = app.staticTexts["score.move.note"].firstMatch
        XCTAssertTrue(count.waitForExistence(timeout: 10))
        func notes() -> Int { Int(count.label.components(separatedBy: " of ").last ?? "") ?? -1 }
        let status = app.staticTexts["score.status"].firstMatch
        func said(_ prefix: String) {
            expectation(for: NSPredicate(format: "label BEGINSWITH %@", prefix), evaluatedWith: status)
            waitForExpectations(timeout: 5)
        }
        let n0 = notes()
        XCTAssertGreaterThan(n0, 2)
        app.buttons["score.Next note"].firstMatch.tap()
        let wasAccented = app.buttons["score.Unaccent"].firstMatch.exists
        app.buttons[wasAccented ? "score.Unaccent" : "score.Accent"].firstMatch.tap()
        said(wasAccented ? "an accent taken off" : "a note accented")
        XCTAssertTrue(app.buttons[wasAccented ? "score.Accent" : "score.Unaccent"].firstMatch.waitForExistence(timeout: 3))
        app.buttons[wasAccented ? "score.Accent" : "score.Unaccent"].firstMatch.tap()
        said(wasAccented ? "a note accented" : "an accent taken off")
        app.buttons["score.Octave up"].firstMatch.tap()
        said("a note an octave higher")
        app.buttons["score.Octave down"].firstMatch.tap()
        said("a note an octave lower")
        app.buttons["score.Rest"].firstMatch.tap()
        said("a note rested")
        XCTAssertEqual(notes(), n0 - 1)
        let resting = app.staticTexts["score.resting"].firstMatch
        XCTAssertTrue(resting.waitForExistence(timeout: 3))
        XCTAssertEqual(resting.label, "1 note resting")
        app.buttons["score.Bring back"].firstMatch.tap()
        said("a note brought back")
        XCTAssertEqual(notes(), n0)
        XCTAssertFalse(resting.exists)
        app.buttons["score.Home"].firstMatch.tap()
        said("Home: the line as it began")
        app.buttons["score.Home"].firstMatch.tap()
        said("At home")
        // away from home again, playing: the outline of home and the rested note drawn hollow
        app.buttons["score.Octave up"].firstMatch.tap()
        app.buttons["score.Next note"].firstMatch.tap()
        app.buttons["score.Rest"].firstMatch.tap()
        said("a note rested")
        tap("Play")
        sleep(3)
        try? XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "/tmp/numerus-visual/line-edits.png"))
        app.buttons["score.Octave down"].firstMatch.tap()                 // edited while playing: it goes on in place
        said("a note an octave lower")
        sleep(3)
        stillPlaying()
        app.buttons["Controls"].firstMatch.tap()                           // as the other tests expect it
    }

    private func lane0(_ name: String) {
        to("Line")
        let b = app.buttons["lane0.\(name)"].firstMatch
        XCTAssertTrue(b.waitForExistence(timeout: 5))
        b.tap()
    }

    func testCompose() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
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
        XCTAssertTrue(app.buttons["Shorter drift"].firstMatch.waitForExistence(timeout: 5), "no phase settings")
        // its pace: from a beat a step to minutes a step, said in time as well as bars
        let pace = app.staticTexts["phase.drift"].firstMatch, paceTime = app.staticTexts["phase.drift.time"].firstMatch
        let slower = app.buttons["Longer drift"].firstMatch, faster = app.buttons["Shorter drift"].firstMatch
        XCTAssertEqual(pace.label, "4 bars")
        for _ in 0..<20 where slower.isEnabled { slower.tap() }
        XCTAssertEqual(pace.label, "256 bars")
        XCTAssertTrue(paceTime.label.contains("min") && paceTime.label.hasSuffix("a step"), "the slowest pace in time: \(paceTime.label)")
        for _ in 0..<20 where faster.isEnabled { faster.tap() }
        XCTAssertEqual(pace.label, "¼ bar")
        slower.tap()                                                      // ½ bar
        XCTAssertEqual(pace.label, "½ bar")
        onStage("Phase: ahead")
        let off = app.staticTexts["phase.offset"].firstMatch
        XCTAssertTrue(off.waitForExistence(timeout: 3))
        let moved = NSPredicate(format: "label CONTAINS 'ahead'")
        expectation(for: moved, evaluatedWith: off)
        waitForExpectations(timeout: 10)
        app.buttons["By steps"].firstMatch.tap()
        onStage("Phase: return")
        expectation(for: NSPredicate(format: "label == 'In unison'"), evaluatedWith: off)
        waitForExpectations(timeout: 10)
        tap("Perform")
        tap("Phase: go")
        XCTAssertTrue(button("Phase: hold").waitForExistence(timeout: 5))
        tap("Phase: hold")
        tap("Arrange")
        stillPlaying()
        add("Second melody")
        let its = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'arrange.toLine.'")).firstMatch
        XCTAssertTrue(its.waitForExistence(timeout: 5), "no way from the second melody to its line")
        its.tap()
        XCTAssertTrue(app.buttons["line.whose.1"].firstMatch.waitForExistence(timeout: 5), "Line offers no choice of line")
        XCTAssertTrue(app.buttons["line.whose.1"].firstMatch.isSelected)
        lane(1, "Generate")
        lane(1, "Develop")
        app.buttons["line.whose.0"].firstMatch.tap()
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
        let scenes = app.buttons["Library"].firstMatch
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

    /// A piece saved in the app is in the plug-in's Library; chosen, the plug-in plays it whole (its players, its
    /// form), with its own Play while no host transport leads.
    func testPluginPlaysPiece() {
        app.terminate()
        app.launchArguments = ["-freshEnsemble"]
        app.launch()
        tap("Line", wait: 10)
        tap("Save the piece")
        let field = app.textFields["ask.field"].firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        replaceText(field, with: "Plug piece")
        app.buttons.matching(NSPredicate(format: "label == 'Save'")).firstMatch.tap()
        let m = app.staticTexts["app.message"].firstMatch
        XCTAssertTrue(m.waitForExistence(timeout: 5))
        XCTAssertEqual(m.label, "Saved “Plug piece”")

        app.terminate()
        app.launchArguments = ["-freshEnsemble", "--show", "plugin"]
        app.launch()
        let library = app.buttons["Library"].firstMatch
        XCTAssertTrue(library.waitForExistence(timeout: 15), "no plug-in view")
        // a new instance opens with a piece (the newest, or the last played), not a scene
        XCTAssertTrue(app.buttons["Piece"].firstMatch.waitForExistence(timeout: 5), "the plug-in did not open with a piece")
        XCTAssertFalse(app.buttons["Scene"].firstMatch.exists)
        library.tap()
        let row = app.buttons["plugin.piece.Plug piece"].firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: 5), "the piece saved is not in the plug-in's Library")
        row.tap()
        XCTAssertTrue(app.buttons["Piece"].firstMatch.waitForExistence(timeout: 5), "the plug-in is not playing a piece")
        XCTAssertTrue(app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Piece: Plug piece'")).firstMatch.waitForExistence(timeout: 5),
                      "the Piece page does not show the piece")
        XCTAssertTrue(app.staticTexts["Melody"].firstMatch.exists, "the piece's players are not listed")
        // the preview host leads (playing, 100 BPM), as AUM does: the piece follows its transport
        let bar = app.staticTexts.matching(NSPredicate(format: "label MATCHES '[0-9]+·[0-9]+'")).firstMatch
        XCTAssertTrue(bar.waitForExistence(timeout: 5))
        let first = bar.label
        sleep(4)
        XCTAssertNotEqual(bar.label, first, "the piece does not move with the host")
        XCTAssertTrue(app.staticTexts["with the host"].firstMatch.exists)
        // Perform's direction, in place of the scene's nine sliders
        for name in ["Activity", "Independence", "Stability", "Pace"] {
            XCTAssertTrue(app.otherElements["direction.\(name)"].firstMatch.exists || app.descendants(matching: .any)["direction.\(name)"].firstMatch.exists,
                          "no \(name) on the Piece page")
        }
        let activity = app.descendants(matching: .any)["direction.Activity"].firstMatch
        activity.swipeRight()                                  // the hand to "intense"
        sleep(2)
        XCTAssertNotEqual(activity.value as? String, "as written", "Activity did not move")
        app.buttons["direction.asWritten"].firstMatch.tap()

        // a scene chosen from the Library takes the piece's place
        library.tap()
        let arc = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'An Arc'")).firstMatch
        XCTAssertTrue(arc.waitForExistence(timeout: 5))
        arc.tap()
        XCTAssertTrue(app.buttons["Scene"].firstMatch.waitForExistence(timeout: 5), "the scene did not replace the piece")
    }

    /// Ableton Link: Settings shows the row with its state; the row opens Ableton's pane, whose switch enables Link
    /// (the row then says so, and Perform's tempo is the session's); with Link on and alone, Play plays at once and
    /// the tempo control still changes the tempo. Left as it was found.
    func testAbletonLink() {
        func row() -> XCUIElement {
            tap("Settings")
            let r = app.buttons["abletonLink"].firstMatch
            XCTAssertTrue(r.waitForExistence(timeout: 5), "Ableton Link is not in Settings")
            return r
        }
        func pane(_ r: XCUIElement) -> XCUIElement {
            r.tap()
            let done = app.buttons["link.done"].firstMatch
            XCTAssertTrue(done.waitForExistence(timeout: 5), "Ableton's pane did not open")
            return done
        }
        tap("Line", wait: 10)
        let first = row()
        let wasEnabled = first.label.contains("Enabled")
        XCTAssertTrue(first.label.contains(wasEnabled ? "Enabled" : "Disabled"), first.label)
        var done = pane(first)
        let link = app.switches.firstMatch
        XCTAssertTrue(link.waitForExistence(timeout: 5), "the pane has no Link switch")
        link.tap()
        let s = XCTAttachment(screenshot: app.screenshot()); s.name = "Ableton Link pane"; s.lifetime = .keepAlways
        add(s)
        done.tap()
        XCTAssertFalse(done.waitForExistence(timeout: 2), "Done did not close the pane")
        let second = row()
        XCTAssertTrue(second.label.contains(wasEnabled ? "Disabled" : "Enabled"), second.label)
        app.tap()                                                // close the menu
        if !wasEnabled {
            // Link on, alone: Play plays at once, on the session's beat, and the tempo shown is the session's
            tap("Perform")
            XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Link'")).firstMatch.waitForExistence(timeout: 5),
                          "Perform does not say the tempo is Link's")
            tap("Play")
            stillPlaying()
            tap("Stop")
            XCTAssertTrue(button("Play").waitForExistence(timeout: 3), "Stop did not stop with Link on")
        }
        done = pane(row())                                       // and back as it was
        app.switches.firstMatch.tap()
        done.tap()
    }
}
