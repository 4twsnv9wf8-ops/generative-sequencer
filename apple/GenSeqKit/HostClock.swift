import Darwin

/// Host time: Mach absolute time, as nanoseconds and as Core MIDI timestamps.
public enum HostClock {
    private static let timebase: mach_timebase_info_data_t = {
        var tb = mach_timebase_info_data_t()
        mach_timebase_info(&tb)
        return tb
    }()

    @inline(__always) public static var nowTicks: UInt64 { mach_absolute_time() }
    @inline(__always) public static var nowNs: UInt64 { ns(fromTicks: mach_absolute_time()) }

    @inline(__always) public static func ns(fromTicks t: UInt64) -> UInt64 {
        timebase.numer == timebase.denom ? t : t &* UInt64(timebase.numer) / UInt64(timebase.denom)
    }
    @inline(__always) public static func ticks(fromNs ns: UInt64) -> UInt64 {
        timebase.numer == timebase.denom ? ns : ns &* UInt64(timebase.denom) / UInt64(timebase.numer)
    }

    /// Asks the scheduler to treat the calling thread as real-time: `period` between wake-ups, of which
    /// `computation` is needed, within `constraint`. Returns false if the request was refused.
    @discardableResult
    public static func makeRealtime(periodNs: UInt64, computationNs: UInt64, constraintNs: UInt64) -> Bool {
        var policy = thread_time_constraint_policy_data_t(
            period: UInt32(ticks(fromNs: periodNs)),
            computation: UInt32(ticks(fromNs: computationNs)),
            constraint: UInt32(ticks(fromNs: constraintNs)),
            preemptible: 1)
        let count = mach_msg_type_number_t(MemoryLayout<thread_time_constraint_policy_data_t>.size / MemoryLayout<integer_t>.size)
        let r = withUnsafeMutablePointer(to: &policy) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                thread_policy_set(pthread_mach_thread_np(pthread_self()), thread_policy_flavor_t(THREAD_TIME_CONSTRAINT_POLICY), $0, count)
            }
        }
        return r == KERN_SUCCESS
    }
}
