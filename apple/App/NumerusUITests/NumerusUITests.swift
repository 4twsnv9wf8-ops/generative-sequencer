import XCTest

/// Taps through the app as a person would: play, a voice and its sheet, adding a voice from the catalog,
/// editing a definition, a form, undo, and the scenes page. Each edit must leave the scene playing.
final class NumerusUITests: XCTestCase {
    private var app: XCUIApplication!

    override func setUp() {
        continueAfterFailure = false
        app = XCUIApplication()
        app.launchArguments = ["--scene", "glass_canon.json"]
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

        // a voice's sheet: mutate it, close it
        voiceRow("Figure").tap()
        tap("Mutate now")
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
}
