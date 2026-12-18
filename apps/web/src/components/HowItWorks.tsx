export function HowItWorks() {
  return (
    <article className="prose">
      <h1>Your system will get overloaded. Decide in advance what survives.</h1>
      <p className="muted">SurgeQ is an overload-policy lab and a small C++17 scheduling engine. It replays the same
        seeded workload under different policies, so you can see what each one keeps and what it loses when
        there is not enough capacity. It is a teaching and testing simulation, not dispatch software: every
        scenario is synthetic.</p>

      <h2>The policies</h2>
      <table>
        <thead><tr><th>Policy</th><th>Serves next</th><th>When the queue is full</th></tr></thead>
        <tbody>
          <tr><td>FIFO</td><td>Oldest job (ring buffer)</td><td>Drop the arriving job</td></tr>
          <tr><td>Priority</td><td>Best class rank, then oldest</td><td>Drop the arriving job</td></tr>
          <tr><td>EDF</td><td>Earliest deadline (min-heap)</td><td>Drop the arriving job</td></tr>
          <tr><td>Density</td><td>Highest value / estimated service (max-heap)</td><td>Drop the arriving job</td></tr>
          <tr><td>SurgeQ</td><td>Urgent critical jobs by deadline; otherwise highest aged density</td>
            <td>Evict the lowest-ranked unprotected job if the newcomer outranks it; protected jobs wait in a bounded pending buffer</td></tr>
        </tbody>
      </table>
      <p>All policies share the same rules for duplicates, coalescing, retries and protected backpressure. In
        <b> selection-only</b> mode SurgeQ also uses the plain drop rule, so the only difference left is the order in which
        it serves jobs. In <b>full</b> mode it may also evict, and drop jobs whose estimate says they can no longer make
        their deadline (labelled "expired (predicted)", never hidden as a normal expiry).</p>

      <h2>Aging without re-sorting</h2>
      <p>SurgeQ ranks a job by <code>K = rho − alpha × arrival</code>, where <code>rho = value × 65536 / estimate</code>.
        Its real priority at time <i>t</i> is <code>rho + alpha × (t − arrival)</code>, but because every job gains
        <code>alpha × t</code> equally, the order between jobs already in the heap never changes. So the heap never needs an
        O(n) re-key as time passes. This does not guarantee freedom from starvation: a stream of valuable new jobs can still
        hold old ones back, and deadlines still expire. The arena reports waits instead of claiming it.</p>

      <h2>The data structures (all hand-written, no STL in the engine)</h2>
      <table>
        <tbody>
          <tr><td>Indexed binary heap</td><td>Ready queues, deadline index, urgent lane, shed victim index, event queue. A position map makes remove and update O(log n).</td></tr>
          <tr><td>Ring buffer</td><td>FIFO order (with lazy deletion), dedupe window, event log.</td></tr>
          <tr><td>Slab with generations</td><td>Job records; stale timer handles can never touch a reused slot.</td></tr>
          <tr><td>Open-addressing hash map</td><td>Coalescing keys and the dedupe set (linear probing, backward-shift delete).</td></tr>
          <tr><td>Array linked list</td><td>Protected pending buffer: FIFO with O(1) removal on timeout.</td></tr>
          <tr><td>Monotonic deque</td><td>Sliding-window maximum queue depth.</td></tr>
          <tr><td>Log-bucket histogram</td><td>Latency percentiles in fixed memory.</td></tr>
        </tbody>
      </table>

      <h2>Same answer everywhere</h2>
      <p>The workload comes from a counter-based random generator using only 64-bit integer math, so the C++ engine
        produces bit-identical results as a native Windows program and as WebAssembly in this page. The test suite checks
        this on every build against committed golden hashes. Seeking backwards simply re-runs the simulation from 0 s with
        the same seed.</p>

      <h2>What the numbers mean</h2>
      <ul>
        <li><b>Value delivered</b>: points of jobs finished by their deadline / points offered, excluding duplicates and jobs replaced by coalescing.</li>
        <li><b>Deadline hits</b>: jobs finished by their deadline / jobs offered (same exclusions).</li>
        <li><b>Late</b> jobs finished but earned nothing. <b>Shed</b> jobs were dropped for space. <b>Dead letter</b> jobs failed and ran out of retries or time.</li>
        <li><b>p95 latency</b> comes from a log-bucket histogram, so it is an approximate upper edge (within 12.5%).</li>
        <li>Schedulers only ever see each job's <i>estimated</i> service time. The true time is drawn by the simulator when the job starts.</li>
      </ul>
      <p className="muted">Results depend on the scenario and seed. They show how policies behave on this synthetic workload,
        not how a production system would perform.</p>
    </article>
  );
}
