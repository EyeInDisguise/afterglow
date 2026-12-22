// How loud Spotify is right now, in 32 bands from bass to treble, 60 times a second. It
// listens to Spotify alone (a Core Audio process tap), records nothing, and runs only
// while a player is open. macOS asks for permission the first time.
import Accelerate
import AppKit
import CoreAudio

final class Sound {
    private static let bands = 32, size = 2048

    private var tap = AudioObjectID(kAudioObjectUnknown)
    private var device = AudioObjectID(kAudioObjectUnknown)
    private var callback: AudioDeviceIOProcID?
    private var timer: DispatchSourceTimer?

    private let lock = NSLock()  // the audio thread fills the ring, the main thread reads it
    private var ring = [Float](repeating: 0, count: size), head = 0, sampleRate = 48000.0

    private let fft = vDSP.FFT(log2n: 11, radix: .radix2, ofType: DSPSplitComplex.self)!
    private let window = vDSP.window(ofType: Float.self, usingSequence: .hanningDenormalized, count: size, isHalfWindow: false)
    private var levels = [Float](repeating: 0, count: bands), loudest: Float = 0.02
    private var silentFrames = 0, testTime = 0.0

    func run(_ wanted: Bool) {
        guard wanted != (timer != nil) else { return }
        guard wanted else {
            timer?.cancel()
            timer = nil
            close()
            levels = levels.map { _ in 0 }
            return tell()
        }
        silentFrames = 0
        if !isTest { open() }
        let t = DispatchSource.makeTimerSource(queue: .main)
        t.schedule(deadline: .now(), repeating: .milliseconds(16), leeway: .milliseconds(2))
        t.setEventHandler { [weak self] in self?.tick() }
        t.resume()
        timer = t
    }

    // ---- listening
    private func open() {
        let processes = spotifyProcesses()
        guard !processes.isEmpty else { return }
        let description = CATapDescription(stereoMixdownOfProcesses: processes)
        description.uuid = UUID()
        description.name = "Afterglow"
        description.isPrivate = true
        description.muteBehavior = .unmuted
        guard AudioHardwareCreateProcessTap(description, &tap) == noErr else { return }
        var format = AudioStreamBasicDescription()
        if read(tap, kAudioTapPropertyFormat, &format), format.mSampleRate > 0 { sampleRate = format.mSampleRate }

        // A tap can only be heard through a device, so this makes a private one around it.
        let settings: [String: Any] = [
            kAudioAggregateDeviceNameKey: "Afterglow",
            kAudioAggregateDeviceUIDKey: UUID().uuidString,
            kAudioAggregateDeviceIsPrivateKey: true,
            kAudioAggregateDeviceIsStackedKey: false,
            kAudioAggregateDeviceTapAutoStartKey: true,
            kAudioAggregateDeviceTapListKey: [[kAudioSubTapUIDKey: description.uuid.uuidString, kAudioSubTapDriftCompensationKey: true]],
        ]
        guard AudioHardwareCreateAggregateDevice(settings as CFDictionary, &device) == noErr else { return close() }
        let status = AudioDeviceCreateIOProcIDWithBlock(&callback, device, nil) { [weak self] _, input, _, _, _ in self?.hear(input) }
        if status != noErr || AudioDeviceStart(device, callback) != noErr { close() }
    }

    private func close() {
        if device != kAudioObjectUnknown {
            if let callback {
                AudioDeviceStop(device, callback)
                AudioDeviceDestroyIOProcID(device, callback)
            }
            AudioHardwareDestroyAggregateDevice(device)
        }
        if tap != kAudioObjectUnknown { AudioHardwareDestroyProcessTap(tap) }
        callback = nil
        device = AudioObjectID(kAudioObjectUnknown)
        tap = AudioObjectID(kAudioObjectUnknown)
    }

    private func address(_ selector: AudioObjectPropertySelector) -> AudioObjectPropertyAddress {
        AudioObjectPropertyAddress(mSelector: selector, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    }

    private func read<T>(_ object: AudioObjectID, _ selector: AudioObjectPropertySelector, _ value: inout T) -> Bool {
        var a = address(selector), size = UInt32(MemoryLayout<T>.size)
        return withUnsafeMutablePointer(to: &value) { AudioObjectGetPropertyData(object, &a, 0, nil, &size, $0) } == noErr
    }

    /// The sound comes from one of Spotify's helper processes, not from the app itself.
    private func spotifyProcesses() -> [AudioObjectID] {
        let system = AudioObjectID(kAudioObjectSystemObject)
        var a = address(kAudioHardwarePropertyProcessObjectList), size: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(system, &a, 0, nil, &size) == noErr, size > 0 else { return [] }
        var all = [AudioObjectID](repeating: 0, count: Int(size) / MemoryLayout<AudioObjectID>.size)
        guard AudioObjectGetPropertyData(system, &a, 0, nil, &size, &all) == noErr else { return [] }
        return all.filter { process in
            var name = "" as CFString
            return read(process, kAudioProcessPropertyBundleID, &name) && (name as String).hasPrefix("com.spotify.client")
        }
    }

    private func hear(_ list: UnsafePointer<AudioBufferList>) {
        let buffer = list.pointee.mBuffers
        guard let samples = buffer.mData?.assumingMemoryBound(to: Float.self), buffer.mNumberChannels > 0 else { return }
        let channels = Int(buffer.mNumberChannels), frames = Int(buffer.mDataByteSize) / MemoryLayout<Float>.size / channels
        lock.lock()
        for i in 0..<frames {
            ring[head] = channels > 1 ? (samples[i * channels] + samples[i * channels + 1]) / 2 : samples[i]
            head = (head + 1) % Self.size
        }
        lock.unlock()
    }

    // ---- 60 times a second
    private func tick() {
        if isTest { return pretend() }
        lock.lock()
        let samples = Array(ring[head...] + ring[..<head])
        lock.unlock()
        noticeSilence(samples.allSatisfy { $0 == 0 })
        let now = bandLevels(of: spectrum(of: samples))
        loudest = max(now.max()!, loudest * 0.9985, 0.004)  // follows the loudness of the song
        for k in 0..<Self.bands {
            let v = pow(min(now[k] / loudest, 1), 0.62)
            levels[k] = v > levels[k] ? levels[k] + (v - levels[k]) * 0.65 : max(v, levels[k] * 0.90)
        }
        tell()
    }

    /// Nothing at all for five seconds: no permission, or Spotify has started a new process.
    private func noticeSilence(_ silent: Bool) {
        if silent {
            silentFrames += 1
            if silentFrames == 300 { Hub.shared.tell("deaf\t1") }
            if silentFrames % 600 == 599 {
                close()
                open()
            }
        } else {
            if silentFrames >= 300 { Hub.shared.tell("deaf\t0") }
            silentFrames = 0
        }
    }

    private func spectrum(of samples: [Float]) -> [Float] {
        let half = Self.size / 2, windowed = vDSP.multiply(samples, window)
        var real = [Float](repeating: 0, count: half), imaginary = real, magnitudes = real
        real.withUnsafeMutableBufferPointer { r in
            imaginary.withUnsafeMutableBufferPointer { i in
                var split = DSPSplitComplex(realp: r.baseAddress!, imagp: i.baseAddress!)
                windowed.withUnsafeBytes { vDSP_ctoz($0.bindMemory(to: DSPComplex.self).baseAddress!, 2, &split, 1, vDSP_Length(half)) }
                fft.forward(input: split, output: &split)
                vDSP_zvabs(&split, 1, &magnitudes, 1, vDSP_Length(half))
            }
        }
        return magnitudes
    }

    /// Equal steps for the ear, from 45 Hz to 14 kHz.
    private func bandLevels(of spectrum: [Float]) -> [Float] {
        func bin(_ band: Int) -> Double { 45 * pow(14000 / 45, Double(band) / Double(Self.bands)) * Double(Self.size) / sampleRate }
        return (0..<Self.bands).map { k in
            let from = max(1, Int(bin(k))), to = min(spectrum.count - 1, max(from + 1, Int(bin(k + 1).rounded(.up))))
            return spectrum[from..<to].max()! / Float(Self.size) * 2 * pow(1.075, Float(k))  // treble is weaker by nature
        }
    }

    private func tell() {
        Hub.shared.tellListeners("sound\t" + levels.map { String(format: "%02x", Int(max(0, min(1, $0)) * 255)) }.joined())
    }

    /// For tests: a made-up beat, two a second.
    private func pretend() {
        testTime += 1 / 60.0
        let beat = Float(exp(-testTime.truncatingRemainder(dividingBy: 0.5) * 7))
        for k in 0..<Self.bands {
            let x = Float(k) / Float(Self.bands - 1), wave = 0.5 + 0.5 * sin(Float(testTime) * (1.3 + x * 5) + Float(k) * 1.7)
            levels[k] = min(1, beat * exp(-x * 4) + 0.35 * wave * (1 - 0.5 * x))
        }
        tell()
    }
}
