// Plays the REAL board through the cable: start tools/bridge.py first (localhost:8172).
// Needs scroll.gb, save.gb, crash.gb (tests/gb/roms), scroll-h.nes (tests/nes/roms) and the files of tests/mock/make_files.py in Files > On My iPhone.
// It replaces the loaded game. Without the bridge these tests are skipped.
// TEST_RUNNER_SHOTS=<folder> saves each step twice: NAME-app.png and NAME-board.png.
import XCTest

final class RealBoardTests: XCTestCase {
    let app = XCUIApplication()

    func boardPicture() -> Data {
        var out = Data()
        let done = expectation(description: "shot")
        URLSession.shared.dataTask(with: URL(string: "http://localhost:8172/shot.png")!) { d, _, _ in out = d ?? Data(); done.fulfill() }.resume()
        wait(for: [done], timeout: 12)
        return out
    }
    @discardableResult func pair(_ name: String) -> Data {
        let b = boardPicture()
        XCTAssertGreaterThan(b.count, 500, "no picture from the board")
        if let dir = ProcessInfo.processInfo.environment["SHOTS"] {
            try! XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "\(dir)/\(name)-app.png"))
            try! b.write(to: URL(fileURLWithPath: "\(dir)/\(name)-board.png"))
        }
        return b
    }
    func el(_ id: String) -> XCUIElement { app.descendants(matching: .any)[id].firstMatch }
    func see(_ id: String, _ seconds: Double = 8, line: UInt = #line) { XCTAssertTrue(el(id).waitForExistence(timeout: seconds), "no \(id)", line: line) }
    func note(_ words: String, line: UInt = #line) { see("note", line: line); XCTAssertEqual(el("note").label, words, line: line) }
    func games() { el("games").tap(); see("game.doom") }
    func push(_ dx: Double, _ dy: Double, _ t: Double = 0.1) { el("pad.dpad").coordinate(withNormalizedOffset: .init(dx: dx, dy: dy)).press(forDuration: t) }

    func pick(_ name: String) {
        see("game.load"); el("game.load").tap()
        let file = app.cells.matching(NSPredicate(format: "label BEGINSWITH %@", name)).firstMatch
        for _ in 0..<3 where !file.waitForExistence(timeout: 3) {
            if app.buttons["Browse"].exists { app.buttons["Browse"].firstMatch.tap() }
            let here = app.cells.matching(NSPredicate(format: "label CONTAINS 'On My iPhone'")).firstMatch
            if here.waitForExistence(timeout: 2) { here.tap() }
        }
        if file.frame.maxY > app.frame.height - 160 { app.swipeUp() }        // under the bar at the bottom
        if file.frame.minY < 130 { app.swipeDown() }                         // under the bar at the top
        file.tap()
    }

    override func setUpWithError() throws {
        continueAfterFailure = false
        try XCTSkipIf(boardPicture().isEmpty, "tools/bridge.py is not running")
        XCUIDevice.shared.orientation = .portrait
        app.launchArguments = ["-board", "localhost:8172"]
        app.launch()
        if el("games").waitForExistence(timeout: 6) { el("games").tap() }     // the board was still in a game
        see("game.doom", 12)
    }
    override func tearDown() { if el("games").exists { el("games").tap(); see("game.doom") } }

    func test1Bricks() {
        pair("menu")
        el("game.bricks").tap(); see("pad.dpad"); sleep(1)
        let before = pair("bricks-start")
        for _ in 0..<3 { push(0.12, 0.5) }
        el("pad.a").tap(); push(0.5, 0.12); sleep(1)
        XCTAssertNotEqual(before, pair("bricks-played"))
        el("pad.start").tap(); note("Paused. Press A"); pair("bricks-paused")
        el("pad.start").tap(); sleep(1); XCTAssertFalse(el("note").exists)
        XCUIDevice.shared.press(.home); sleep(8); pair("bricks-phone-gone")
        app.activate(); see("note", 12); note("Paused. Press A"); pair("bricks-phone-back")
        el("pad.start").tap(); sleep(1); XCTAssertFalse(el("note").exists)
        games()
    }

    func test2GameBoy() {
        pick("scroll"); see("pad.a", 20); sleep(1); pair("gb-scroll")
        push(0.88, 0.5, 0.4); push(0.5, 0.12, 0.4); el("pad.a").tap(); pair("gb-scroll-moved")
        el("pad.start").tap(); XCTAssertFalse(el("note").exists, "Start alone belongs to the game")
        games()
        pick("save"); see("pad.a", 20); sleep(1)
        for _ in 0..<5 { el("pad.a").tap(); usleep(200_000) }
        pair("gb-save-five"); sleep(3); games()
        el("game.gb").tap(); see("pad.a"); sleep(1); pair("gb-save-again"); games()
        pick("crash"); see("pad.a", 20); note("This game stopped. Tap Games"); pair("gb-crash"); games()
    }

    func test2NES() {
        pick("scroll-h"); see("pad.a", 20); sleep(1); let first = pair("nes-scroll"); XCTAssertFalse(el("note").exists)
        push(0.88, 0.5, 0.5); XCTAssertNotEqual(first, pair("nes-moved")); games()
        pick("Special NES"); XCTAssertTrue(app.alerts.staticTexts["This game uses cartridge type 5. Only types 0 to 4 work."].waitForExistence(timeout: 8))
        app.alerts.buttons["OK"].tap(); el("game.gb").tap(); see("pad.a"); XCTAssertFalse(el("note").exists, "the old game is kept"); games()
    }

    func test3WrongFiles() {
        for (name, words) in [("Color Only", "This game needs a Game Boy Color."), ("Not A Game", "This is not a Game Boy or NES game."), ("Too Big", "This game is too big. The limit is 1 MB.")] {
            pick(name); XCTAssertTrue(app.alerts.staticTexts[words].waitForExistence(timeout: 8), words)
            app.alerts.buttons["OK"].tap()
        }
        see("game.gb"); pair("wrong-files")
    }

    func test4DoomTwice() {
        el("game.doom").tap(); see("pad.stick"); sleep(5)
        let title = pair("doom-start")
        el("pad.menu").tap(); sleep(1); XCTAssertNotEqual(title, pair("doom-menu"))
        for _ in 0..<3 { el("pad.fire").tap(); sleep(1) }              // New game, episode, skill
        sleep(2); pair("doom-level")
        let s = el("pad.stick"), mid = s.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.5))
        mid.press(forDuration: 0.1, thenDragTo: s.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.05)), withVelocity: .fast, thenHoldForDuration: 1.5)
        el("pad.fire").tap(); pair("doom-walked")
        XCUIDevice.shared.press(.home); sleep(8); app.activate(); see("note", 12); note("Paused. Press Menu"); pair("doom-phone-back")
        el("pad.menu").tap(); sleep(1); XCTAssertFalse(el("note").exists)
        XCUIDevice.shared.orientation = .landscapeLeft; sleep(1); el("pad.fire").tap(); pair("doom-wide")
        XCUIDevice.shared.orientation = .portrait; sleep(1)
        games(); sleep(1); pair("doom-left")
        let t = Date()
        el("game.doom").tap(); see("pad.stick", 15); print("DOOM AGAIN after \(Date().timeIntervalSince(t)) s"); sleep(4); pair("doom-again")
        games()
        el("game.bricks").tap(); see("pad.dpad", 12); pair("bricks-after-doom"); games()
    }
}
