#pragma once

// Диагностика производительности включается файлом perf.enable на Vita
// или переменной HORIZON_PERF=1 на компьютере. В обычном режиме запись отключена.
struct PerformanceTrace {
    using Clock = std::chrono::steady_clock;
    using Tick = int64_t;

    FILE *file = nullptr;
    std::mutex mutex;
    Tick started = 0;

    static Tick clockUs() {
        return std::chrono::duration_cast<std::chrono::microseconds>(
                   Clock::now().time_since_epoch())
            .count();
    }

    void begin() {
#ifdef __vita__
        const char *markerPath = HORIZON_DATA_DIR "/perf.enable";
        const char *logPath = HORIZON_DATA_DIR "/performance.log";
        FILE *marker = std::fopen(markerPath, "rb");
#ifndef HORIZON_SDL2_TEST
        if (!marker)
            return;
#endif
        if (marker)
            std::fclose(marker);
#else
        const char *enabled = std::getenv("HORIZON_PERF");
        if (!enabled || std::strcmp(enabled, "1") != 0)
            return;
        const char *logPath = "performance.log";
#endif
        file = std::fopen(logPath, "w");
        if (!file)
            return;
        started = clockUs();
        std::fprintf(file, "# Horizon performance: microseconds, monotonic clock\n");
        mark("performance.begin");
    }

    Tick stamp() const {
        return file ? clockUs() : 0;
    }

    void mark(const char *name) {
        if (!file || !name)
            return;
        std::lock_guard<std::mutex> lock(mutex);
        std::fprintf(file, "mark t_us=%lld name=%s\n", (long long)(clockUs() - started), name);
        std::fflush(file);
    }

    void duration(const char *name, Tick start) {
        if (!file || !start)
            return;
        Tick elapsed = clockUs() - start;
        // Короткие операции не пишем поштучно, чтобы журнал не мешал работе.
        if (elapsed < 10000)
            return;
        std::lock_guard<std::mutex> lock(mutex);
        std::fprintf(file, "span t_us=%lld name=%s duration_us=%lld\n",
                     (long long)(start - started), name, (long long)elapsed);
        std::fflush(file);
    }

    // Вызывается только из потока интерфейса. Время ожидания present считаем отдельно.
    void frame(Tick updateUs, Tick renderUs, Tick presentUs) {
        if (!file)
            return;
        static Tick windowStart = 0;
        static Tick updateSum = 0, renderSum = 0, presentSum = 0;
        static Tick updateMax = 0, renderMax = 0, presentMax = 0;
        static unsigned count = 0;
        Tick now = clockUs();
        if (!windowStart)
            windowStart = now;
        ++count;
        updateSum += updateUs;
        renderSum += renderUs;
        presentSum += presentUs;
        updateMax = std::max(updateMax, updateUs);
        renderMax = std::max(renderMax, renderUs);
        presentMax = std::max(presentMax, presentUs);
        if (now - windowStart < 5000000)
            return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            std::fprintf(file,
                         "frames window_us=%lld count=%u update_avg_us=%lld update_max_us=%lld "
                         "render_avg_us=%lld render_max_us=%lld present_avg_us=%lld present_max_us=%lld\n",
                         (long long)(now - windowStart), count, (long long)(updateSum / count),
                         (long long)updateMax, (long long)(renderSum / count), (long long)renderMax,
                         (long long)(presentSum / count), (long long)presentMax);
            std::fflush(file);
        }
        windowStart = now;
        count = 0;
        updateSum = renderSum = presentSum = 0;
        updateMax = renderMax = presentMax = 0;
    }

    // Вызывать после остановки всех рабочих потоков.
    void close() {
        if (!file)
            return;
        mark("process.end");
        std::fclose(file);
        file = nullptr;
    }
};

static PerformanceTrace perfTrace;

struct PerformanceScope {
    const char *name;
    PerformanceTrace::Tick start;
    explicit PerformanceScope(const char *label) : name(label), start(perfTrace.stamp()) {}
    ~PerformanceScope() { perfTrace.duration(name, start); }
};
