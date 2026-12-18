// Discrete-event simulator: one policy over one shared, read-only trace.
//
// Event order at equal timestamps (plan section "Simulation core"):
//   1 capacity changes  2 finishes  3 arrivals (trace order)
//   4 retry-ready and pending timeouts
//   5 actual/predicted expiry and urgent promotion
//   6 dispatch, then drain the protected pending queue; 5-6 repeat until
//     nothing changes at this time.
// Expiry and promotion run only in phase 5 (docs/DECISIONS.md, P2).
//
// Every original arrival ends in exactly one Outcome or is still in flight:
//   offered == sum(outcomes) + pending + ready + running + retryWait
// check_conservation() verifies this per class, for counts and values.
#ifndef SURGEQ_SIM_SIMULATOR_HPP
#define SURGEQ_SIM_SIMULATOR_HPP

#include <cstdint>

#include "surgeq/buffer.hpp"
#include "surgeq/ds/hash_map.hpp"
#include "surgeq/ds/index_list.hpp"
#include "surgeq/ds/indexed_heap.hpp"
#include "surgeq/ds/log_histogram.hpp"
#include "surgeq/ds/monotonic_window.hpp"
#include "surgeq/ds/ring_buffer.hpp"
#include "surgeq/ds/slab.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/sim/scenario.hpp"
#include "surgeq/sim/trace.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace sim {

enum class Outcome : std::uint8_t {
    None = 0,           // still in flight
    OnTime,             // finished by the deadline (equality counts)
    Late,               // finished after the deadline: zero value
    ShedIncoming,       // queue full, the arriving job was dropped
    ShedResident,       // queue full, SurgeQ evicted a lower-ranked queued job
    ExpiredActual,      // deadline passed while queued
    ExpiredPredicted,   // SurgeQ: estimate says it can no longer finish in time
    RejectedAdmission,  // SurgeQ: backlog estimate says it would be late
    RejectedProducer,   // protected job, queue and pending buffer both full
    Coalesced,          // replaced by a newer job with the same key
    Duplicate,          // re-send of an id already accepted
    DeadLetter,         // failed and out of retries (or no time/room to retry)
    ProducerTimeout,    // protected job waited too long in the pending buffer
};
constexpr std::uint32_t kOutcomeCount = 13;
const char* outcome_name(Outcome o);

enum class JobState : std::uint8_t { Free = 0, Pending, Ready, Running, RetryWait, Done };

struct ClassMetrics {
    std::uint64_t offered;
    std::uint64_t offeredValue;
    std::uint64_t outcomes[kOutcomeCount];
    std::uint64_t outcomeValue[kOutcomeCount];
    std::uint64_t inFlight[6];  // indexed by JobState (Pending..RetryWait used)
    std::uint64_t inFlightValue;
    std::uint64_t attemptsStarted;
    std::uint64_t waitedTooLong;  // left the queue after waiting > waitTarget
    std::int64_t maxWaitMs;
};

struct Metrics {
    ClassMetrics total;
    ClassMetrics perClass[kMaxClasses];
    std::uint64_t busyWorkerMs;
    std::uint64_t availableWorkerMs;
    std::uint64_t evictions;
    std::uint64_t promotions;
    std::uint32_t maxQueueDepth;
};

// Derived headline numbers (integers: per-million ratios).
struct Summary {
    std::uint64_t valueDeliveredPpm;     // on-time value / eligible offered value (D5)
    std::uint64_t eligibleOfferedValue;  // offered minus duplicate and coalesced value
    std::uint64_t onTimeValue;
    std::uint64_t deadlineHitPpm;        // on-time jobs / eligible offered jobs
    std::uint64_t utilizationPpm;
    std::uint64_t latencyP50, latencyP95, latencyP99;  // ms, approximate upper edges
    bool hasLatency;
};

// One line of the recent-event log (for the inspector and the UI feed).
enum class LogKind : std::uint8_t { Dispatch = 1, Retry = 2, Terminal = 3, Promote = 4, Pending = 5, Capacity = 6 };
struct LogRecord {
    std::int64_t time;
    std::uint32_t id;      // trace index (or worker count for Capacity)
    LogKind kind;
    Outcome outcome;       // for Terminal
    std::uint8_t attempt;
    std::uint8_t worker;   // for Dispatch
};

// One point per 100 ms of virtual time, for charts.
struct SeriesPoint {
    std::int64_t time;
    std::uint32_t queueDepth;
    std::uint32_t pending;
    std::uint32_t busyWorkers;
    std::uint32_t enabledWorkers;
    std::uint64_t onTimeValue;
    std::uint64_t eligibleOfferedValue;
};

struct WorkerView {
    std::uint8_t busy;
    std::uint8_t enabled;   // accepts new work
    std::uint8_t draining;  // busy but will turn off when done
    std::uint32_t jobId;    // trace index when busy
    std::int64_t startMs;
    std::int64_t finishMs;
};

class Simulator {
public:
    static constexpr std::uint32_t kLogCapacity = 4096;
    static constexpr std::int64_t kSeriesStepMs = 100;
    static constexpr std::int64_t kDepthWindowMs = 1000;

    Simulator() = default;
    Simulator(const Simulator&) = delete;
    Simulator& operator=(const Simulator&) = delete;

    // trace must outlive the simulator. Scenario must be validated.
    Status init(const Scenario& s, const Trace* trace, Policy policy);

    // Processes every timestamp <= target (clamped to the horizon).
    Status step_to(std::int64_t target);
    Status run_to_end() { return step_to(scenario_.horizonMs); }

    std::int64_t now() const { return now_; }
    bool finished() const { return now_ >= scenario_.horizonMs; }
    Policy policy() const { return policy_; }
    const Scenario& scenario() const { return scenario_; }

    const Metrics& metrics() const { return metrics_; }
    Summary summary() const;
    const ds::LogHistogram& latency() const { return latency_; }
    bool check_conservation() const;
    std::uint64_t event_hash() const { return eventHash_.value(); }
    // Hash of event hash + final counters: the parity value for golden tests.
    std::uint64_t result_hash() const;

    // Per-arrival results (for the inspector).
    Outcome outcome_of(std::uint32_t id) const { return static_cast<Outcome>(outcome_[id]); }
    std::int64_t end_time_of(std::uint32_t id) const { return endTime_[id]; }
    std::uint32_t attempts_of(std::uint32_t id) const { return attempts_[id]; }

    // Live state for the UI.
    std::uint32_t queue_depth() const { return readyCount_ + retryWaitCount_; }
    std::uint32_t ready_count() const { return readyCount_; }
    std::uint32_t pending_count() const { return pendingList_.size(); }
    std::uint32_t running_count() const { return runningCount_; }
    std::uint32_t worker_count() const { return scenario_.workers; }
    WorkerView worker(std::uint32_t w) const;
    std::uint32_t series_size() const { return seriesCount_; }
    const SeriesPoint& series_at(std::uint32_t i) const { return series_[i]; }
    std::uint32_t log_size() const { return log_.size(); }
    const LogRecord* log_at(std::uint32_t i) const { return log_.at(i); }  // 0 = oldest retained
    std::uint64_t log_total() const { return logTotal_; }

    // Ready jobs in the order the policy would serve them next (up to max),
    // without changing state. Returns the number written.
    std::uint32_t peek_order(std::uint32_t* outIds, std::uint32_t max) const;

    // Heap X-ray: the policy's main selection heap as stored (array order).
    // Returns entries written; each is (trace id, heap index of parent or -1).
    std::uint32_t heap_view(std::uint32_t* outIds, std::uint32_t max, std::uint8_t* outUrgent) const;

    // Bytes held by this simulator's buffers (for the memory budget).
    std::uint64_t memory_bytes() const;

private:
    // Lexicographic three-part key used by every index heap.
    struct Key3 {
        std::int64_t a, b, c;
    };
    struct Key3Less {
        static bool before(const Key3& x, const Key3& y) {
            if (x.a != y.a) return x.a < y.a;
            if (x.b != y.b) return x.b < y.b;
            return x.c < y.c;
        }
    };
    using Heap = ds::IndexedHeap<Key3, Key3Less>;

    struct Job {
        std::uint32_t id;  // trace index
        std::uint32_t epoch;  // bumps each time the job becomes ready (FIFO lazy entries)
        std::int64_t queuedSince;  // entered pending/ready (wait metric)
        std::int64_t promoteAt;
        std::int64_t keyK;  // SurgeQ aged-density key
        std::uint8_t state;
        std::uint8_t attempt;
        std::uint8_t urgent;
        std::uint8_t cls;
        std::uint8_t waitCounted;
        std::uint8_t pad[3];
    };

    enum EventKind : std::uint8_t { EvCapacity = 1, EvFinish = 2, EvRetryReady = 3, EvPendingTimeout = 4 };
    struct Event {
        std::uint8_t kind;
        std::uint32_t a;  // capacity index / worker
        ds::Handle job;
    };
    // Lazy FIFO entry: valid only while the slot still holds the same job
    // (generation) in the same ready episode (epoch).
    struct FifoEntry {
        std::uint32_t slot;
        std::uint32_t gen;
        std::uint32_t epoch;
    };
    bool fifo_entry_live(const FifoEntry& e) const;
    struct Worker {
        std::uint8_t busy, enabled, draining, pad;
        ds::Handle job;
        std::int64_t startMs, finishMs;
    };
    struct CoalesceKey {
        std::uint32_t cls;
        std::uint32_t key;
    };
    struct CoalesceTraits {
        static std::uint64_t hash(const CoalesceKey& k) { return mix64((static_cast<std::uint64_t>(k.cls) << 32) | k.key); }
        static bool equal(const CoalesceKey& x, const CoalesceKey& y) { return x.cls == y.cls && x.key == y.key; }
    };

    // Run loop pieces.
    void process_time(std::int64_t t);
    std::int64_t next_time() const;
    void advance_clock(std::int64_t t);
    void apply_capacity(std::uint32_t target, std::int64_t t);
    void on_finish(std::uint32_t worker, std::int64_t t);
    void on_arrival(const Arrival& a, std::int64_t t);
    void on_retry_ready(ds::Handle h, std::int64_t t);
    void on_pending_timeout(ds::Handle h, std::int64_t t);
    bool expire_and_promote(std::int64_t t);
    bool dispatch(std::int64_t t);
    bool drain_pending(std::int64_t t);
    void record_series(std::int64_t upTo);

    // Ready-set membership: every change goes through these.
    void add_ready(std::uint32_t slot, std::int64_t t);
    void remove_ready(std::uint32_t slot);
    void promote(std::uint32_t slot, std::int64_t t);
    std::uint32_t select_next();

    void terminal(std::uint32_t id, Outcome o, std::int64_t t);
    void finish_job(std::uint32_t slot, Outcome o, std::int64_t t);  // terminal + release slot
    void note_wait(Job& j, std::int64_t t);
    void set_state(Job& j, JobState s);
    void schedule(std::int64_t t, std::uint8_t phase, std::uint8_t kind, std::uint32_t a, ds::Handle job);
    void log(std::int64_t t, std::uint32_t id, LogKind k, Outcome o, std::uint8_t attempt, std::uint8_t worker);
    bool dedupe_seen(std::uint32_t dedupeId) const;
    void dedupe_mark(std::uint32_t dedupeId);
    bool surgeq_full() const { return policy_ == Policy::SurgeQ && scenario_.params.fullMode != 0; }
    std::int64_t aged_key(const Arrival& a) const;
    Job& job(std::uint32_t slot) { return jobs_[slot]; }
    const Arrival& arr(const Job& j) const { return trace_->at(j.id); }

    Scenario scenario_{};
    const Trace* trace_ = nullptr;
    Policy policy_ = Policy::Fifo;
    std::int64_t now_ = -1;
    std::int64_t clock_ = 0;  // last time busy/available integrals were updated
    std::uint32_t cursor_ = 0;  // next trace arrival
    std::uint64_t eventSeq_ = 0;

    // Job storage.
    Buffer<Job> jobs_;
    Buffer<std::uint32_t> jobGen_, jobNext_;
    ds::Slab<Job> slab_;

    // Indexes over ready jobs (slot ids).
    Buffer<Heap::Entry> hDeadlineStore_, hSelectStore_, hUrgentStore_, hPromoStore_, hPredStore_, hShedStore_;
    Buffer<std::uint32_t> hDeadlinePos_, hSelectPos_, hUrgentPos_, hPromoPos_, hPredPos_, hShedPos_;
    Heap deadlineIdx_, selectIdx_, urgentIdx_, promoIdx_, predIdx_, shedIdx_;
    Buffer<FifoEntry> fifoStore_;
    ds::RingBuffer<FifoEntry> fifo_;

    // Events.
    Buffer<Event> events_;
    Buffer<std::uint32_t> eventGen_, eventNext_;
    ds::Slab<Event> eventSlab_;
    Buffer<Heap::Entry> eventHeapStore_;
    Buffer<std::uint32_t> eventHeapPos_;
    Heap eventHeap_;

    // Pending (protected backpressure), dedupe, coalescing.
    Buffer<std::uint32_t> pendNext_, pendPrev_;
    ds::IndexList pendingList_;
    Buffer<ds::HashSet<std::uint32_t>::Bucket> dedupeStore_;
    ds::HashSet<std::uint32_t> dedupe_;
    Buffer<std::uint32_t> dedupeOrderStore_;
    ds::RingBuffer<std::uint32_t> dedupeOrder_;
    Buffer<ds::HashMap<CoalesceKey, ds::Handle, CoalesceTraits>::Bucket> coalesceStore_;
    ds::HashMap<CoalesceKey, ds::Handle, CoalesceTraits> coalesce_;

    // Workers.
    Worker workers_[kMaxWorkers] = {};
    std::uint32_t capacityCursor_ = 0;

    // Counters and results.
    std::uint32_t readyCount_ = 0, retryWaitCount_ = 0, runningCount_ = 0;
    std::uint64_t readyEstWork_ = 0;
    Metrics metrics_{};
    ds::LogHistogram latency_;
    Buffer<std::uint8_t> outcome_;
    Buffer<std::uint8_t> attempts_;
    Buffer<std::int64_t> endTime_;
    Buffer<SeriesPoint> series_;
    std::uint32_t seriesCount_ = 0;
    Buffer<ds::MonotonicMaxWindow::Sample> depthStore_;
    ds::MonotonicMaxWindow depthWindow_;
    Buffer<LogRecord> logStore_;
    ds::RingBuffer<LogRecord> log_;
    std::uint64_t logTotal_ = 0;
    Fnv1a64 eventHash_;
};

}  // namespace sim
}  // namespace surgeq

#endif  // SURGEQ_SIM_SIMULATOR_HPP
