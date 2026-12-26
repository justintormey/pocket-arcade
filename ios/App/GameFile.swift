// Is this a Game Boy or NES file the board can play? Same rules and words as doom/src/gb/header.h and doom/src/nes/header.h.
import Foundation

enum GameFile {
    static let maxSize = 1_048_576

    struct Problem: Error, Equatable { let text: String }

    static func check(_ data: Data, limit: Int = maxSize) throws {
        func no(_ why: String) -> Problem { Problem(text: why) }
        let f = [UInt8](data.prefix(0x150))
        if f.starts(with: [0x50, 0x4B, 3, 4]) { throw no("This is a zip file. Tap it in Files to open it, then pick the game inside.") }
        if f.count >= 16, f.starts(with: [0x4E, 0x45, 0x53, 0x1A]) { return try checkNES(f, data.count, min(limit, maxSize)) }
        guard f.count == 0x150 else { throw no("This is not a Game Boy or NES game.") }
        let sum = f[0x134..<0x14D].reduce(UInt8(0)) { $0 &- $1 &- 1 }
        guard f[0x104...0x107].elementsEqual([0xCE, 0xED, 0x66, 0x66]), sum == f[0x14D], f[0x148] <= 8 else { throw no("This is not a Game Boy or NES game.") }
        if f[0x143] == 0xC0 { throw no("This game needs a Game Boy Color.") }
        switch f[0x147] {
        case 0...3, 5, 6, 8, 9, 0x0F...0x13, 0x19...0x1E: break
        default: throw no("This game needs a special cartridge that will not work here.")
        }
        let size = 32768 << Int(f[0x148])
        if size > limit || data.count > limit { throw tooBig(limit) }
        if data.count < size { throw no("Part of this file is missing.") }
        let builtInRam = f[0x147] == 5 || f[0x147] == 6
        if !builtInRam && (f[0x149] == 4 || f[0x149] == 5) { throw no("This game saves too much to fit here.") }
    }

    private static func checkNES(_ f: [UInt8], _ count: Int, _ limit: Int) throws {
        func no(_ why: String) -> Problem { Problem(text: why) }
        if count > limit { throw tooBig(limit) }
        let nes2 = f[7] & 0x0C == 8, tail = f[12...15].contains { $0 != 0 }, junk = !nes2 && tail     // old tools wrote their name over bytes 7 to 15
        if f[7] & 3 != 0 && !junk { throw no("This is an arcade version. Only home NES games work.") }
        if f[6] & 4 != 0 { throw no("This file has extra data added at the front, so it can't be played.") }
        let type = (junk ? 0 : Int(f[7] & 0xF0)) | Int(f[6] >> 4) | (nes2 ? Int(f[8] & 15) << 8 : 0)
        if type > 4 { throw no("This game uses cartridge type \(type). Only types 0 to 4 work.") }
        func ram(_ x: UInt8) -> Int { x == 0 ? 0 : 64 << Int(x) }
        if type == 1 && (nes2 ? ram(f[10] & 15) + ram(f[10] >> 4) > 8192 : !tail && f[8] > 1) { throw no("This game saves too much to fit here.") }
        let program = (Int(f[4]) | (nes2 ? Int(f[9] & 15) << 8 : 0)) * 16384, pictures = (Int(f[5]) | (nes2 ? Int(f[9] >> 4) << 8 : 0)) * 8192
        if program == 0 { throw no("This file is damaged: it has no game in it.") }
        if 16 + program + pictures > count { throw no("Part of this file is missing.") }
    }

    static func tooBig(_ limit: Int) -> Problem { Problem(text: "This game is too big. The limit is \(limit / 1_048_576) MB.") }

    /// Reads a file picked in Files. The size is looked at first, so a huge file is never read.
    static func read(_ url: URL, limit: Int) throws -> Data {
        let open = url.startAccessingSecurityScopedResource()
        defer { if open { url.stopAccessingSecurityScopedResource() } }
        var result: Result<Data, Error> = .failure(Problem(text: "This file could not be opened."))
        var coordError: NSError?
        NSFileCoordinator().coordinate(readingItemAt: url, options: .withoutChanges, error: &coordError) { u in
            result = Result {
                if let n = try u.resourceValues(forKeys: [.fileSizeKey]).fileSize, n > limit { throw tooBig(limit) }
                return try Data(contentsOf: u)
            }
        }
        do { return try result.get() }
        catch let p as Problem { throw p }
        catch { throw Problem(text: "This file could not be opened.") }
    }
}
