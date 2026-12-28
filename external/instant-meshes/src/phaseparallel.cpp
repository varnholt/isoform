// Isoform: see phaseparallel.h.
#include "phaseparallel.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
class ChunkPool {
public:
    ChunkPool() {
#ifdef __EMSCRIPTEN__
        return;  // the browser's threads come from a fixed set of Web Workers that other work shares: stay serial
#endif
        const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
        for (unsigned k = 1; k < hardware; ++k)
            mWorkers.emplace_back([this] { work(); });
    }

    ~ChunkPool() {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mStop = true;
            ++mGeneration;
        }
        mWake.notify_all();
        for (auto &worker : mWorkers)
            worker.join();
    }

    void run(uint32_t count, uint32_t grain, const std::function<void(uint32_t, uint32_t)> &body) {
        grain = std::max(grain, 1u);
        const uint32_t chunks = (count + grain - 1) / grain;
        std::unique_lock<std::mutex> job_lock(mJobMutex, std::try_to_lock);
        if (mWorkers.empty() || (chunks < 2) || !job_lock.owns_lock()) {
            body(0, count);  // small, or another job holds the pool: the serial loop gives the same result
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mBody = &body;
            mCount = count;
            mGrain = grain;
            mChunks = chunks;
            mNext = 0;
            mPending = static_cast<uint32_t>(mWorkers.size());
            ++mGeneration;
        }
        mWake.notify_all();
        drain();
        std::unique_lock<std::mutex> lock(mMutex);
        mDone.wait(lock, [this] { return mPending == 0; });
        mBody = nullptr;
    }

private:
    void drain() {
        for (uint32_t chunk = mNext.fetch_add(1); chunk < mChunks; chunk = mNext.fetch_add(1)) {
            const uint32_t begin = chunk * mGrain;
            (*mBody)(begin, std::min(mCount, begin + mGrain));
        }
    }

    void work() {
        uint64_t seen = 0;
        std::unique_lock<std::mutex> lock(mMutex);
        while (true) {
            mWake.wait(lock, [&] { return mGeneration != seen; });
            seen = mGeneration;
            if (mStop)
                return;
            lock.unlock();
            drain();
            lock.lock();
            if (--mPending == 0)
                mDone.notify_one();
        }
    }

    std::vector<std::thread> mWorkers;
    std::mutex mJobMutex;  // one job at a time
    std::mutex mMutex;
    std::condition_variable mWake, mDone;
    const std::function<void(uint32_t, uint32_t)> *mBody = nullptr;
    uint32_t mCount = 0, mGrain = 1, mChunks = 0, mPending = 0;
    std::atomic<uint32_t> mNext{0};
    uint64_t mGeneration = 0;
    bool mStop = false;
};
}

void parallel_chunks(uint32_t count, uint32_t grain, const std::function<void(uint32_t, uint32_t)> &body) {
    static ChunkPool pool;
    pool.run(count, grain, body);
}

std::vector<PhaseSplit> split_phases(const AdjacencyMatrix &adj, const std::vector<std::vector<uint32_t>> &phases, uint32_t size) {
    std::vector<uint32_t> colour(size, UINT32_MAX);
    for (uint32_t c = 0; c < phases.size(); ++c)
        for (uint32_t i : phases[c])
            colour[i] = c;
    std::vector<uint8_t> linked(size, 0);
    for (uint32_t i = 0; i < size; ++i)
        for (const Link *link = adj[i]; link != adj[i + 1]; ++link)
            if ((link->id < size) && (link->id != i) && (colour[link->id] == colour[i]))
                linked[i] = linked[link->id] = 1;
    std::vector<PhaseSplit> splits(phases.size());
    for (size_t c = 0; c < phases.size(); ++c)
        for (uint32_t i : phases[c])
            (linked[i] ? splits[c].linked : splits[c].free).push_back(i);
    return splits;
}
