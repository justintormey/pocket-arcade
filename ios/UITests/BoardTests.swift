// Drives the app against tests/mock/mock_board.py on localhost:8173. Start the mock first.
// The file tests need the files from tests/mock/make_files.py in Files > On My iPhone.
// TEST_RUNNER_SHOTS=<folder> saves a picture of every screen there.
import XCTest

final class BoardTests: XCTestCase {
    let app = XCUIApplication()

    @discardableResult func mock(_ path: String) -> Any {
        var out: Any = [], done = expectation(description: path)
        URLSession.shared.dataTask(with: URL(string: "http://localhost:8173/mock/\(path)")!) { d, _, e in
            if let d { out = (try? JSONSerialization.jsonObject(with: d)) ?? [] } else { XCTFail("mock: \(e!)") }
            done.fulfill()
        }.resume()
        wait(for: [done], timeout: 5)
        return out
    }
    var log: [String] { (mock("log") as? [[Any]] ?? []).compactMap { $0[1] as? String } }
    var times: [Double] { (mock("log") as? [[Any]] ?? []).filter { ($0[1] as! String).first.map { "bm".contains($0) } == true }.compactMap { $0[0] as? Double } }

    func shot(_ name: String) {
        guard let dir = ProcessInfo.processInfo.environment["SHOTS"] else { return }
        try! XCUIScreen.main.screenshot().pngRepresentation.write(to: URL(fileURLWithPath: "\(dir)/\(name).png"))
    }
    func turn(_ o: UIDeviceOrientation) { XCUIDevice.shared.orientation = o; sleep(1) }
    func el(_ id: String) -> XCUIElement { app.descendants(matching: .any)[id].firstMatch }
    func see(_ id: String, _ seconds: Double = 6, line: UInt = #line) { XCTAssertTrue(el(id).waitForExistence(timeout: seconds), "no \(id)", line: line) }
    func waitFor(_ what: String, _ seconds: Double = 5, line: UInt = #line, _ ok: () -> Bool) {
        let end = Date() + seconds
        while !ok() { if Date() > end { XCTFail(what, line: line); return }; usleep(150_000) }
    }

    override func setUp() {
        continueAfterFailure = false
        mock("reset")
        app.launchArguments = ["-board", "localhost:8173"]
    }
    override func tearDown() { XCUIDevice.shared.orientation = .portrait }

    func testEveryScreen() {
        app.launch()
        for (o, way) in [(UIDeviceOrientation.portrait, "tall"), (.landscapeLeft, "wide")] {
            turn(o)
            mock("reset"); see("game.bricks"); shot("\(way)-home-empty")
            mock("set?rom=GOOD%20GAME&best=4200"); see("game.gb"); shot("\(way)-home")
            el("showButtons").tap(); see("pad.a"); shot("\(way)-menu-pad"); el("games").tap()
            el("game.bricks").tap(); see("pad.dpad")
            mock("set?score=128400&best=128400&level=12&lines=104"); sleep(1); shot("\(way)-bricks")
            mock("set?state=over"); see("note"); shot("\(way)-bricks-over")
            el("games").tap(); see("game.sleigh"); el("game.sleigh").tap(); see("note"); XCTAssertEqual(el("note").label, "Press A to fly")
            mock("set?state=play&score=14&best=31"); see("number.best"); sleep(1); shot("\(way)-sleigh"); XCTAssertFalse(el("tilt").exists)
            el("games").tap(); see("game.gb"); el("game.gb").tap(); see("pad.a"); shot("\(way)-gb")
            el("games").tap(); see("game.doom"); el("game.doom").tap(); see("pad.stick"); shot("\(way)-doom")
            el("games").tap(); see("game.doom")
        }
        XCTAssertTrue(log.contains("gbricks") && log.contains("gsleigh") && log.contains("ggb") && log.contains("gdoom") && log.contains("gmenu"))
    }

    func testButtonsSendTheirBits() {
        app.launch(); see("game.bricks"); el("game.bricks").tap(); see("pad.a")
        for (id, m) in [("a", "b1"), ("b", "b2"), ("select", "b4"), ("start", "b8")] { el("pad.\(id)").tap(); waitFor("\(id) sends \(m)") { log.contains(m) } }
        // Slide round the pad with one finger, then off it.
        let d = el("pad.dpad")
        let left = d.coordinate(withNormalizedOffset: .init(dx: 0.12, dy: 0.5)), right = d.coordinate(withNormalizedOffset: .init(dx: 0.88, dy: 0.5))
        left.press(forDuration: 0.3, thenDragTo: right, withVelocity: .slow, thenHoldForDuration: 0.3)
        waitFor("left, then right, then let go") { log.contains("b20") && log.contains("b10") && log.last == "b0" }
        left.press(forDuration: 0.2, thenDragTo: d.coordinate(withNormalizedOffset: .init(dx: 0.3, dy: -0.8)), withVelocity: .fast, thenHoldForDuration: 1.5)
        let l = log, at = l.lastIndex(of: "b20")!
        XCTAssertGreaterThanOrEqual(l[at...].filter { $0 == "b0" }.count, 3, "let go while the finger was still down outside: \(l.suffix(12))")
        // A thumb that began on the pad and slid down to Select still only steers.
        d.coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.88)).press(forDuration: 0.2, thenDragTo: el("pad.select").coordinate(withNormalizedOffset: .init(dx: 0.5, dy: 0.2)), withVelocity: .slow, thenHoldForDuration: 0.3)
        XCTAssertEqual(log.filter { $0 == "b4" }.count, l.filter { $0 == "b4" }.count, "steering pressed Select")
        el("games").tap(); see("game.doom"); el("game.doom").tap(); see("pad.stick")
        for (id, m) in [("fire", "m2"), ("open", "m1"), ("gun", "m9"), ("stepLeft", "m4"), ("stepRight", "m8"), ("menu", "m100"), ("map", "m200")] {
            el("pad.\(id)").tap(); waitFor("\(id) sends \(m)") { log.contains(m) }
        }
        XCTAssertEqual(log.last, "m0")
    }

    func testHeartbeat() {
        app.launch(); see("game.bricks"); el("game.bricks").tap(); sleep(5)
        let t = times, gaps = zip(t.dropFirst(), t).map { $0 - $1 }
        XCTAssertGreaterThan(t.count, 5)
        XCTAssertLessThan(gaps.max()!, 1, "\(gaps)")
        print("HEARTBEAT longest gap \(gaps.max()!)")
    }

    func testDropAndComeBack() {
        app.launch(); see("game.bricks"); el("game.bricks").tap(); see("pad.a")
        mock("drop?for=14"); see("connectTitle"); shot("back")
        waitFor("says it does not answer", 12) { app.staticTexts["Your arcade is not answering"].exists }; shot("noanswer")
        see("pad.a", 15)
        mock("mute?for=8"); see("connectTitle", 8)
        see("pad.a", 15)
    }

    func testBackgroundLetsGoAndPauses() {
        app.launch(); see("game.bricks"); el("game.bricks").tap(); see("pad.a")
        XCUIDevice.shared.press(.home)
        waitFor("pause, then hang up") { let l = log; return l.contains("p") && l.last == "(closed)" }
        app.activate(); see("note"); XCTAssertEqual(el("note").label, "Paused. Press A")
        el("pad.start").tap(); waitFor("plays on") { !el("note").exists }
    }

    func testTilt() {
        app.launchArguments += ["-gravity", "0.25,0"]              // right edge 14.5 degrees down
        app.launch(); see("game.bricks"); el("game.bricks").tap(); see("tilt"); el("tilt").tap()
        waitFor("tilt 48") { log.contains("t48") }; see("center"); shot("tilt")
        turn(.landscapeLeft); XCTAssertLessThan(app.frame.width, app.frame.height, "the screen must not turn while tilting")
        turn(.portrait)
        el("center").tap(); waitFor("zero") { log.contains("t0") }
        el("tilt").tap(); waitFor("tilt off") { log.contains("tx") }
        let n = log.filter { $0.hasPrefix("t") }.count; sleep(1); XCTAssertEqual(log.filter { $0.hasPrefix("t") }.count, n)
        turn(.landscapeLeft); XCTAssertGreaterThan(app.frame.width, app.frame.height); shot("tilt-wide-off")
        el("tilt").tap(); see("center"); shot("tilt-wide")
    }

    // ---------- Files ----------
    func pick(_ name: String) {
        see("game.load"); el("game.load").tap()
        let file = app.cells.containing(.staticText, identifier: name).firstMatch, byLabel = app.cells.matching(NSPredicate(format: "label BEGINSWITH %@", name)).firstMatch
        for _ in 0..<3 where !(file.waitForExistence(timeout: 3) || byLabel.exists) {
            if app.buttons["Browse"].exists { app.buttons["Browse"].firstMatch.tap() }
            let here = app.cells.matching(NSPredicate(format: "label CONTAINS 'On My iPhone'")).firstMatch
            if here.waitForExistence(timeout: 2) { here.tap() }
        }
        let row = file.exists ? file : byLabel
        if row.frame.maxY > app.frame.height - 160 { app.swipeUp() }        // under the bar at the bottom
        if row.frame.minY < 130 { app.swipeDown() }                         // under the bar at the top
        row.tap()
    }

    func testLoadGoodGame() {
        mock("rom?slow=1"); app.launch(); pick("Good Game"); see("loadProgress"); shot("loading")
        let part = app.staticTexts.matching(NSPredicate(format: "label ENDSWITH '%' AND label != '0%' AND label != '100%'")).firstMatch
        XCTAssertTrue(part.waitForExistence(timeout: 8), "shows how far it is")
        XCTAssertTrue(app.staticTexts["Almost ready"].waitForExistence(timeout: 20)); XCTAssertFalse(el("stopLoading").exists && el("stopLoading").isHittable, "too late to stop"); shot("almost-ready")
        see("pad.a", 25)
        XCTAssertEqual((mock("log") as? [[Any]])?.contains { $0[1] as? String == "POST /rom?name=Good%20Game 1048576" }, true)
        XCTAssertTrue(log.contains("ggb"))
        XCTAssertEqual((mock("set?x=1") as? [String: Any])?["size"] as? Int, 1048576)
    }

    func testLoadNESGame() {
        app.launch(); pick("Good NES"); see("pad.a", 25)
        XCTAssertEqual((mock("log") as? [[Any]])?.contains { $0[1] as? String == "POST /rom?name=Good%20NES 40976" }, true)
        XCTAssertTrue(log.contains("ggb"))
    }

    func testWrongFiles() {
        app.launch()
        for (name, words) in [("Color Only", "This game needs a Game Boy Color."), ("Not A Game", "This is not a Game Boy or NES game."),
                              ("Special NES", "This game uses cartridge type 5. Only types 0 to 4 work."), ("Too Big", "This game is too big. The limit is 1 MB."), ("Cut Short", "Part of this file is missing.")] {
            pick(name)
            XCTAssertTrue(app.alerts.staticTexts[words].waitForExistence(timeout: 8), words); if name == "Too Big" { shot("wrong-file") }
            app.alerts.buttons["OK"].tap()
        }
        XCTAssertFalse(log.contains { $0.hasPrefix("POST") }, "nothing may be sent")
    }

    func testUploadGoesWrong() {
        app.launch()
        mock("rom?error=No%20room%20on%20the%20board."); pick("Good Game")
        XCTAssertTrue(app.alerts.staticTexts["No room on the board."].waitForExistence(timeout: 8)); app.alerts.buttons["OK"].tap()
        mock("rom?cut=1"); pick("Good Game")
        XCTAssertTrue(app.alerts.staticTexts["The game did not arrive. Please load it again."].waitForExistence(timeout: 12)); app.alerts.buttons["OK"].tap()
        mock("rom?slow=1"); pick("Good Game"); see("stopLoading"); el("stopLoading").tap()
        XCTAssertTrue(app.alerts.staticTexts["Loading stopped. Pick a game to load it again."].waitForExistence(timeout: 5)); app.alerts.buttons["OK"].tap()
        waitFor("the board saw it break") { log.contains("(upload broke)") }
        XCTAssertFalse(log.contains("ggb"))
    }
}
