#include "surgeq/sim/simulator.hpp"

#include "surgeq/config.hpp"

namespace surgeq {
namespace sim {

const char* outcome_name(Outcome o) {
    switch (o) {
        case Outcome::None: return "in flight";
        case Outcome::OnTime: return "on time";
        case Outcome::Late: return "late";
        case Outcome::ShedIncoming: return "shed (incoming)";
        case Outcome::ShedResident: return "shed (evicted)";
        case Outcome::ExpiredActual: return "expired";
        case Outcome::ExpiredPredicted: return "expired (predicted)";
        case Outcome::RejectedAdmission: return "rejected (admission)";
        case Outcome::RejectedProducer: return "rejected (buffer full)";
        case Outcome::Coalesced: return "coalesced";
        case Outcome::Duplicate: return "duplicate";
        case Outcome::DeadLetter: return "dead letter";
        case Outcome::ProducerTimeout: return "producer timeout";
    }
    return "?";
}

namespace {

constexpr std::uint8_t kPhaseCapacity = 1;
constexpr std::uint8_t kPhaseFinish = 2;
constexpr std::uint8_t kPhaseTimers = 4;
constexpr std::int64_t kNever = 0x7FFFFFFFFFFFFFFFLL;

std::uint32_t pow2_at_least(std::uint64_t n) {
    std::uint64_t p = 2;
    while (p < n) p <<= 1;
    return static_cast<std::uint32_t>(p);
}

template <typename T>
Status alloc(Buffer<T>& b, std::uint32_t n) {
    return b.allocate(n == 0 ? 1 : n);
}

}  // namespace

// ------------------------------------------------------------------ setup

Status Simulator::init(const Scenario& s, const Trace* trace, Policy policy) {
    if (trace == nullptr) return Status::InvalidArgument;
    ValidationError err{};
    if (validate(s, &err) != Status::Ok) return Status::InvalidArgument;
    scenario_ = s;
    trace_ = trace;
    policy_ = policy;
    now_ = -1;
    clock_ = 0;
    cursor_ = 0;
    eventSeq_ = 0;
    readyCount_ = retryWaitCount_ = runningCount_ = 0;
    readyEstWork_ = 0;
    metrics_ = Metrics{};
    latency_.clear();
    seriesCount_ = 0;
    logTotal_ = 0;
    eventHash_ = Fnv1a64{};
    capacityCursor_ = 0;

    const std::uint32_t q = s.queueCapacity;
    const std::uint32_t slots = q + s.pendingCapacity + s.workers;
    Status st = Status::Ok;
#define SQ_TRY(expr)                    \
    do {                                \
        st = (expr);                    \
        if (st != Status::Ok) return st; \
    } while (0)

    SQ_TRY(alloc(jobs_, slots));
    SQ_TRY(alloc(jobGen_, slots));
    SQ_TRY(alloc(jobNext_, slots));
    SQ_TRY(slab_.init(jobs_.data(), jobGen_.data(), jobNext_.data(), slots));

    Buffer<Heap::Entry>* stores[] = {&hDeadlineStore_, &hSelectStore_, &hUrgentStore_, &hPromoStore_, &hPredStore_, &hShedStore_};
    Buffer<std::uint32_t>* poss[] = {&hDeadlinePos_, &hSelectPos_, &hUrgentPos_, &hPromoPos_, &hPredPos_, &hShedPos_};
    Heap* heaps[] = {&deadlineIdx_, &selectIdx_, &urgentIdx_, &promoIdx_, &predIdx_, &shedIdx_};
    for (int i = 0; i < 6; ++i) {
        // Only allocate the indexes this policy uses (deadline is always used).
        const bool used = i == 0 || (i == 1 && policy != Policy::Fifo && policy != Policy::Edf) || policy == Policy::SurgeQ;
        const std::uint32_t cap = used ? slots : 1;
        SQ_TRY(alloc(*stores[i], cap));
        SQ_TRY(alloc(*poss[i], cap));
        SQ_TRY(heaps[i]->init(stores[i]->data(), cap, poss[i]->data(), cap));
    }
    const std::uint32_t fifoCap = policy == Policy::Fifo ? 2u * q + 1u : 1u;
    SQ_TRY(alloc(fifoStore_, fifoCap));
    SQ_TRY(fifo_.init(fifoStore_.data(), fifoCap));

    // Events: one finish per worker, one timer per job slot, capacity events.
    const std::uint32_t evCap = s.workers + slots + kMaxCapacityEvents + 1u;
    SQ_TRY(alloc(events_, evCap));
    SQ_TRY(alloc(eventGen_, evCap));
    SQ_TRY(alloc(eventNext_, evCap));
    SQ_TRY(eventSlab_.init(events_.data(), eventGen_.data(), eventNext_.data(), evCap));
    SQ_TRY(alloc(eventHeapStore_, evCap));
    SQ_TRY(alloc(eventHeapPos_, evCap));
    SQ_TRY(eventHeap_.init(eventHeapStore_.data(), evCap, eventHeapPos_.data(), evCap));

    SQ_TRY(alloc(pendNext_, slots));
    SQ_TRY(alloc(pendPrev_, slots));
    SQ_TRY(pendingList_.init(pendNext_.data(), pendPrev_.data(), slots));

    const std::uint32_t dcap = s.dedupeCapacity == 0 ? 2u : pow2_at_least(static_cast<std::uint64_t>(s.dedupeCapacity) * 4u / 3u + 2u);
    SQ_TRY(alloc(dedupeStore_, dcap));
    SQ_TRY(dedupe_.init(dedupeStore_.data(), dcap));
    SQ_TRY(alloc(dedupeOrderStore_, s.dedupeCapacity == 0 ? 1u : s.dedupeCapacity));
    SQ_TRY(dedupeOrder_.init(dedupeOrderStore_.data(), s.dedupeCapacity == 0 ? 1u : s.dedupeCapacity));
    const std::uint32_t ccap = pow2_at_least(static_cast<std::uint64_t>(slots) * 4u / 3u + 2u);
    SQ_TRY(alloc(coalesceStore_, ccap));
    SQ_TRY(coalesce_.init(coalesceStore_.data(), ccap));

    const std::uint32_t n = trace->size();
    SQ_TRY(alloc(outcome_, n));
    SQ_TRY(alloc(attempts_, n));
    SQ_TRY(alloc(endTime_, n));
    for (std::uint32_t i = 0; i < n; ++i) endTime_[i] = -1;

    const std::uint32_t points = static_cast<std::uint32_t>(s.horizonMs / kSeriesStepMs) + 2u;
    SQ_TRY(alloc(series_, points));
    SQ_TRY(alloc(depthStore_, q + s.workers + 16u));
    SQ_TRY(depthWindow_.init(depthStore_.data(), q + s.workers + 16u, kDepthWindowMs));
    SQ_TRY(alloc(logStore_, kLogCapacity));
    SQ_TRY(log_.init(logStore_.data(), kLogCapacity));
#undef SQ_TRY

    for (std::uint32_t w = 0; w < kMaxWorkers; ++w) {
        workers_[w] = Worker{};
        workers_[w].job = ds::kInvalidHandle;
        workers_[w].enabled = w < s.workers ? 1 : 0;
    }
    for (std::uint32_t i = 0; i < s.capacityEventCount; ++i) {
        schedule(s.capacityEvents[i].atMs, kPhaseCapacity, EvCapacity, i, ds::kInvalidHandle);
    }
    eventHash_.add_u64(trace->hash());
    eventHash_.add_u32(static_cast<std::uint32_t>(policy));
    return Status::Ok;
}

std::uint64_t Simulator::memory_bytes() const {
    return jobs_.bytes() + jobGen_.bytes() + jobNext_.bytes() + hDeadlineStore_.bytes() + hSelectStore_.bytes() +
           hUrgentStore_.bytes() + hPromoStore_.bytes() + hPredStore_.bytes() + hShedStore_.bytes() + hDeadlinePos_.bytes() +
           hSelectPos_.bytes() + hUrgentPos_.bytes() + hPromoPos_.bytes() + hPredPos_.bytes() + hShedPos_.bytes() +
           fifoStore_.bytes() + events_.bytes() + eventGen_.bytes() + eventNext_.bytes() + eventHeapStore_.bytes() +
           eventHeapPos_.bytes() + pendNext_.bytes() + pendPrev_.bytes() + dedupeStore_.bytes() + dedupeOrderStore_.bytes() +
           coalesceStore_.bytes() + outcome_.bytes() + attempts_.bytes() + endTime_.bytes() + series_.bytes() +
           depthStore_.bytes() + logStore_.bytes() + sizeof(*this);
}

// ------------------------------------------------------------------ main loop

Status Simulator::step_to(std::int64_t target) {
    if (trace_ == nullptr) return Status::InvalidArgument;
    if (target > scenario_.horizonMs) target = scenario_.horizonMs;
    for (;;) {
        const std::int64_t t = next_time();
        if (t > target) break;
        process_time(t);
    }
    if (target > now_) {
        advance_clock(target);
        record_series(target);
        now_ = target;
    }
    return Status::Ok;
}

std::int64_t Simulator::next_time() const {
    std::int64_t t = kNever;
    if (cursor_ < trace_->size()) t = trace_->at(cursor_).time;
    if (const Heap::Entry* e = eventHeap_.top()) t = e->key.a < t ? e->key.a : t;
    if (const Heap::Entry* e = deadlineIdx_.top()) t = e->key.a + 1 < t ? e->key.a + 1 : t;
    if (const Heap::Entry* e = predIdx_.top()) t = e->key.a + 1 < t ? e->key.a + 1 : t;
    if (const Heap::Entry* e = promoIdx_.top()) t = e->key.a < t ? e->key.a : t;
    // Everything due at or before now_ was handled when now_ was processed.
    if (t <= now_) t = now_ + 1;
    return t;
}

void Simulator::process_time(std::int64_t t) {
    advance_clock(t);
    record_series(t);
    now_ = t;
    // Phases 1-2: capacity changes and finishes.
    while (const Heap::Entry* e = eventHeap_.top()) {
        if (e->key.a != t || e->key.b > kPhaseFinish) break;
        Heap::Entry top{};
        (void)eventHeap_.pop(&top);
        const ds::Handle h = eventSlab_.handle_at(top.slot);
        const Event ev = *eventSlab_.get(h);
        (void)eventSlab_.release(h);
        if (ev.kind == EvCapacity) {
            apply_capacity(scenario_.capacityEvents[ev.a].workers, t);
        } else {
            on_finish(ev.a, t);
        }
    }
    // Phase 3: arrivals, in trace order.
    while (cursor_ < trace_->size() && trace_->at(cursor_).time == t) on_arrival(trace_->at(cursor_++), t);
    // Phase 4: timers.
    while (const Heap::Entry* e = eventHeap_.top()) {
        if (e->key.a != t) break;
        Heap::Entry top{};
        (void)eventHeap_.pop(&top);
        const ds::Handle h = eventSlab_.handle_at(top.slot);
        const Event ev = *eventSlab_.get(h);
        (void)eventSlab_.release(h);
        if (ev.kind == EvRetryReady) on_retry_ready(ev.job, t);
        else if (ev.kind == EvPendingTimeout) on_pending_timeout(ev.job, t);
    }
    // Phases 5-6 until stable.
    bool changed = true;
    while (changed) {
        changed = expire_and_promote(t);
        changed = dispatch(t) || changed;
        changed = drain_pending(t) || changed;
    }
    const std::uint32_t depth = queue_depth();
    if (depth > metrics_.maxQueueDepth) metrics_.maxQueueDepth = depth;
    (void)depthWindow_.add(t, depth);
    SURGEQ_ASSERT(check_conservation());
}

void Simulator::advance_clock(std::int64_t t) {
    if (t <= clock_) return;
    std::uint64_t busy = 0, avail = 0;
    for (std::uint32_t w = 0; w < scenario_.workers; ++w) {
        if (workers_[w].busy) ++busy;
        if (workers_[w].enabled || workers_[w].busy) ++avail;
    }
    const std::uint64_t dt = static_cast<std::uint64_t>(t - clock_);
    metrics_.busyWorkerMs += busy * dt;
    metrics_.availableWorkerMs += avail * dt;
    clock_ = t;
}

void Simulator::record_series(std::int64_t upTo) {
    // One point at each multiple of kSeriesStepMs, describing state just
    // before that time is processed.
    while (seriesCount_ < series_.size()) {
        const std::int64_t at = static_cast<std::int64_t>(seriesCount_) * kSeriesStepMs;
        if (at > upTo || at > scenario_.horizonMs) break;
        SeriesPoint& p = series_[seriesCount_++];
        p.time = at;
        p.queueDepth = queue_depth();
        p.pending = pendingList_.size();
        std::uint32_t busy = 0, enabled = 0;
        for (std::uint32_t w = 0; w < scenario_.workers; ++w) {
            busy += workers_[w].busy;
            enabled += workers_[w].enabled;
        }
        p.busyWorkers = busy;
        p.enabledWorkers = enabled;
        const ClassMetrics& m = metrics_.total;
        p.onTimeValue = m.outcomeValue[static_cast<int>(Outcome::OnTime)];
        p.eligibleOfferedValue = m.offeredValue - m.outcomeValue[static_cast<int>(Outcome::Duplicate)] -
                                 m.outcomeValue[static_cast<int>(Outcome::Coalesced)];
    }
}

void Simulator::schedule(std::int64_t t, std::uint8_t phase, std::uint8_t kind, std::uint32_t a, ds::Handle jobHandle) {
    ds::Handle h{};
    const Status st = eventSlab_.allocate(&h);
    SURGEQ_ASSERT(st == Status::Ok);
    if (st != Status::Ok) return;
    Event* ev = eventSlab_.get(h);
    ev->kind = kind;
    ev->a = a;
    ev->job = jobHandle;
    (void)eventHeap_.push(h.index, Key3{t, phase, static_cast<std::int64_t>(eventSeq_++)});
}

void Simulator::log(std::int64_t t, std::uint32_t id, LogKind k, Outcome o, std::uint8_t attempt, std::uint8_t worker) {
    if (log_.full()) (void)log_.pop_front(nullptr);
    (void)log_.push_back(LogRecord{t, id, k, o, attempt, worker});
    ++logTotal_;
}

// ------------------------------------------------------------------ capacity

void Simulator::apply_capacity(std::uint32_t target, std::int64_t t) {
    std::uint32_t enabled = 0;
    for (std::uint32_t w = 0; w < scenario_.workers; ++w) enabled += workers_[w].enabled;
    // Shrink: idle workers go first, then busy ones drain (finish, then stop).
    for (std::uint32_t pass = 0; pass < 2 && enabled > target; ++pass) {
        for (std::uint32_t w = scenario_.workers; w-- > 0 && enabled > target;) {
            Worker& wk = workers_[w];
            if (!wk.enabled || (pass == 0 && wk.busy)) continue;
            wk.enabled = 0;
            wk.draining = wk.busy;
            --enabled;
        }
    }
    // Grow: cancel draining first, then switch idle workers back on.
    for (std::uint32_t pass = 0; pass < 2 && enabled < target; ++pass) {
        for (std::uint32_t w = 0; w < scenario_.workers && enabled < target; ++w) {
            Worker& wk = workers_[w];
            if (wk.enabled || (pass == 0 && !wk.draining)) continue;
            wk.enabled = 1;
            wk.draining = 0;
            ++enabled;
        }
    }
    log(t, target, LogKind::Capacity, Outcome::None, 0, 0);
    eventHash_.add_u32(0xCA9u);
    eventHash_.add_i64(t);
    eventHash_.add_u32(target);
}

// ------------------------------------------------------------------ bookkeeping

void Simulator::set_state(Job& j, JobState s) {
    ClassMetrics& c = metrics_.perClass[j.cls];
    ClassMetrics& tot = metrics_.total;
    const std::uint32_t v = trace_->at(j.id).value;
    const JobState old = static_cast<JobState>(j.state);
    if (old >= JobState::Pending && old <= JobState::RetryWait) {
        --c.inFlight[static_cast<int>(old)];
        --tot.inFlight[static_cast<int>(old)];
        c.inFlightValue -= v;
        tot.inFlightValue -= v;
    }
    if (s >= JobState::Pending && s <= JobState::RetryWait) {
        ++c.inFlight[static_cast<int>(s)];
        ++tot.inFlight[static_cast<int>(s)];
        c.inFlightValue += v;
        tot.inFlightValue += v;
    }
    j.state = static_cast<std::uint8_t>(s);
}

void Simulator::terminal(std::uint32_t id, Outcome o, std::int64_t t) {
    const Arrival& a = trace_->at(id);
    ClassMetrics& c = metrics_.perClass[a.cls];
    const int k = static_cast<int>(o);
    ++c.outcomes[k];
    c.outcomeValue[k] += a.value;
    ++metrics_.total.outcomes[k];
    metrics_.total.outcomeValue[k] += a.value;
    outcome_[id] = static_cast<std::uint8_t>(o);
    endTime_[id] = t;
    log(t, id, LogKind::Terminal, o, attempts_[id], 0);
    eventHash_.add_u32(0x7E3u);
    eventHash_.add_i64(t);
    eventHash_.add_u32(id);
    eventHash_.add_u32(static_cast<std::uint32_t>(k));
}

void Simulator::finish_job(std::uint32_t slot, Outcome o, std::int64_t t) {
    Job& j = job(slot);
    set_state(j, JobState::Done);
    terminal(j.id, o, t);
    (void)slab_.release(slab_.handle_at(slot));
}

void Simulator::note_wait(Job& j, std::int64_t t) {
    const std::int64_t waited = t - j.queuedSince;
    ClassMetrics& c = metrics_.perClass[j.cls];
    if (waited > c.maxWaitMs) c.maxWaitMs = waited;
    if (waited > metrics_.total.maxWaitMs) metrics_.total.maxWaitMs = waited;
    const JobClass& jc = scenario_.classes[j.cls];
    const std::int64_t target = jc.waitTargetMs != 0 ? jc.waitTargetMs : jc.deadlineMs / 2;
    if (!j.waitCounted && waited > target) {
        j.waitCounted = 1;
        ++c.waitedTooLong;
        ++metrics_.total.waitedTooLong;
    }
}

bool Simulator::dedupe_seen(std::uint32_t dedupeId) const {
    return scenario_.dedupeCapacity != 0 && dedupe_.contains(dedupeId);
}

void Simulator::dedupe_mark(std::uint32_t dedupeId) {
    if (scenario_.dedupeCapacity == 0) return;
    if (dedupe_.contains(dedupeId)) return;
    if (dedupeOrder_.full()) {  // forget the oldest remembered id
        std::uint32_t old = 0;
        (void)dedupeOrder_.pop_front(&old);
        (void)dedupe_.erase(old, nullptr);
    }
    (void)dedupe_.insert(dedupeId, 1);
    (void)dedupeOrder_.push_back(dedupeId);
}

std::int64_t Simulator::aged_key(const Arrival& a) const {
    // rho = value * 2^16 / est (D3); K = rho - alpha * arrival.
    const std::int64_t rho = static_cast<std::int64_t>((static_cast<std::uint64_t>(a.value) << 16) / a.estMs);
    return rho - static_cast<std::int64_t>(scenario_.params.alpha) * a.time;
}

// ------------------------------------------------------------------ ready set

void Simulator::add_ready(std::uint32_t slot, std::int64_t t) {
    Job& j = job(slot);
    const Arrival& a = arr(j);
    const JobClass& jc = scenario_.classes[a.cls];
    set_state(j, JobState::Ready);
    ++j.epoch;
    ++readyCount_;
    readyEstWork_ += a.estMs;
    const std::int64_t id = a.id;
    (void)deadlineIdx_.push(slot, Key3{a.deadline, a.time, id});
    switch (policy_) {
        case Policy::Fifo: {
            if (fifo_.full()) {  // compact away stale entries (amortised O(1))
                const std::uint32_t n = fifo_.size();
                for (std::uint32_t i = 0; i < n; ++i) {
                    FifoEntry e{};
                    (void)fifo_.pop_front(&e);
                    const Job& q = jobs_[e.slot];
                    if (q.state == static_cast<std::uint8_t>(JobState::Ready) && q.epoch == e.epoch) (void)fifo_.push_back(e);
                }
            }
            (void)fifo_.push_back(FifoEntry{slot, j.epoch});
            break;
        }
        case Policy::Priority:
            (void)selectIdx_.push(slot, Key3{static_cast<std::int64_t>(jc.priority), a.time, id});
            break;
        case Policy::Edf:
            break;  // the deadline index is the selection index
        case Policy::Density: {
            const std::int64_t rho = static_cast<std::int64_t>((static_cast<std::uint64_t>(a.value) << 16) / a.estMs);
            (void)selectIdx_.push(slot, Key3{-rho, a.time, id});
            break;
        }
        case Policy::SurgeQ: {
            j.keyK = aged_key(a);
            const bool critical = (jc.flags & kCritical) != 0;
            const bool prot = (jc.flags & kProtected) != 0;
            j.promoteAt = a.deadline - a.estMs - scenario_.params.urgencyWindowMs;
            if (j.promoteAt < a.time) j.promoteAt = a.time;
            if (critical && j.promoteAt <= t) {
                j.urgent = 1;
                (void)urgentIdx_.push(slot, Key3{a.deadline, a.time, id});
            } else {
                j.urgent = 0;
                (void)selectIdx_.push(slot, Key3{-j.keyK, a.time, id});
                if (critical) (void)promoIdx_.push(slot, Key3{j.promoteAt, a.time, id});
                if (surgeq_full() && scenario_.params.shedding && !prot)
                    (void)shedIdx_.push(slot, Key3{j.keyK, -a.time, -id});
            }
            if (surgeq_full() && scenario_.params.predictedExpiry && !prot)
                (void)predIdx_.push(slot, Key3{a.deadline - a.estMs, a.time, id});
            break;
        }
    }
    if ((jc.flags & kCoalescible) != 0) (void)coalesce_.assign(CoalesceKey{a.cls, a.coalesceKey}, slab_.handle_at(slot));
}

void Simulator::remove_ready(std::uint32_t slot) {
    Job& j = job(slot);
    const Arrival& a = arr(j);
    SURGEQ_ASSERT(j.state == static_cast<std::uint8_t>(JobState::Ready));
    --readyCount_;
    readyEstWork_ -= a.estMs;
    (void)deadlineIdx_.remove(slot, nullptr);
    (void)selectIdx_.remove(slot, nullptr);
    (void)urgentIdx_.remove(slot, nullptr);
    (void)promoIdx_.remove(slot, nullptr);
    (void)predIdx_.remove(slot, nullptr);
    (void)shedIdx_.remove(slot, nullptr);
    // FIFO entries are left in the ring and skipped later (epoch check).
    if ((scenario_.classes[a.cls].flags & kCoalescible) != 0) {
        const CoalesceKey k{a.cls, a.coalesceKey};
        const ds::Handle* h = coalesce_.find(k);
        if (h != nullptr && h->index == slot) (void)coalesce_.erase(k, nullptr);
    }
}

void Simulator::promote(std::uint32_t slot, std::int64_t t) {
    Job& j = job(slot);
    const Arrival& a = arr(j);
    (void)selectIdx_.remove(slot, nullptr);
    (void)promoIdx_.remove(slot, nullptr);
    (void)shedIdx_.remove(slot, nullptr);  // urgent jobs are shielded from shedding
    (void)urgentIdx_.push(slot, Key3{a.deadline, a.time, static_cast<std::int64_t>(a.id)});
    j.urgent = 1;
    ++metrics_.promotions;
    log(t, a.id, LogKind::Promote, Outcome::None, j.attempt, 0);
}

std::uint32_t Simulator::select_next() {
    switch (policy_) {
        case Policy::Fifo: {
            for (;;) {
                const FifoEntry* e = fifo_.front();
                if (e == nullptr) return ds::Slab<Job>::kNone;
                const Job& q = jobs_[e->slot];
                const FifoEntry got = *e;
                (void)fifo_.pop_front(nullptr);
                if (q.state == static_cast<std::uint8_t>(JobState::Ready) && q.epoch == got.epoch) return got.slot;
            }
        }
        case Policy::Edf: {
            const Heap::Entry* e = deadlineIdx_.top();
            return e ? e->slot : ds::Slab<Job>::kNone;
        }
        case Policy::SurgeQ: {
            if (const Heap::Entry* e = urgentIdx_.top()) return e->slot;
            const Heap::Entry* e = selectIdx_.top();
            return e ? e->slot : ds::Slab<Job>::kNone;
        }
        default: {
            const Heap::Entry* e = selectIdx_.top();
            return e ? e->slot : ds::Slab<Job>::kNone;
        }
    }
}

// ------------------------------------------------------------------ events

void Simulator::on_arrival(const Arrival& a, std::int64_t t) {
    const JobClass& jc = scenario_.classes[a.cls];
    ClassMetrics& c = metrics_.perClass[a.cls];
    ++c.offered;
    c.offeredValue += a.value;
    ++metrics_.total.offered;
    metrics_.total.offeredValue += a.value;
    const bool prot = (jc.flags & kProtected) != 0;
    const bool critical = (jc.flags & kCritical) != 0;

    if (a.dedupeId != a.id && dedupe_seen(a.dedupeId)) {
        terminal(a.id, Outcome::Duplicate, t);
        return;
    }
    if (t > a.deadline) {
        terminal(a.id, Outcome::ExpiredActual, t);
        return;
    }
    if (surgeq_full() && scenario_.params.admission && !prot && !critical) {
        // Rough backlog signal, not a bound: ready + residual running work.
        std::uint64_t residual = 0;
        std::uint32_t enabled = 0;
        for (std::uint32_t w = 0; w < scenario_.workers; ++w) {
            enabled += workers_[w].enabled;
            if (workers_[w].busy) {
                // Estimated (not true) remaining work: the scheduler never sees true service.
                const Job* rj = slab_.get(workers_[w].job);
                const std::int64_t estLeft = rj ? workers_[w].startMs + trace_->at(rj->id).estMs - t : 0;
                residual += estLeft > 0 ? static_cast<std::uint64_t>(estLeft) : 0u;
            }
        }
        if (enabled > 0) {
            const std::uint64_t wait = (readyEstWork_ + residual + enabled - 1u) / enabled;
            if (t + static_cast<std::int64_t>(wait) + a.estMs > a.deadline) {
                terminal(a.id, Outcome::RejectedAdmission, t);
                return;
            }
        }
    }
    if ((jc.flags & kCoalescible) != 0) {
        const ds::Handle* h = coalesce_.find(CoalesceKey{a.cls, a.coalesceKey});
        if (h != nullptr) {
            const ds::Handle old = *h;
            const Job* oj = slab_.get(old);
            if (oj != nullptr && oj->state == static_cast<std::uint8_t>(JobState::Ready)) {
                Job& o = job(old.index);
                note_wait(o, t);
                remove_ready(old.index);
                finish_job(old.index, Outcome::Coalesced, t);
            }
        }
    }
    bool toPending = false;
    if (readyCount_ + retryWaitCount_ >= scenario_.queueCapacity) {
        bool evicted = false;
        if (surgeq_full() && scenario_.params.shedding) {
            if (const Heap::Entry* v = shedIdx_.top()) {
                if (prot || aged_key(a) > v->key.a) {
                    const std::uint32_t victim = v->slot;
                    note_wait(job(victim), t);
                    remove_ready(victim);
                    finish_job(victim, Outcome::ShedResident, t);
                    ++metrics_.evictions;
                    evicted = true;
                }
            }
        }
        if (!evicted) {
            if (prot) {
                if (pendingList_.size() >= scenario_.pendingCapacity) {
                    terminal(a.id, Outcome::RejectedProducer, t);
                    return;
                }
                toPending = true;
            } else {
                terminal(a.id, Outcome::ShedIncoming, t);
                return;
            }
        }
    }
    ds::Handle h{};
    if (slab_.allocate(&h) != Status::Ok) {  // cannot happen: slab is sized for queue + pending + workers
        SURGEQ_ASSERT(false);
        terminal(a.id, Outcome::RejectedProducer, t);
        return;
    }
    Job& j = job(h.index);
    j.id = a.id;
    j.cls = a.cls;
    j.queuedSince = t;
    dedupe_mark(a.dedupeId);
    if (toPending) {
        set_state(j, JobState::Pending);
        (void)pendingList_.push_back(h.index);
        const std::int64_t wait = scenario_.pendingMaxWaitMs == 0 ? 1 : scenario_.pendingMaxWaitMs;
        schedule(t + wait, kPhaseTimers, EvPendingTimeout, 0, h);
        log(t, a.id, LogKind::Pending, Outcome::None, 0, 0);
    } else {
        add_ready(h.index, t);
    }
}

void Simulator::on_finish(std::uint32_t w, std::int64_t t) {
    Worker& wk = workers_[w];
    const ds::Handle h = wk.job;
    wk.busy = 0;
    wk.job = ds::kInvalidHandle;
    if (wk.draining) {
        wk.draining = 0;
        wk.enabled = 0;
    }
    --runningCount_;
    Job& j = job(h.index);
    const Arrival& a = arr(j);
    const JobClass& jc = scenario_.classes[a.cls];
    if (!trace_->attempt_fails(a.id, j.attempt)) {
        const Outcome o = t <= a.deadline ? Outcome::OnTime : Outcome::Late;
        latency_.add(static_cast<std::uint64_t>(t - a.time));
        finish_job(h.index, o, t);
        return;
    }
    // Failed attempt: retry with capped exponential backoff + jitter if there
    // is time before the deadline and a queue slot to reserve.
    if (j.attempt < jc.maxRetries && t <= a.deadline) {
        const std::uint32_t backoff = j.attempt >= 6 ? 2000u : (50u << j.attempt) < 2000u ? (50u << j.attempt) : 2000u;
        const std::int64_t readyAt = t + backoff + trace_->retry_jitter(a.id, j.attempt);
        if (readyAt <= a.deadline && readyCount_ + retryWaitCount_ < scenario_.queueCapacity) {
            set_state(j, JobState::RetryWait);
            ++retryWaitCount_;
            ++j.attempt;
            j.queuedSince = readyAt;
            log(t, a.id, LogKind::Retry, Outcome::None, j.attempt, static_cast<std::uint8_t>(w));
            eventHash_.add_u32(0x8E7u);
            eventHash_.add_i64(t);
            eventHash_.add_u32(a.id);
            schedule(readyAt, kPhaseTimers, EvRetryReady, 0, h);
            return;
        }
    }
    finish_job(h.index, Outcome::DeadLetter, t);
}

void Simulator::on_retry_ready(ds::Handle h, std::int64_t t) {
    Job* j = slab_.get(h);
    if (j == nullptr || j->state != static_cast<std::uint8_t>(JobState::RetryWait)) return;
    --retryWaitCount_;
    add_ready(h.index, t);  // expiry, if any, is handled in phase 5
}

void Simulator::on_pending_timeout(ds::Handle h, std::int64_t t) {
    Job* j = slab_.get(h);
    if (j == nullptr || j->state != static_cast<std::uint8_t>(JobState::Pending)) return;
    note_wait(*j, t);
    (void)pendingList_.remove(h.index);
    finish_job(h.index, Outcome::ProducerTimeout, t);
}

bool Simulator::expire_and_promote(std::int64_t t) {
    bool changed = false;
    while (const Heap::Entry* e = deadlineIdx_.top()) {
        if (e->key.a >= t) break;  // expired when t > deadline
        const std::uint32_t slot = e->slot;
        note_wait(job(slot), t);
        remove_ready(slot);
        finish_job(slot, Outcome::ExpiredActual, t);
        changed = true;
    }
    while (const Heap::Entry* e = predIdx_.top()) {
        if (e->key.a >= t) break;  // fires at the first t > deadline - estimate
        const std::uint32_t slot = e->slot;
        note_wait(job(slot), t);
        remove_ready(slot);
        finish_job(slot, Outcome::ExpiredPredicted, t);
        changed = true;
    }
    while (const Heap::Entry* e = promoIdx_.top()) {
        if (e->key.a > t) break;
        promote(e->slot, t);
        changed = true;
    }
    return changed;
}

bool Simulator::dispatch(std::int64_t t) {
    bool changed = false;
    for (std::uint32_t w = 0; w < scenario_.workers && readyCount_ > 0; ++w) {
        Worker& wk = workers_[w];
        if (!wk.enabled || wk.busy) continue;
        const std::uint32_t slot = select_next();
        if (slot == ds::Slab<Job>::kNone) break;
        Job& j = job(slot);
        const Arrival& a = arr(j);
        SURGEQ_ASSERT(t <= a.deadline);  // phase 5 already removed expired jobs
        note_wait(j, t);
        remove_ready(slot);
        set_state(j, JobState::Running);
        ++runningCount_;
        const std::uint32_t service = trace_->true_service(a.id, j.attempt);
        wk.busy = 1;
        wk.job = slab_.handle_at(slot);
        wk.startMs = t;
        wk.finishMs = t + service;
        attempts_[a.id] = static_cast<std::uint8_t>(j.attempt + 1u);
        ++metrics_.perClass[a.cls].attemptsStarted;
        ++metrics_.total.attemptsStarted;
        schedule(t + service, kPhaseFinish, EvFinish, w, ds::kInvalidHandle);
        log(t, a.id, LogKind::Dispatch, Outcome::None, j.attempt, static_cast<std::uint8_t>(w));
        eventHash_.add_u32(0xD15u);
        eventHash_.add_i64(t);
        eventHash_.add_u32(a.id);
        eventHash_.add_u32(w);
        changed = true;
    }
    return changed;
}

bool Simulator::drain_pending(std::int64_t t) {
    bool changed = false;
    while (!pendingList_.empty() && readyCount_ + retryWaitCount_ < scenario_.queueCapacity) {
        const std::uint32_t slot = pendingList_.pop_front();
        add_ready(slot, t);  // queuedSince stays at the original arrival
        changed = true;
    }
    return changed;
}

// ------------------------------------------------------------------ views

bool Simulator::check_conservation() const {
    for (std::uint32_t ci = 0; ci <= scenario_.classCount; ++ci) {
        const ClassMetrics& c = ci == scenario_.classCount ? metrics_.total : metrics_.perClass[ci];
        std::uint64_t n = 0, v = 0;
        for (std::uint32_t k = 1; k < kOutcomeCount; ++k) {
            n += c.outcomes[k];
            v += c.outcomeValue[k];
        }
        for (int s = 1; s <= 4; ++s) n += c.inFlight[s];
        v += c.inFlightValue;
        if (n != c.offered || v != c.offeredValue) return false;
    }
    const ClassMetrics& tot = metrics_.total;
    return tot.inFlight[static_cast<int>(JobState::Ready)] == readyCount_ &&
           tot.inFlight[static_cast<int>(JobState::RetryWait)] == retryWaitCount_ &&
           tot.inFlight[static_cast<int>(JobState::Running)] == runningCount_ &&
           tot.inFlight[static_cast<int>(JobState::Pending)] == pendingList_.size() &&
           slab_.live() == readyCount_ + retryWaitCount_ + runningCount_ + pendingList_.size();
}

Summary Simulator::summary() const {
    Summary s{};
    const ClassMetrics& m = metrics_.total;
    const std::uint64_t dupV = m.outcomeValue[static_cast<int>(Outcome::Duplicate)];
    const std::uint64_t coaV = m.outcomeValue[static_cast<int>(Outcome::Coalesced)];
    s.eligibleOfferedValue = m.offeredValue - dupV - coaV;
    s.onTimeValue = m.outcomeValue[static_cast<int>(Outcome::OnTime)];
    s.valueDeliveredPpm = s.eligibleOfferedValue == 0 ? 0 : s.onTimeValue * 1000000u / s.eligibleOfferedValue;
    const std::uint64_t eligibleJobs =
        m.offered - m.outcomes[static_cast<int>(Outcome::Duplicate)] - m.outcomes[static_cast<int>(Outcome::Coalesced)];
    s.deadlineHitPpm = eligibleJobs == 0 ? 0 : m.outcomes[static_cast<int>(Outcome::OnTime)] * 1000000u / eligibleJobs;
    s.utilizationPpm = metrics_.availableWorkerMs == 0 ? 0 : metrics_.busyWorkerMs * 1000000u / metrics_.availableWorkerMs;
    s.hasLatency = latency_.count() != 0;
    if (s.hasLatency) {
        (void)latency_.percentile(50, 100, &s.latencyP50);
        (void)latency_.percentile(95, 100, &s.latencyP95);
        (void)latency_.percentile(99, 100, &s.latencyP99);
    }
    return s;
}

std::uint64_t Simulator::result_hash() const {
    Fnv1a64 h;
    h.add_u64(eventHash_.value());
    const ClassMetrics& m = metrics_.total;
    h.add_u64(m.offered);
    for (std::uint32_t k = 0; k < kOutcomeCount; ++k) {
        h.add_u64(m.outcomes[k]);
        h.add_u64(m.outcomeValue[k]);
    }
    h.add_u64(metrics_.busyWorkerMs);
    h.add_u64(metrics_.availableWorkerMs);
    return h.value();
}

WorkerView Simulator::worker(std::uint32_t w) const {
    WorkerView v{};
    if (w >= scenario_.workers) return v;
    const Worker& wk = workers_[w];
    v.busy = wk.busy;
    v.enabled = wk.enabled;
    v.draining = wk.draining;
    const Job* j = wk.busy ? slab_.get(wk.job) : nullptr;
    v.jobId = j ? j->id : 0xFFFFFFFFu;
    v.startMs = wk.startMs;
    v.finishMs = wk.finishMs;
    return v;
}

std::uint32_t Simulator::heap_view(std::uint32_t* outIds, std::uint32_t max, std::uint8_t* outUrgent) const {
    std::uint32_t n = 0;
    if (policy_ == Policy::SurgeQ) {
        for (std::uint32_t i = 0; i < urgentIdx_.size() && n < max; ++i, ++n) {
            outIds[n] = jobs_[urgentIdx_.entries()[i].slot].id;
            if (outUrgent) outUrgent[n] = 1;
        }
    }
    const Heap& h = policy_ == Policy::Edf || policy_ == Policy::Fifo ? deadlineIdx_ : selectIdx_;
    for (std::uint32_t i = 0; i < h.size() && n < max; ++i, ++n) {
        outIds[n] = jobs_[h.entries()[i].slot].id;
        if (outUrgent) outUrgent[n] = 0;
    }
    return n;
}

std::uint32_t Simulator::peek_order(std::uint32_t* outIds, std::uint32_t max) const {
    // Read-only walk: FIFO uses ring order; heap policies are listed by heap
    // array position (a cheap approximation of serve order for display).
    std::uint32_t n = 0;
    if (policy_ == Policy::Fifo) {
        for (std::uint32_t i = 0; i < fifo_.size() && n < max; ++i) {
            const FifoEntry* e = fifo_.at(i);
            const Job& q = jobs_[e->slot];
            if (q.state == static_cast<std::uint8_t>(JobState::Ready) && q.epoch == e->epoch) outIds[n++] = q.id;
        }
        return n;
    }
    return heap_view(outIds, max, nullptr);
}

}  // namespace sim
}  // namespace surgeq
