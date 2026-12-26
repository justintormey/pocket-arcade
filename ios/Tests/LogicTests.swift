import Network
import XCTest
@testable import PocketArcade

extension PadLayout {
    /// Fingers that came down at these points.
    func mask(_ points: [CGPoint]) -> UInt16 { mask(points.map { moved(nil, to: $0) }) }
    /// One finger that came down at a and is now at b.
    func slide(_ a: CGPoint, _ b: CGPoint) -> UInt16 { mask([moved(moved(nil, to: a), to: b)]) }
}

final class LogicTests: XCTestCase {
    // Pad area of an iPhone SE and a Pro Max, lying down and standing up.
    let sizes = [CGSize(width: 639, height: 295), CGSize(width: 347, height: 480), CGSize(width: 804, height: 330), CGSize(width: 412, height: 720)]

    func point(_ l: PadLayout, _ degrees: Double, _ part: Double) -> CGPoint {   // 0 = right, 90 = down
        let c = l.disc.rect.center, r = l.disc.rect.width / 2 * part
        return CGPoint(x: c.x + cos(degrees * .pi / 180) * r, y: c.y + sin(degrees * .pi / 180) * r)
    }

    func testEveryButtonGivesItsOwnBitAndNothingOverlaps() {
        for size in sizes { for doom in [false, true] {
            let l = PadLayout(size: size, doom: doom)
            for z in l.zones {
                XCTAssertTrue(CGRect(origin: .zero, size: size).insetBy(dx: -0.5, dy: -0.5).contains(z.rect), "\(z.id) is off the screen at \(size): \(z.rect)")
                XCTAssertGreaterThanOrEqual(min(z.rect.width, z.rect.height), 48, "\(z.id) is small at \(size)")
                if !z.isDisc { XCTAssertEqual(l.mask([z.rect.center]), z.bits, z.id) }
                for o in l.zones where o.id != z.id { XCTAssertFalse(o.rect.insetBy(dx: 1, dy: 1).intersects(z.rect), "\(z.id) over \(o.id) at \(size)") }
            }
        } }
    }

    func testBitsMatchTheContract() {
        let pad = Dictionary(uniqueKeysWithValues: PadLayout(size: sizes[0], doom: false).zones.map { ($0.id, $0.bits) })
        XCTAssertEqual(pad, ["dpad": 0, "a": 1, "b": 2, "select": 4, "start": 8])
        let doom = Dictionary(uniqueKeysWithValues: PadLayout(size: sizes[0], doom: true).zones.map { ($0.id, $0.bits) })
        XCTAssertEqual(doom, ["stick": 0, "open": 1, "fire": 2, "stepLeft": 4, "stepRight": 8, "gun": 9, "menu": 0x100, "map": 0x200])
    }

    func testEightDirections() {
        let pad = PadLayout(size: sizes[0], doom: false), doom = PadLayout(size: sizes[0], doom: true)
        let padBits: [UInt16] = [16, 16 | 128, 128, 128 | 32, 32, 32 | 64, 64, 64 | 16]
        let doomBits: [UInt16] = [0x80, 0xA0, 0x20, 0x60, 0x40, 0x50, 0x10, 0x90]
        for i in 0..<8 {
            XCTAssertEqual(pad.mask([point(pad, Double(i) * 45, 0.7)]), padBits[i])
            XCTAssertEqual(doom.mask([point(doom, Double(i) * 45, 0.7)]), doomBits[i])
        }
        XCTAssertEqual(pad.mask([point(pad, 205, 0.7)]), 32, "a bit off straight is still straight")
        XCTAssertEqual(pad.mask([point(pad, 90, 0.1)]), 0, "the middle does nothing")
    }

    func testFingersAddUpAndSlidingOffLetsGo() {
        let l = PadLayout(size: sizes[0], doom: false), a = l.zones[1].rect.center
        XCTAssertEqual(l.mask([point(l, 180, 0.7), a]), 32 | 1)
        XCTAssertEqual(l.mask([a]), 1)
        XCTAssertEqual(l.mask([CGPoint]()), 0)
        XCTAssertEqual(l.mask([CGPoint(x: l.disc.rect.midX, y: l.disc.rect.midY + l.disc.rect.width)]), 0)
    }

    func testAFingerKeepsToWhatItTouchedFirst() {
        for size in sizes { for doom in [false, true] {
            let l = PadLayout(size: size, doom: doom), start = point(l, 270, 0.7), all: UInt16 = 0xF0       // the four directions, in both
            for x in stride(from: 0, through: size.width, by: 4) { for y in stride(from: 0, through: size.height, by: 4) {
                let p = CGPoint(x: x, y: y), m = l.slide(start, p)
                if m & ~all != 0 { XCTFail("steering to \(p) pressed \(m) at \(size)"); return }
            } }
            for z in l.zones where !z.isDisc { XCTAssertEqual(l.slide(z.rect.center, start), 0, "\(z.id) must not steer") }
        } }
        let l = PadLayout(size: sizes[1], doom: true), top = CGPoint(x: l.disc.rect.midX, y: l.disc.rect.minY - 6)
        XCTAssertEqual(l.slide(point(l, 270, 0.7), top), DoomBit.up, "a thumb pushed a little past the top still walks")
        let p = PadLayout(size: sizes[1], doom: false), low = CGPoint(x: p.disc.rect.midX, y: p.disc.rect.maxY + 14)
        XCTAssertEqual(p.slide(point(p, 90, 0.7), low), PadBit.down)
        XCTAssertEqual(p.slide(p.zones[1].rect.center, p.zones[2].rect.center), PadBit.b, "a thumb can roll from A to B")
    }

    func testOpenWhileSteppingRightIsNotGun() {
        let l = PadLayout(size: sizes[0], doom: true)
        func c(_ id: String) -> CGPoint { l.zones.first { $0.id == id }!.rect.center }
        XCTAssertEqual(l.mask([c("open"), c("stepRight")]), DoomBit.use)
        XCTAssertEqual(l.mask([c("open"), c("stepLeft")]), DoomBit.use | DoomBit.stepLeft)
        XCTAssertEqual(l.mask([c("gun"), c("fire")]), DoomBit.gun | DoomBit.fire)
        XCTAssertEqual(l.mask([c("gun"), c("stepRight")]), DoomBit.gun)
    }

    func testAPushToTheSideNeverDropsThePiece() {
        let bricks = PadLayout(size: sizes[1], doom: false, bricks: true)
        for a in 0..<360 {
            let m = bricks.mask([point(bricks, Double(a), 0.7)])
            XCTAssertFalse(m & PadBit.up != 0 && m & (PadBit.left | PadBit.right) != 0, "\(a) degrees sends \(m)")
        }
        XCTAssertEqual(bricks.mask([point(bricks, 215, 0.7)]), PadBit.left)
        XCTAssertEqual(bricks.mask([point(bricks, 270, 0.7)]), PadBit.up)
        XCTAssertEqual(bricks.mask([point(bricks, 135, 0.7)]), PadBit.left | PadBit.down)
    }

    // ---------- Staying connected ----------
    func testWhenToJoinTheWifi() {
        XCTAssertTrue(Board.shouldJoin(near: false, fails: 1))
        XCTAssertFalse(Board.shouldJoin(near: true, fails: 1), "the board may just be starting again")
        XCTAssertTrue(Board.shouldJoin(near: true, fails: 2), "a home network with the board's addresses")
    }

    @MainActor func testNoAnswerIsLostAtOnceButNoNetworkYetIsNot() {
        let nobody = BoardAddress(host: "127.0.0.1", port: 9, direct: true)
        let refused = expectation(description: "refused"), waits = expectation(description: "must wait")
        refused.assertForOverFulfill = false; waits.isInverted = true
        let a = Socket(nobody); a.closed = { refused.fulfill() }
        let p = nobody.parameters; p.requiredInterfaceType = .cellular        // never there in the simulator: like Wi-Fi before its address
        let b = Socket(nobody, p); b.closed = { waits.fulfill() }
        wait(for: [refused, waits], timeout: 2)
        a.cancel(); b.cancel()
    }

    // ---------- Game files ----------
    func testLongNamesFitTheBoard() {
        XCTAssertEqual(Upload.path("Good Game"), "/rom?name=Good%20Game")
        for name in [String(repeating: "\u{30DD}", count: 200), String(repeating: "\u{1F468}\u{200D}\u{1F469}\u{200D}\u{1F467}", count: 50), String(repeating: "a", count: 900)] {
            XCTAssertLessThan(Upload.path(name).utf8.count, 512)
        }
    }

    func rom(size: UInt8 = 0, cart: UInt8 = 0, ram: UInt8 = 0, color: UInt8 = 0, length: Int? = nil) -> Data {
        var d = [UInt8](repeating: 0, count: length ?? 32768 << Int(size))
        d.replaceSubrange(0x104..<0x108, with: [0xCE, 0xED, 0x66, 0x66])
        d[0x134] = 65; d[0x143] = color; d[0x147] = cart; d[0x148] = size; d[0x149] = ram
        d[0x14D] = d[0x134..<0x14D].reduce(UInt8(0)) { $0 &- $1 &- 1 }
        return Data(d)
    }
    func problem(_ d: Data) -> String? {
        do { try GameFile.check(d); return nil } catch { return (error as? GameFile.Problem)?.text }
    }

    func testGoodFiles() {
        for cart in [0, 1, 3, 5, 6, 0x13, 0x1B, 0x1E] as [UInt8] { XCTAssertNil(problem(rom(cart: cart))) }
        XCTAssertNil(problem(rom(size: 5, cart: 3, ram: 3)))      // exactly 1 MB
        XCTAssertNil(problem(rom(color: 0x80)))                   // plays on both
    }

    func nes(_ h: [Int: UInt8] = [:], program: Int = 2, pictures: Int = 1, cut: Int = 0) -> Data {
        var d = [UInt8](repeating: 0, count: 16 + program * 16384 + pictures * 8192 - cut)
        d.replaceSubrange(0..<6, with: [0x4E, 0x45, 0x53, 0x1A, UInt8(program), UInt8(pictures)])
        for (at, v) in h { d[at] = v }
        return Data(d)
    }

    func testNESFiles() {
        for type in 0...4 as ClosedRange<UInt8> { XCTAssertNil(problem(nes([6: type << 4 | 2]))) }
        XCTAssertNil(problem(nes([6: 0x10, 7: 0x44, 12: 0x44, 15: 0x65])), "a name written over the header")
        XCTAssertEqual(problem(nes([6: 0x50])), "This game uses cartridge type 5. Only types 0 to 4 work.")
        XCTAssertEqual(problem(nes([6: 0x10, 7: 0x40])), "This game uses cartridge type 65. Only types 0 to 4 work.")
        XCTAssertEqual(problem(nes([7: 8, 8: 1])), "This game uses cartridge type 256. Only types 0 to 4 work.")
        XCTAssertEqual(problem(nes([7: 1])), "This is an arcade version. Only home NES games work.")
        XCTAssertEqual(problem(nes([7: 9, 13: 2, 15: 4])), "This is an arcade version. Only home NES games work.")
        for big in [[6: 0x10, 8: 4], [6: 0x10, 7: 8, 10: 0x77], [6: 0x10, 7: 8, 10: 0x90]] as [[Int: UInt8]] {
            XCTAssertEqual(problem(nes(big)), "This game saves too much to fit here.")
        }
        XCTAssertNil(problem(nes([6: 0x10, 7: 8, 10: 0x70])))
        XCTAssertEqual(problem(nes([6: 4])), "This file has extra data added at the front, so it can't be played.")
        XCTAssertEqual(problem(nes([4: 0])), "This file is damaged: it has no game in it.")
        XCTAssertEqual(problem(nes(cut: 1)), "Part of this file is missing.")
        XCTAssertEqual(problem(nes(program: 64, pictures: 1)), "This game is too big. The limit is 1 MB.")
    }

    func testWrongFiles() {
        XCTAssertEqual(problem(Data("hello".utf8)), "This is not a Game Boy or NES game.")
        var bad = rom(); bad[0x134] = 66
        XCTAssertEqual(problem(bad), "This is not a Game Boy or NES game.")
        XCTAssertEqual(problem(rom(color: 0xC0)), "This game needs a Game Boy Color.")
        XCTAssertEqual(problem(rom(cart: 0xFC)), "This game needs a special cartridge that will not work here.")
        XCTAssertEqual(problem(rom(size: 6)), "This game is too big. The limit is 1 MB.")
        XCTAssertEqual(problem(rom(size: 2, length: 40000)), "Part of this file is missing.")
        XCTAssertEqual(problem(rom(cart: 0x1B, ram: 4)), "This game saves too much to fit here.")
        XCTAssertEqual(problem(Data([0x50, 0x4B, 3, 4] + [UInt8](repeating: 0, count: 999)))?.contains("zip"), true)
    }

    // ---------- Tilt ----------
    func testTiltIsRightEveryWayUp() {
        let s = sin(15 * Double.pi / 180)         // right edge 15 degrees down
        XCTAssertEqual(TiltMath.angle(x: s, y: -0.9, .portrait), 15, accuracy: 0.01)
        XCTAssertEqual(TiltMath.angle(x: 0.9, y: s, .landscapeLeft), 15, accuracy: 0.01)     // top of the phone to the right
        XCTAssertEqual(TiltMath.angle(x: -0.9, y: -s, .landscapeRight), 15, accuracy: 0.01)  // top of the phone to the left
        XCTAssertEqual(TiltMath.value(angle: 15, zero: 0), 50)
        XCTAssertEqual(TiltMath.value(angle: 15, zero: 15), 0)
        XCTAssertEqual(TiltMath.value(angle: -80, zero: 0), -100)
        XCTAssertEqual(TiltMath.value(angle: 80, zero: 0), 100)
        XCTAssertFalse(TiltMath.angle(x: 1.0001, y: 0, .portrait).isNaN)
    }

    @MainActor func testNothingComesAfterTiltIsOff() {
        let t = Tilt(); var got: [Int] = []
        t.changed = { got.append($0) }
        t.set(true); t.sample(x: 0.2, y: 0); XCTAssertEqual(got.count, 1)
        t.set(false); t.sample(x: 0.2, y: 0); XCTAssertEqual(got.count, 1, "a late one would steer again")
    }

    // ---------- Board answers ----------
    func testReplies() {
        let s = BoardState(Data(#"{"v":"0.2.0","game":"bricks","state":"over","score":12,"best":99,"level":3,"lines":21,"rom":"X","romMax":1048576,"err":""}"#.utf8))
        XCTAssertEqual(s?.game, "bricks"); XCTAssertEqual(s?.state, "over"); XCTAssertEqual(s?.best, 99); XCTAssertEqual(s?.lines, 21)
        XCTAssertNil(BoardState(Data("k".utf8)))
        XCTAssertNil(Upload.parse(Data("HTTP/1.1 200 OK\r\n\r\n{\"ok\":tr".utf8)))
        XCTAssertEqual(Upload.parse(Data("HTTP/1.1 200 OK\r\n\r\n{\"ok\":true,\"rom\":\"X\"}".utf8))?.ok, true)
        XCTAssertEqual(Upload.parse(Data("HTTP/1.1 400 Bad\r\n\r\n{\"ok\":false,\"err\":\"No room\"}".utf8))?.err, "No room")
    }

    /// iOS may never answer a join. The app must still connect once it has the board's address.
    @MainActor func testConnectsThoughIOSNeverAnswersTheJoin() async throws {
        var near = false
        let b = Board(address: BoardAddress(host: "127.0.0.1", port: 9, direct: false), joinLimit: 1000, nearby: { near }, askToJoin: { _ in })
        b.wake(); near = true
        defer { b.sleep() }
        for _ in 0..<150 where b.link == .looking { try await Task.sleep(for: .milliseconds(100)) }
        XCTAssertEqual(b.link, .noAnswer, "it tried, and nobody was there")
    }

    @MainActor func testStopsWaitingWhenIOSNeverAnswersTheJoin() async throws {
        var asked = 0
        let b = Board(address: BoardAddress(host: "127.0.0.1", port: 9, direct: false), joinLimit: 1, nearby: { false }, askToJoin: { _ in asked += 1 })
        b.wake()
        defer { b.sleep() }
        for _ in 0..<150 where b.link == .looking { try await Task.sleep(for: .milliseconds(100)) }
        XCTAssertEqual(b.link, .notFound)
        XCTAssertEqual(asked, 1, "a second question on top of the first helps nobody")
    }
}
