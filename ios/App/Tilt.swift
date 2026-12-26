// Phone tilt from gravity: -100 (left side down) to 100 (right side down).
import CoreMotion
import Observation
import UIKit

enum TiltMath {
    static let full = 30.0   // degrees for a full push

    /// Degrees the screen's right edge points down. x, y: gravity in the phone's own axes (right, top).
    static func angle(x: Double, y: Double, _ o: UIInterfaceOrientation) -> Double {
        let toRight: Double
        switch o {
        case .landscapeRight: toRight = -y       // top of the phone points left
        case .landscapeLeft: toRight = y         // top of the phone points right
        case .portraitUpsideDown: toRight = -x
        default: toRight = x
        }
        return asin(max(-1, min(1, toRight))) * 180 / .pi
    }

    static func value(angle: Double, zero: Double) -> Int {
        Int((max(-1, min(1, (angle - zero) / full)) * 100).rounded())
    }
}

@MainActor @Observable final class Tilt {
    private(set) var on = false
    private(set) var value = 0
    @ObservationIgnored var changed: (Int) -> Void = { _ in }
    @ObservationIgnored private let motion = CMMotionManager()
    @ObservationIgnored private var zero: Double?
    @ObservationIgnored private var fake: Timer?
    @ObservationIgnored private let fakeGravity: [Double]? =     // "-gravity 0.3,0" stands in for the sensor in the simulator
        UserDefaults.standard.string(forKey: "gravity")?.split(separator: ",").compactMap { Double($0) }

    var available: Bool { motion.isDeviceMotionAvailable || fakeGravity?.count == 2 }

    func set(_ on: Bool) {
        self.on = on
        zero = nil; value = 0
        OrientationLock.shared.locked = on       // the screen must not turn while the phone is being tilted
        on ? resume() : rest()
    }

    func center() { zero = nil }

    func resume() {
        guard on, available else { return }
        if let g = fakeGravity {
            fake?.invalidate()
            zero = zero ?? 0
            fake = .scheduledTimer(withTimeInterval: 1 / 30, repeats: true) { [weak self] _ in
                MainActor.assumeIsolated { self?.sample(x: g[0], y: g[1]) }
            }
            return
        }
        motion.deviceMotionUpdateInterval = 1 / 30
        motion.startDeviceMotionUpdates(to: .main) { [weak self] m, _ in
            guard let g = m?.gravity else { return }
            MainActor.assumeIsolated { self?.sample(x: g.x, y: g.y) }
        }
    }

    func rest() { motion.stopDeviceMotionUpdates(); fake?.invalidate(); fake = nil }

    func sample(x: Double, y: Double) {
        guard on else { return }                     // one more can be on its way when tilt is turned off
        let a = TiltMath.angle(x: x, y: y, OrientationLock.shared.current)
        if zero == nil { zero = a }
        value = TiltMath.value(angle: a, zero: zero!)
        changed(value)
    }
}
