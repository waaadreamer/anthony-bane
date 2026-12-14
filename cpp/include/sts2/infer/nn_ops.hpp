#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

// VNNI ISA detection (placed before PackedLinearI8 so weight packing matches the active microkernel)
#if defined(__AVXVNNI__) || (defined(__AVX512VNNI__) && defined(__AVX512VL__))
#define STS2_HAS_VNNI256 1
#else
#define STS2_HAS_VNNI256 0
#endif

#if defined(__AVX512F__) && defined(__AVX512VL__) && defined(__AVX512VNNI__)
#define STS2_HAS_VNNI512 1
#else
#define STS2_HAS_VNNI512 0
#endif
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef SYNCHRONIZE
#undef SYNCHRONIZE
#endif
#endif

namespace sts2 {

// Cross-platform UTF-8 file opener (supports non-ASCII Windows paths such as Chinese usernames!)
inline FILE* fopen_utf8(const char* path, const char* mode) noexcept {
    if (!path || !mode) return nullptr;
#ifdef _WIN32
    try {
        int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
        int mlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, mode, -1, nullptr, 0);
        if (wlen > 0 && mlen > 0) {
            std::vector<wchar_t> wpath(static_cast<size_t>(wlen));
            std::vector<wchar_t> wmode(static_cast<size_t>(mlen));
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath.data(), wlen);
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, mode, -1, wmode.data(), mlen);
            FILE* fp = _wfopen(wpath.data(), wmode.data());
            if (fp) return fp;
        }
    } catch (...) {
        // Fall through to std::fopen on allocation failure
    }
    return std::fopen(path, mode);
#else
    return std::fopen(path, mode);
#endif
}

static inline void cpu_pause() noexcept {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    _mm_pause();
#elif defined(__aarch64__) || defined(_M_ARM64)
    asm volatile("yield" ::: "memory");
#else
    std::this_thread::yield();
#endif
}

// 64-byte aligned buffer helper for AVX2 / AVX-VNNI aligned loads/stores
template <typename T>
struct AlignedBuf {
    T* ptr = nullptr;
    size_t cap = 0;

    AlignedBuf() = default;
    ~AlignedBuf() { release(); }
    AlignedBuf(const AlignedBuf&) = delete;
    AlignedBuf& operator=(const AlignedBuf&) = delete;
    AlignedBuf(AlignedBuf&& o) noexcept : ptr(o.ptr), cap(o.cap) { o.ptr = nullptr; o.cap = 0; }
    AlignedBuf& operator=(AlignedBuf&& o) noexcept {
        if (this != &o) { release(); ptr = o.ptr; cap = o.cap; o.ptr = nullptr; o.cap = 0; }
        return *this;
    }

    void release() noexcept {
        if (ptr) {
#if defined(_WIN32)
            _aligned_free(ptr);
#else
            std::free(ptr);
#endif
            ptr = nullptr;
            cap = 0;
        }
    }

    void resize(size_t n) {
        if (n <= cap) return;
        release();
        size_t bytes = ((n * sizeof(T) + 63) / 64) * 64;
#if defined(_WIN32)
        ptr = static_cast<T*>(_aligned_malloc(bytes, 64));
#else
        ptr = static_cast<T*>(std::aligned_alloc(64, bytes));
#endif
        cap = bytes / sizeof(T);
    }

    T* data() noexcept { return ptr; }
    const T* data() const noexcept { return ptr; }
};

using AlignedFloatBuf = AlignedBuf<float>;
using AlignedI8Buf = AlignedBuf<int8_t>;
using AlignedU8Buf = AlignedBuf<uint8_t>;

// Exact FP32 packed linear (for small projection & policy/value heads — zero quantization loss!)
struct PackedLinearF32 {
    int32_t in_dim = 0;
    int32_t out_dim = 0;
    int32_t n_blocks = 0;
    AlignedFloatBuf w_pack; // [n_blocks, in_dim, 8]
    AlignedFloatBuf bias;   // [n_blocks * 8]

    void build(const float* w_nk, const float* b_n, int32_t k_in, int32_t n_out) {
        in_dim = k_in;
        out_dim = n_out;
        n_blocks = (n_out + 7) / 8;
        w_pack.resize(static_cast<size_t>(n_blocks) * k_in * 8);
        bias.resize(static_cast<size_t>(n_blocks) * 8);
        std::memset(w_pack.data(), 0, static_cast<size_t>(n_blocks) * k_in * 8 * sizeof(float));
        std::memset(bias.data(), 0, static_cast<size_t>(n_blocks) * 8 * sizeof(float));
        if (b_n) {
            for (int32_t o = 0; o < n_out; ++o) bias.data()[o] = b_n[o];
        }
        for (int32_t nb = 0; nb < n_blocks; ++nb) {
            float* dst_blk = w_pack.data() + static_cast<size_t>(nb) * k_in * 8;
            for (int32_t r = 0; r < 8; ++r) {
                int32_t o = nb * 8 + r;
                if (o >= n_out) continue;
                const float* src_row = w_nk + static_cast<size_t>(o) * k_in;
                for (int32_t k = 0; k < k_in; ++k) dst_blk[k * 8 + r] = src_row[k];
            }
        }
    }
};

// Hardware AVX-512 VNNI / AVX-VNNI / AVX2 Per-Channel INT8 Quantized Linear.
// Weights are pre-packed into [out_dim/4, in_dim/k_blk, 4, k_blk] sequential-stream blocks
// (k_blk=64 on AVX-512 VNNI when K%64==0, else k_blk=32 on x86 AVX2/AVX-VNNI, else 1).
struct PackedLinearI8 {
    int32_t in_dim = 0;      // Must be multiple of 32 (true for all Transformer layers: 128, 256, 768, 2048!)
    int32_t out_dim = 0;     // Must be multiple of 4
    int32_t k_blk = 1;       // Packed K-stripe width (64, 32, or 1)
    AlignedI8Buf w_i8;       // Packed [out_dim/4, in_dim/k_blk, 4, k_blk] 64-byte aligned
    AlignedFloatBuf w_scale; // [out_dim] per-channel scale
    AlignedFloatBuf w_sum_sc;// [out_dim] precomputed w_scale[o] * sum_k(w_i8[o, k]) for exact FP32 zero-point!
    AlignedFloatBuf bias;    // [out_dim]

    void pack_from_row_major(const int8_t* src, int32_t k_in, int32_t n_out) {
#if defined(__AVX2__)
        if ((n_out & 3) == 0 && (k_in & 31) == 0) {
            k_blk = (STS2_HAS_VNNI512 && (k_in & 63) == 0) ? 64 : 32;
            const int32_t n4 = n_out / 4;
            const int32_t nb_k = k_in / k_blk;
            int8_t* dst = w_i8.data();
            for (int32_t ob = 0; ob < n4; ++ob) {
                const int8_t* r0 = src + static_cast<size_t>(ob * 4 + 0) * k_in;
                const int8_t* r1 = src + static_cast<size_t>(ob * 4 + 1) * k_in;
                const int8_t* r2 = src + static_cast<size_t>(ob * 4 + 2) * k_in;
                const int8_t* r3 = src + static_cast<size_t>(ob * 4 + 3) * k_in;
                for (int32_t kb = 0; kb < nb_k; ++kb) {
                    const int32_t k0 = kb * k_blk;
                    std::memcpy(dst,                 r0 + k0, static_cast<size_t>(k_blk));
                    std::memcpy(dst + k_blk,         r1 + k0, static_cast<size_t>(k_blk));
                    std::memcpy(dst + 2 * k_blk,     r2 + k0, static_cast<size_t>(k_blk));
                    std::memcpy(dst + 3 * k_blk,     r3 + k0, static_cast<size_t>(k_blk));
                    dst += 4 * k_blk;
                }
            }
            return;
        }
#endif
        k_blk = 1;
        std::memcpy(w_i8.data(), src, static_cast<size_t>(n_out) * k_in * sizeof(int8_t));
    }

    void build(const float* w_nk, const float* b_n, int32_t k_in, int32_t n_out) {
        in_dim = k_in;
        out_dim = n_out;
        w_i8.resize(static_cast<size_t>(n_out) * k_in);
        w_scale.resize(n_out + 8);
        w_sum_sc.resize(n_out + 8);
        bias.resize(n_out + 8);
        std::memset(w_scale.data(), 0, (n_out + 8) * sizeof(float));
        std::memset(w_sum_sc.data(), 0, (n_out + 8) * sizeof(float));
        std::memset(bias.data(), 0, (n_out + 8) * sizeof(float));

        std::vector<int8_t> tmp_q(static_cast<size_t>(n_out) * k_in);
        for (int32_t o = 0; o < n_out; ++o) {
            bias.data()[o] = b_n ? b_n[o] : 0.0f;
            const float* src = w_nk + static_cast<size_t>(o) * k_in;
            float max_abs = 1e-8f;
            for (int32_t k = 0; k < k_in; ++k) {
                float a = std::fabs(src[k]);
                if (a > max_abs) max_abs = a;
            }
            float sc = max_abs / 127.0f;
            float inv_sc = 127.0f / max_abs;
            w_scale.data()[o] = sc;
            int8_t* dst = tmp_q.data() + static_cast<size_t>(o) * k_in;
            int32_t s = 0;
            for (int32_t k = 0; k < k_in; ++k) {
                int32_t q = static_cast<int32_t>(std::lrintf(src[k] * inv_sc));
                q = std::clamp(q, -127, 127);
                dst[k] = static_cast<int8_t>(q);
                s += q;
            }
            w_sum_sc.data()[o] = sc * static_cast<float>(s);
        }
        pack_from_row_major(tmp_q.data(), k_in, n_out);
    }

    void build_from_prequant(
        const int8_t* w_q, const float* w_sc, const float* b_n,
        int32_t k_in, int32_t n_out)
    {
        in_dim = k_in;
        out_dim = n_out;
        w_i8.resize(static_cast<size_t>(n_out) * k_in);
        w_scale.resize(n_out + 8);
        w_sum_sc.resize(n_out + 8);
        bias.resize(n_out + 8);
        std::memset(w_scale.data(), 0, (n_out + 8) * sizeof(float));
        std::memset(w_sum_sc.data(), 0, (n_out + 8) * sizeof(float));
        std::memset(bias.data(), 0, (n_out + 8) * sizeof(float));

        pack_from_row_major(w_q, k_in, n_out);
        for (int32_t o = 0; o < n_out; ++o) {
            const float sc = w_sc[o];
            w_scale.data()[o] = sc;
            bias.data()[o] = b_n ? b_n[o] : 0.0f;
            const int8_t* row = w_q + static_cast<size_t>(o) * k_in;
            int32_t s = 0;
            for (int32_t k = 0; k < k_in; ++k) s += static_cast<int32_t>(row[k]);
            w_sum_sc.data()[o] = sc * static_cast<float>(s);
        }
    }
};

// Race-free, dynamic work-stealing, hybrid spin-then-CV pool.
// Dynamic atomic work-stealing eliminates P-core/E-core stragglers on hybrid CPUs (e.g. i9-14900KF),
// and condition_variable sleep gives 0% idle CPU + ~15us OS wakeup (vs 1-15ms Windows sleep_for jitter).
class FastGemmPool {
public:
    explicit FastGemmPool(int n_threads) : n_threads_(std::max(1, n_threads)) {
        if (n_threads_ > 1) {
            workers_.reserve(static_cast<size_t>(n_threads_ - 1));
            for (int t = 1; t < n_threads_; ++t) {
                workers_.emplace_back([this]() { worker_loop(); });
            }
        }
    }

    ~FastGemmPool() {
#ifdef _WIN32
        stop_.store(true, std::memory_order_release);
        for (auto& w : workers_) if (w.joinable()) w.detach();
#else
        {
            std::lock_guard<std::mutex> lk(cv_mu_);
            stop_.store(true, std::memory_order_release);
            gen_.fetch_add(1, std::memory_order_acq_rel);
        }
        cv_start_.notify_all();
        for (auto& w : workers_) if (w.joinable()) w.join();
#endif
    }

    template <typename Fn>
    void run(int total_tasks, Fn&& fn) {
        if (n_threads_ <= 1 || total_tasks <= 1) {
            for (int i = 0; i < total_tasks; ++i) fn(i);
            return;
        }
        std::lock_guard<std::mutex> lock(run_mu_);
        using FnT = std::remove_reference_t<Fn>;
        auto trampoline = [](void* raw, int idx) {
            (*static_cast<const FnT*>(raw))(idx);
        };
        cur_trampoline_ = trampoline;
        cur_ctx_ = const_cast<FnT*>(&fn);
        total_tasks_ = total_tasks;
        next_task_.store(0, std::memory_order_relaxed);
        done_count_.store(0, std::memory_order_relaxed);

        gen_.fetch_add(1, std::memory_order_release);
        if (sleepers_.load(std::memory_order_seq_cst) > 0) {
            std::lock_guard<std::mutex> lk(cv_mu_);
            cv_start_.notify_all();
        }

        // Main thread participates in dynamic work stealing
        for (;;) {
            const int i = next_task_.fetch_add(1, std::memory_order_relaxed);
            if (i >= total_tasks) break;
            fn(i);
        }

        const int target = n_threads_ - 1;
        while (done_count_.load(std::memory_order_acquire) < target) {
            cpu_pause();
        }
    }

private:
    static constexpr int kSpinIters = 400;

    void worker_loop() {
        uint64_t last_gen = 0;
        while (true) {
            uint64_t g = gen_.load(std::memory_order_acquire);
            if (g == last_gen) {
                for (int sp = 0; sp < kSpinIters; ++sp) {
                    cpu_pause();
                    g = gen_.load(std::memory_order_acquire);
                    if (g != last_gen) break;
                }
            }
            if (g == last_gen) {
                std::unique_lock<std::mutex> lk(cv_mu_);
                sleepers_.fetch_add(1, std::memory_order_seq_cst);
                cv_start_.wait(lk, [&]() {
                    return stop_.load(std::memory_order_acquire) ||
                           gen_.load(std::memory_order_seq_cst) != last_gen;
                });
                sleepers_.fetch_sub(1, std::memory_order_seq_cst);
                g = gen_.load(std::memory_order_acquire);
            }
            if (stop_.load(std::memory_order_acquire)) return;
            last_gen = g;

            auto tramp = cur_trampoline_;
            void* ctx = cur_ctx_;
            const int tot = total_tasks_;
            for (;;) {
                const int i = next_task_.fetch_add(1, std::memory_order_relaxed);
                if (i >= tot) break;
                tramp(ctx, i);
            }
            done_count_.fetch_add(1, std::memory_order_release);
        }
    }

    int n_threads_ = 1;
    std::mutex run_mu_;
    std::mutex cv_mu_;
    std::condition_variable cv_start_;
    std::vector<std::thread> workers_;
    alignas(64) std::atomic<uint64_t> gen_{0};
    alignas(64) std::atomic<int> next_task_{0};
    alignas(64) std::atomic<int> done_count_{0};
    alignas(64) std::atomic<int> sleepers_{0};
    alignas(64) std::atomic<bool> stop_{false};
    void (*cur_trampoline_)(void*, int) = nullptr;
    void* cur_ctx_ = nullptr;
    int total_tasks_ = 0;
};

inline FastGemmPool& get_gemm_pool() {
    // Dynamic work-stealing unlocks both P-cores and E-cores without barrier stragglers,
    // while leaving a few logical threads free for Godot rendering & OS responsiveness.
    static FastGemmPool pool([]() {
        const int hw = std::max<int>(1, static_cast<int>(std::thread::hardware_concurrency()));
        // Keep headroom for Godot rendering & OS on both 8-thread laptops (hw-2) and high-core desktops (cap 16).
        int def = (hw > 12) ? std::min<int>(16, hw - 4) : std::max<int>(2, std::min<int>(6, hw - 2));
        if (const char* env = std::getenv("STS2_GEMM_THREADS")) {
            int parsed = std::atoi(env);
            if (parsed >= 1 && parsed <= 64) def = parsed;
        }
        return std::max<int>(1, std::min<int>(def, hw));
    }());
    return pool;
}

static inline float fast_gelu_scalar(float x) noexcept {
    return 0.5f * x * (1.0f + std::erff(x * 0.7071067811865475f));
}

#if defined(__AVX2__)
static inline __m256 fast_exp_avx2(__m256 x) noexcept {
    x = _mm256_max_ps(x, _mm256_set1_ps(-87.3f));
    x = _mm256_min_ps(x, _mm256_set1_ps(88.7f));
    const __m256 log2e = _mm256_set1_ps(1.44269504088896341f);
    const __m256 ln2_hi = _mm256_set1_ps(0.693359375f);
    const __m256 ln2_lo = _mm256_set1_ps(-2.12194440e-4f);
    __m256 fx = _mm256_round_ps(_mm256_mul_ps(x, log2e), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC);
    __m256 r = _mm256_fnmadd_ps(fx, ln2_hi, x);
    r = _mm256_fnmadd_ps(fx, ln2_lo, r);
    __m256 p = _mm256_set1_ps(1.9875691500e-4f);
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(1.3981999507e-3f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(8.3334519073e-3f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(4.1665795894e-2f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(1.6666665459e-1f));
    p = _mm256_fmadd_ps(p, r, _mm256_set1_ps(5.0000001201e-1f));
    p = _mm256_fmadd_ps(p, _mm256_mul_ps(r, r), _mm256_add_ps(r, _mm256_set1_ps(1.0f)));
    __m256i emm = _mm256_add_epi32(_mm256_cvtps_epi32(fx), _mm256_set1_epi32(127));
    __m256 pow2n = _mm256_castsi256_ps(_mm256_slli_epi32(emm, 23));
    return _mm256_mul_ps(p, pow2n);
}

static inline __m256 fast_gelu_avx2(__m256 x) noexcept {
    const __m256 inv_sqrt2 = _mm256_set1_ps(0.7071067811865475f);
    __m256 z = _mm256_mul_ps(x, inv_sqrt2);
    const __m256 sign_mask = _mm256_set1_ps(-0.0f);
    __m256 sign = _mm256_and_ps(z, sign_mask);
    __m256 az = _mm256_andnot_ps(sign_mask, z);
    __m256 t = _mm256_div_ps(_mm256_set1_ps(1.0f), _mm256_fmadd_ps(_mm256_set1_ps(0.3275911f), az, _mm256_set1_ps(1.0f)));
    __m256 poly = _mm256_set1_ps(1.061405429f);
    poly = _mm256_fmadd_ps(poly, t, _mm256_set1_ps(-1.453152027f));
    poly = _mm256_fmadd_ps(poly, t, _mm256_set1_ps(1.421413741f));
    poly = _mm256_fmadd_ps(poly, t, _mm256_set1_ps(-0.284496736f));
    poly = _mm256_fmadd_ps(poly, t, _mm256_set1_ps(0.254829592f));
    __m256 e = fast_exp_avx2(_mm256_sub_ps(_mm256_setzero_ps(), _mm256_mul_ps(az, az)));
    __m256 erf_abs = _mm256_fnmadd_ps(_mm256_mul_ps(poly, t), e, _mm256_set1_ps(1.0f));
    __m256 erf_v = _mm256_or_ps(erf_abs, sign);
    return _mm256_mul_ps(_mm256_mul_ps(_mm256_set1_ps(0.5f), x), _mm256_add_ps(_mm256_set1_ps(1.0f), erf_v));
}

static inline float hsum256(__m256 v) noexcept {
    __m128 lo = _mm256_castps256_ps128(v);
    __m128 hi = _mm256_extractf128_ps(v, 1);
    __m128 s = _mm_add_ps(lo, hi);
    s = _mm_hadd_ps(s, s);
    s = _mm_hadd_ps(s, s);
    return _mm_cvtss_f32(s);
}

// Fast horizontal sum of 4 __m256i (int32x8) accumulators -> __m128i (int32x4)
static inline __m128i hsum_4x_epi32(__m256i v0, __m256i v1, __m256i v2, __m256i v3) noexcept {
    __m256i s01 = _mm256_hadd_epi32(v0, v1); // [a0+a1, a2+a3, b0+b1, b2+b3 | a4+a5, a6+a7, b4+b5, b6+b7]
    __m256i s23 = _mm256_hadd_epi32(v2, v3); // [c0+c1, c2+c3, d0+d1, d2+d3 | c4+c5, c6+c7, d4+d5, d6+d7]
    __m256i s = _mm256_hadd_epi32(s01, s23); // [a0..3, b0..3, c0..3, d0..3 | a4..7, b4..7, c4..7, d4..7]
    return _mm_add_epi32(_mm256_castsi256_si128(s), _mm256_extracti128_si256(s, 1));
}

static inline __m256i dpbusd_avx2(__m256i acc, __m256i u8, __m256i i8) noexcept {
#if STS2_HAS_VNNI256
    return _mm256_dpbusd_epi32(acc, u8, i8);
#else
    __m256i prod = _mm256_maddubs_epi16(u8, i8);
    __m256i ones = _mm256_set1_epi16(1);
    return _mm256_add_epi32(acc, _mm256_madd_epi16(prod, ones));
#endif
}

// Fast AVX2 vectorized softmax in-place (uses fast_exp_avx2, <1e-6 relative error)
static inline void softmax_inplace_avx2(float* scores, int32_t n, float max_s) noexcept {
    const __m256 vmax = _mm256_set1_ps(max_s);
    __m256 vsum = _mm256_setzero_ps();
    int32_t j = 0;
    for (; j + 7 < n; j += 8) {
        __m256 e = fast_exp_avx2(_mm256_sub_ps(_mm256_loadu_ps(scores + j), vmax));
        _mm256_storeu_ps(scores + j, e);
        vsum = _mm256_add_ps(vsum, e);
    }
    float sum_e = hsum256(vsum);
    for (; j < n; ++j) {
        float e = std::exp(scores[j] - max_s);
        scores[j] = e;
        sum_e += e;
    }
    const float inv_e = 1.0f / sum_e;
    const __m256 vinv = _mm256_set1_ps(inv_e);
    j = 0;
    for (; j + 7 < n; j += 8) {
        _mm256_storeu_ps(scores + j, _mm256_mul_ps(_mm256_loadu_ps(scores + j), vinv));
    }
    for (; j < n; ++j) scores[j] *= inv_e;
}
#endif // defined(__AVX2__)

// Dynamic per-token FP32 -> UINT8 quantization (asymmetric [a_min, a_max] -> [0, kActQMax])
// On AVX2 CPUs without AVX-VNNI, _mm256_maddubs_epi16 accumulates adjacent (u8 * i8) pairs into
// signed int16 with saturation ([-32768, 32767]). Bounding u8 to [0, 127] guarantees
// |a0*w0 + a1*w1| <= 2 * 127 * 127 = 32,258 < 32,767 (zero overflow at full AVX2 throughput).
static inline void quantize_row_from_minmax_u8(
    const float* a, int32_t K, float amin, float amax,
    uint8_t* dst, float& out_scale, float& out_min) noexcept
{
#if defined(__AVX2__)
#if STS2_HAS_VNNI256
    static constexpr float kActQMax = 255.0f;
#else
    static constexpr float kActQMax = 127.0f;
#endif
    const float range = std::max(1e-7f, amax - amin);
    const float sc = range / kActQMax;
    const float inv_sc = kActQMax / range;
    out_min = amin;
    out_scale = sc;

    const __m256 vamin = _mm256_set1_ps(amin);
    const __m256 vinv = _mm256_set1_ps(inv_sc);
    const __m256 vzero = _mm256_setzero_ps();
    const __m256 vmaxq = _mm256_set1_ps(kActQMax);
    const __m256i perm = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);
    for (int32_t k = 0; k < K; k += 32) {
        auto q8 = [&](int off) -> __m256i {
            __m256 v = _mm256_mul_ps(_mm256_sub_ps(_mm256_loadu_ps(a + k + off), vamin), vinv);
            v = _mm256_min_ps(_mm256_max_ps(v, vzero), vmaxq);
            return _mm256_cvtps_epi32(v);
        };
        __m256i i0 = q8(0), i1 = q8(8), i2 = q8(16), i3 = q8(24);
        __m256i p01 = _mm256_packus_epi32(i0, i1);
        __m256i p23 = _mm256_packus_epi32(i2, i3);
        __m256i b = _mm256_packus_epi16(p01, p23);
        b = _mm256_permutevar8x32_epi32(b, perm);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + k), b);
    }
#else
    const float range = std::max(1e-7f, amax - amin);
    out_min = amin;
    out_scale = range / 255.0f;
    const float inv_sc = 255.0f / range;
    for (int32_t k = 0; k < K; ++k) {
        float v = std::min(255.0f, std::max(0.0f, (a[k] - amin) * inv_sc));
        dst[k] = static_cast<uint8_t>(std::lrintf(v));
    }
#endif
}

static inline void quantize_rows_u8_avx2(
    const float* A, int32_t M, int32_t K,
    uint8_t* out_u8, float* out_scale, float* out_min) noexcept
{
#if defined(__AVX2__)
    for (int32_t m = 0; m < M; ++m) {
        const float* a = A + static_cast<size_t>(m) * K;
        __m256 vmin = _mm256_set1_ps(1e30f);
        __m256 vmax = _mm256_set1_ps(-1e30f);
        for (int32_t k = 0; k < K; k += 8) {
            __m256 v = _mm256_loadu_ps(a + k);
            vmin = _mm256_min_ps(vmin, v);
            vmax = _mm256_max_ps(vmax, v);
        }
        alignas(32) float tmin[8], tmax[8];
        _mm256_store_ps(tmin, vmin);
        _mm256_store_ps(tmax, vmax);
        float amin = tmin[0], amax = tmax[0];
        for (int i = 1; i < 8; ++i) {
            if (tmin[i] < amin) amin = tmin[i];
            if (tmax[i] > amax) amax = tmax[i];
        }
        quantize_row_from_minmax_u8(a, K, amin, amax, out_u8 + static_cast<size_t>(m) * K, out_scale[m], out_min[m]);
    }
#else
    for (int32_t m = 0; m < M; ++m) {
        const float* a = A + static_cast<size_t>(m) * K;
        float amin = 1e30f, amax = -1e30f;
        for (int32_t k = 0; k < K; ++k) {
            if (a[k] < amin) amin = a[k];
            if (a[k] > amax) amax = a[k];
        }
        quantize_row_from_minmax_u8(a, K, amin, amax, out_u8 + static_cast<size_t>(m) * K, out_scale[m], out_min[m]);
    }
#endif
}

static inline void quantize_rows_u8_avx2_mt(
    const float* A, int32_t M, int32_t K,
    uint8_t* out_u8, float* out_scale, float* out_min, bool use_mt) noexcept
{
    if (!use_mt || M < 16) {
        quantize_rows_u8_avx2(A, M, K, out_u8, out_scale, out_min);
        return;
    }
    const int32_t chunk = (M <= 64) ? 4 : 16;
    const int32_t n_chunks = (M + chunk - 1) / chunk;
    get_gemm_pool().run(n_chunks, [&](int c) {
        const int32_t m0 = c * chunk;
        const int32_t mc = std::min(chunk, M - m0);
        quantize_rows_u8_avx2(
            A + static_cast<size_t>(m0) * K, mc, K,
            out_u8 + static_cast<size_t>(m0) * K,
            out_scale + m0, out_min + m0);
    });
}

#if defined(__GNUC__) || defined(__clang__)
#define STS2_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define STS2_NOINLINE __declspec(noinline)
#else
#define STS2_NOINLINE
#endif

#if STS2_HAS_VNNI512
static inline __m128i hsum_4x_epi32_zmm(__m512i v0, __m512i v1, __m512i v2, __m512i v3) noexcept {
    __m256i a0 = _mm256_add_epi32(_mm512_castsi512_si256(v0), _mm512_extracti64x4_epi64(v0, 1));
    __m256i a1 = _mm256_add_epi32(_mm512_castsi512_si256(v1), _mm512_extracti64x4_epi64(v1, 1));
    __m256i a2 = _mm256_add_epi32(_mm512_castsi512_si256(v2), _mm512_extracti64x4_epi64(v2, 1));
    __m256i a3 = _mm256_add_epi32(_mm512_castsi512_si256(v3), _mm512_extracti64x4_epi64(v3, 1));
    return hsum_4x_epi32(a0, a1, a2, a3);
}

// Isolated noinline leaf k-loops defeat GCC's vpdpbusd tied-operand RA bug (0 register copies, 0 spills!)
STS2_NOINLINE static void vnni512_kloop_6x4(
    const uint8_t* __restrict__ a0, const uint8_t* __restrict__ a1,
    const uint8_t* __restrict__ a2, const uint8_t* __restrict__ a3,
    const uint8_t* __restrict__ a4, const uint8_t* __restrict__ a5,
    const int8_t* __restrict__ wp, int32_t K, __m512i* __restrict__ out) noexcept
{
    __m512i c00 = _mm512_setzero_si512(), c01 = _mm512_setzero_si512(), c02 = _mm512_setzero_si512(), c03 = _mm512_setzero_si512();
    __m512i c10 = _mm512_setzero_si512(), c11 = _mm512_setzero_si512(), c12 = _mm512_setzero_si512(), c13 = _mm512_setzero_si512();
    __m512i c20 = _mm512_setzero_si512(), c21 = _mm512_setzero_si512(), c22 = _mm512_setzero_si512(), c23 = _mm512_setzero_si512();
    __m512i c30 = _mm512_setzero_si512(), c31 = _mm512_setzero_si512(), c32 = _mm512_setzero_si512(), c33 = _mm512_setzero_si512();
    __m512i c40 = _mm512_setzero_si512(), c41 = _mm512_setzero_si512(), c42 = _mm512_setzero_si512(), c43 = _mm512_setzero_si512();
    __m512i c50 = _mm512_setzero_si512(), c51 = _mm512_setzero_si512(), c52 = _mm512_setzero_si512(), c53 = _mm512_setzero_si512();
    for (int32_t k = 0; k < K; k += 64, wp += 256) {
        __m512i va0 = _mm512_loadu_si512(a0 + k);
        __m512i va1 = _mm512_loadu_si512(a1 + k);
        __m512i va2 = _mm512_loadu_si512(a2 + k);
        __m512i va3 = _mm512_loadu_si512(a3 + k);
        __m512i va4 = _mm512_loadu_si512(a4 + k);
        __m512i va5 = _mm512_loadu_si512(a5 + k);
        __m512i vw;
        vw = _mm512_load_si512(wp + 0);
        c00 = _mm512_dpbusd_epi32(c00, va0, vw); c10 = _mm512_dpbusd_epi32(c10, va1, vw);
        c20 = _mm512_dpbusd_epi32(c20, va2, vw); c30 = _mm512_dpbusd_epi32(c30, va3, vw);
        c40 = _mm512_dpbusd_epi32(c40, va4, vw); c50 = _mm512_dpbusd_epi32(c50, va5, vw);
        vw = _mm512_load_si512(wp + 64);
        c01 = _mm512_dpbusd_epi32(c01, va0, vw); c11 = _mm512_dpbusd_epi32(c11, va1, vw);
        c21 = _mm512_dpbusd_epi32(c21, va2, vw); c31 = _mm512_dpbusd_epi32(c31, va3, vw);
        c41 = _mm512_dpbusd_epi32(c41, va4, vw); c51 = _mm512_dpbusd_epi32(c51, va5, vw);
        vw = _mm512_load_si512(wp + 128);
        c02 = _mm512_dpbusd_epi32(c02, va0, vw); c12 = _mm512_dpbusd_epi32(c12, va1, vw);
        c22 = _mm512_dpbusd_epi32(c22, va2, vw); c32 = _mm512_dpbusd_epi32(c32, va3, vw);
        c42 = _mm512_dpbusd_epi32(c42, va4, vw); c52 = _mm512_dpbusd_epi32(c52, va5, vw);
        vw = _mm512_load_si512(wp + 192);
        c03 = _mm512_dpbusd_epi32(c03, va0, vw); c13 = _mm512_dpbusd_epi32(c13, va1, vw);
        c23 = _mm512_dpbusd_epi32(c23, va2, vw); c33 = _mm512_dpbusd_epi32(c33, va3, vw);
        c43 = _mm512_dpbusd_epi32(c43, va4, vw); c53 = _mm512_dpbusd_epi32(c53, va5, vw);
    }
    out[0] = c00; out[1] = c01; out[2] = c02; out[3] = c03;
    out[4] = c10; out[5] = c11; out[6] = c12; out[7] = c13;
    out[8] = c20; out[9] = c21; out[10] = c22; out[11] = c23;
    out[12] = c30; out[13] = c31; out[14] = c32; out[15] = c33;
    out[16] = c40; out[17] = c41; out[18] = c42; out[19] = c43;
    out[20] = c50; out[21] = c51; out[22] = c52; out[23] = c53;
}

STS2_NOINLINE static void vnni512_kloop_4x4(
    const uint8_t* __restrict__ a0, const uint8_t* __restrict__ a1,
    const uint8_t* __restrict__ a2, const uint8_t* __restrict__ a3,
    const int8_t* __restrict__ wp, int32_t K, __m512i* __restrict__ out) noexcept
{
    __m512i c00 = _mm512_setzero_si512(), c01 = _mm512_setzero_si512(), c02 = _mm512_setzero_si512(), c03 = _mm512_setzero_si512();
    __m512i c10 = _mm512_setzero_si512(), c11 = _mm512_setzero_si512(), c12 = _mm512_setzero_si512(), c13 = _mm512_setzero_si512();
    __m512i c20 = _mm512_setzero_si512(), c21 = _mm512_setzero_si512(), c22 = _mm512_setzero_si512(), c23 = _mm512_setzero_si512();
    __m512i c30 = _mm512_setzero_si512(), c31 = _mm512_setzero_si512(), c32 = _mm512_setzero_si512(), c33 = _mm512_setzero_si512();
    for (int32_t k = 0; k < K; k += 64, wp += 256) {
        __m512i va0 = _mm512_loadu_si512(a0 + k);
        __m512i va1 = _mm512_loadu_si512(a1 + k);
        __m512i va2 = _mm512_loadu_si512(a2 + k);
        __m512i va3 = _mm512_loadu_si512(a3 + k);
        __m512i vw;
        vw = _mm512_load_si512(wp + 0);
        c00 = _mm512_dpbusd_epi32(c00, va0, vw); c10 = _mm512_dpbusd_epi32(c10, va1, vw);
        c20 = _mm512_dpbusd_epi32(c20, va2, vw); c30 = _mm512_dpbusd_epi32(c30, va3, vw);
        vw = _mm512_load_si512(wp + 64);
        c01 = _mm512_dpbusd_epi32(c01, va0, vw); c11 = _mm512_dpbusd_epi32(c11, va1, vw);
        c21 = _mm512_dpbusd_epi32(c21, va2, vw); c31 = _mm512_dpbusd_epi32(c31, va3, vw);
        vw = _mm512_load_si512(wp + 128);
        c02 = _mm512_dpbusd_epi32(c02, va0, vw); c12 = _mm512_dpbusd_epi32(c12, va1, vw);
        c22 = _mm512_dpbusd_epi32(c22, va2, vw); c32 = _mm512_dpbusd_epi32(c32, va3, vw);
        vw = _mm512_load_si512(wp + 192);
        c03 = _mm512_dpbusd_epi32(c03, va0, vw); c13 = _mm512_dpbusd_epi32(c13, va1, vw);
        c23 = _mm512_dpbusd_epi32(c23, va2, vw); c33 = _mm512_dpbusd_epi32(c33, va3, vw);
    }
    out[0] = c00; out[1] = c01; out[2] = c02; out[3] = c03;
    out[4] = c10; out[5] = c11; out[6] = c12; out[7] = c13;
    out[8] = c20; out[9] = c21; out[10] = c22; out[11] = c23;
    out[12] = c30; out[13] = c31; out[14] = c32; out[15] = c33;
}
#endif

#if STS2_HAS_VNNI256
STS2_NOINLINE static void vnni256_kloop_3x4(
    const uint8_t* __restrict__ a0, const uint8_t* __restrict__ a1, const uint8_t* __restrict__ a2,
    const int8_t* __restrict__ wp, int32_t K, __m256i* __restrict__ out) noexcept
{
    __m256i c00 = _mm256_setzero_si256(), c01 = _mm256_setzero_si256(), c02 = _mm256_setzero_si256(), c03 = _mm256_setzero_si256();
    __m256i c10 = _mm256_setzero_si256(), c11 = _mm256_setzero_si256(), c12 = _mm256_setzero_si256(), c13 = _mm256_setzero_si256();
    __m256i c20 = _mm256_setzero_si256(), c21 = _mm256_setzero_si256(), c22 = _mm256_setzero_si256(), c23 = _mm256_setzero_si256();
    for (int32_t k = 0; k < K; k += 32, wp += 128) {
        __m256i va0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + k));
        __m256i va1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(a1 + k));
        __m256i va2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(a2 + k));
        __m256i vw;
        vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 0));
        c00 = _mm256_dpbusd_epi32(c00, va0, vw); c10 = _mm256_dpbusd_epi32(c10, va1, vw); c20 = _mm256_dpbusd_epi32(c20, va2, vw);
        vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 32));
        c01 = _mm256_dpbusd_epi32(c01, va0, vw); c11 = _mm256_dpbusd_epi32(c11, va1, vw); c21 = _mm256_dpbusd_epi32(c21, va2, vw);
        vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 64));
        c02 = _mm256_dpbusd_epi32(c02, va0, vw); c12 = _mm256_dpbusd_epi32(c12, va1, vw); c22 = _mm256_dpbusd_epi32(c22, va2, vw);
        vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 96));
        c03 = _mm256_dpbusd_epi32(c03, va0, vw); c13 = _mm256_dpbusd_epi32(c13, va1, vw); c23 = _mm256_dpbusd_epi32(c23, va2, vw);
    }
    out[0] = c00; out[1] = c01; out[2] = c02; out[3] = c03;
    out[4] = c10; out[5] = c11; out[6] = c12; out[7] = c13;
    out[8] = c20; out[9] = c21; out[10] = c22; out[11] = c23;
}
#endif

// Cache-Resident Register-Blocked INT8 GEMM on Packed Sequential-Stream Weights:
//   - AVX-512 VNNI: 6x4 + 4x4 ZMM microkernels (1536 INT8 MACs per k=64 step, 0 copies, 0 spills!)
//   - AVX-VNNI:     3x4 YMM microkernel (384 INT8 MACs per k=32 step, 0 copies, 0 spills!)
//   - Portable AVX2: 2x4 YMM microkernel (256 INT8 MACs per k=32 step, 13 YMMs <= 16, 0 spills!)
template <bool AddResidual, bool ApplyGelu>
static inline void gemm_vnni_block(
    const uint8_t* Au8, const float* Ascale, const float* Amin,
    int32_t m_start, int32_t m_end, int32_t K,
    const PackedLinearI8& lin,
    float* Y, int32_t ldY,
    int32_t o_start, int32_t o_end) noexcept
{
    const int8_t* W = lin.w_i8.data();
    const float* Wsc = lin.w_scale.data();
    const float* Wsum = lin.w_sum_sc.data();
    const float* B = lin.bias.data();
#if defined(__AVX2__)
    for (int32_t o = o_start; o < o_end; o += 4) {
        const int8_t* wp_base = W + static_cast<size_t>(o) * K;

        const __m128 vwsc = _mm_loadu_ps(Wsc + o);
        const __m128 vwsum = _mm_loadu_ps(Wsum + o);
        const __m128 vb = _mm_loadu_ps(B + o);

        auto finish_row = [&](int32_t r, __m128i d4) {
            __m128 df = _mm_cvtepi32_ps(d4);
            __m128 vasc = _mm_set1_ps(Ascale[r]);
            __m128 vamin = _mm_set1_ps(Amin[r]);
            __m128 y = _mm_fmadd_ps(df, _mm_mul_ps(vasc, vwsc), _mm_fmadd_ps(vamin, vwsum, vb));
            if constexpr (ApplyGelu) {
                __m256 y8 = _mm256_castps128_ps256(y);
                y = _mm256_castps256_ps128(fast_gelu_avx2(y8));
            }
            float* yr = Y + static_cast<size_t>(r) * ldY + o;
            if constexpr (AddResidual) {
                y = _mm_add_ps(y, _mm_loadu_ps(yr));
            }
            _mm_storeu_ps(yr, y);
        };

        int32_t m = m_start;
#if STS2_HAS_VNNI512
        if (lin.k_blk == 64) {
            alignas(64) __m512i accs[24];
            for (; m + 5 < m_end; m += 6) {
                vnni512_kloop_6x4(
                    Au8 + static_cast<size_t>(m + 0) * K,
                    Au8 + static_cast<size_t>(m + 1) * K,
                    Au8 + static_cast<size_t>(m + 2) * K,
                    Au8 + static_cast<size_t>(m + 3) * K,
                    Au8 + static_cast<size_t>(m + 4) * K,
                    Au8 + static_cast<size_t>(m + 5) * K,
                    wp_base, K, accs);
                finish_row(m + 0, hsum_4x_epi32_zmm(accs[0],  accs[1],  accs[2],  accs[3]));
                finish_row(m + 1, hsum_4x_epi32_zmm(accs[4],  accs[5],  accs[6],  accs[7]));
                finish_row(m + 2, hsum_4x_epi32_zmm(accs[8],  accs[9],  accs[10], accs[11]));
                finish_row(m + 3, hsum_4x_epi32_zmm(accs[12], accs[13], accs[14], accs[15]));
                finish_row(m + 4, hsum_4x_epi32_zmm(accs[16], accs[17], accs[18], accs[19]));
                finish_row(m + 5, hsum_4x_epi32_zmm(accs[20], accs[21], accs[22], accs[23]));
            }
            if (m + 3 < m_end) {
                vnni512_kloop_4x4(
                    Au8 + static_cast<size_t>(m + 0) * K,
                    Au8 + static_cast<size_t>(m + 1) * K,
                    Au8 + static_cast<size_t>(m + 2) * K,
                    Au8 + static_cast<size_t>(m + 3) * K,
                    wp_base, K, accs);
                finish_row(m + 0, hsum_4x_epi32_zmm(accs[0],  accs[1],  accs[2],  accs[3]));
                finish_row(m + 1, hsum_4x_epi32_zmm(accs[4],  accs[5],  accs[6],  accs[7]));
                finish_row(m + 2, hsum_4x_epi32_zmm(accs[8],  accs[9],  accs[10], accs[11]));
                finish_row(m + 3, hsum_4x_epi32_zmm(accs[12], accs[13], accs[14], accs[15]));
                m += 4;
            }
            for (; m < m_end; ++m) {
                const uint8_t* am = Au8 + static_cast<size_t>(m) * K;
                __m512i c0 = _mm512_setzero_si512(), c1 = _mm512_setzero_si512(), c2 = _mm512_setzero_si512(), c3 = _mm512_setzero_si512();
                const int8_t* wp = wp_base;
                for (int32_t k = 0; k < K; k += 64, wp += 256) {
                    __m512i va = _mm512_loadu_si512(am + k);
                    c0 = _mm512_dpbusd_epi32(c0, va, _mm512_load_si512(wp + 0));
                    c1 = _mm512_dpbusd_epi32(c1, va, _mm512_load_si512(wp + 64));
                    c2 = _mm512_dpbusd_epi32(c2, va, _mm512_load_si512(wp + 128));
                    c3 = _mm512_dpbusd_epi32(c3, va, _mm512_load_si512(wp + 192));
                }
                finish_row(m, hsum_4x_epi32_zmm(c0, c1, c2, c3));
            }
            continue;
        }
#endif
#if STS2_HAS_VNNI256
        alignas(32) __m256i accs256[12];
        for (; m + 2 < m_end; m += 3) {
            vnni256_kloop_3x4(
                Au8 + static_cast<size_t>(m + 0) * K,
                Au8 + static_cast<size_t>(m + 1) * K,
                Au8 + static_cast<size_t>(m + 2) * K,
                wp_base, K, accs256);
            finish_row(m + 0, hsum_4x_epi32(accs256[0], accs256[1], accs256[2],  accs256[3]));
            finish_row(m + 1, hsum_4x_epi32(accs256[4], accs256[5], accs256[6],  accs256[7]));
            finish_row(m + 2, hsum_4x_epi32(accs256[8], accs256[9], accs256[10], accs256[11]));
        }
#else
        // Spill-free 2x4 AVX2 microkernel: 8 accs + 2 va + 1 vw + 1 ones + 1 prod = 13 YMMs <= 16!
        const __m256i ones = _mm256_set1_epi16(1);
        for (; m + 1 < m_end; m += 2) {
            const uint8_t* a0 = Au8 + static_cast<size_t>(m + 0) * K;
            const uint8_t* a1 = Au8 + static_cast<size_t>(m + 1) * K;

            __m256i c00 = _mm256_setzero_si256(), c01 = _mm256_setzero_si256(), c02 = _mm256_setzero_si256(), c03 = _mm256_setzero_si256();
            __m256i c10 = _mm256_setzero_si256(), c11 = _mm256_setzero_si256(), c12 = _mm256_setzero_si256(), c13 = _mm256_setzero_si256();

            const int8_t* wp = wp_base;
            for (int32_t k = 0; k < K; k += 32, wp += 128) {
                __m256i va0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + k));
                __m256i va1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(a1 + k));

                __m256i vw;
                vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 0));
                c00 = _mm256_add_epi32(c00, _mm256_madd_epi16(_mm256_maddubs_epi16(va0, vw), ones));
                c10 = _mm256_add_epi32(c10, _mm256_madd_epi16(_mm256_maddubs_epi16(va1, vw), ones));
                vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 32));
                c01 = _mm256_add_epi32(c01, _mm256_madd_epi16(_mm256_maddubs_epi16(va0, vw), ones));
                c11 = _mm256_add_epi32(c11, _mm256_madd_epi16(_mm256_maddubs_epi16(va1, vw), ones));
                vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 64));
                c02 = _mm256_add_epi32(c02, _mm256_madd_epi16(_mm256_maddubs_epi16(va0, vw), ones));
                c12 = _mm256_add_epi32(c12, _mm256_madd_epi16(_mm256_maddubs_epi16(va1, vw), ones));
                vw = _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 96));
                c03 = _mm256_add_epi32(c03, _mm256_madd_epi16(_mm256_maddubs_epi16(va0, vw), ones));
                c13 = _mm256_add_epi32(c13, _mm256_madd_epi16(_mm256_maddubs_epi16(va1, vw), ones));
            }
            finish_row(m + 0, hsum_4x_epi32(c00, c01, c02, c03));
            finish_row(m + 1, hsum_4x_epi32(c10, c11, c12, c13));
        }
#endif
        for (; m < m_end; ++m) {
            const uint8_t* am = Au8 + static_cast<size_t>(m) * K;
            __m256i c0 = _mm256_setzero_si256(), c1 = _mm256_setzero_si256(), c2 = _mm256_setzero_si256(), c3 = _mm256_setzero_si256();
            const int8_t* wp = wp_base;
            for (int32_t k = 0; k < K; k += 32, wp += 128) {
                __m256i va = _mm256_load_si256(reinterpret_cast<const __m256i*>(am + k));
                c0 = dpbusd_avx2(c0, va, _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 0)));
                c1 = dpbusd_avx2(c1, va, _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 32)));
                c2 = dpbusd_avx2(c2, va, _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 64)));
                c3 = dpbusd_avx2(c3, va, _mm256_load_si256(reinterpret_cast<const __m256i*>(wp + 96)));
            }
            finish_row(m, hsum_4x_epi32(c0, c1, c2, c3));
        }
    }
#else
    for (int32_t o = o_start; o < o_end; ++o) {
        const int8_t* wo = W + static_cast<size_t>(o) * K;
        const float wsc = Wsc[o], wsum = Wsum[o], b = B[o];
        for (int32_t m = m_start; m < m_end; ++m) {
            const uint8_t* am = Au8 + static_cast<size_t>(m) * K;
            int32_t acc = 0;
            for (int32_t k = 0; k < K; ++k) acc += static_cast<int32_t>(am[k]) * static_cast<int32_t>(wo[k]);
            float y = static_cast<float>(acc) * (Ascale[m] * wsc) + Amin[m] * wsum + b;
            if constexpr (ApplyGelu) y = fast_gelu_scalar(y);
            float* yr = Y + static_cast<size_t>(m) * ldY + o;
            if constexpr (AddResidual) *yr += y;
            else *yr = y;
        }
    }
#endif
}

template <bool AddResidual = false, bool ApplyGelu = false>
static inline void run_linear_i8_mt(
    const uint8_t* Au8, const float* Ascale, const float* Amin,
    int32_t M, const PackedLinearI8& lin,
    float* Y, int32_t ldY, bool use_mt = true)
{
    if (M <= 0) return;
    const int32_t K = lin.in_dim;
    const int32_t N = lin.out_dim;
    if (!use_mt || static_cast<int64_t>(M) * K * N < 400000 || N < 32) {
        gemm_vnni_block<AddResidual, ApplyGelu>(Au8, Ascale, Amin, 0, M, K, lin, Y, ldY, 0, N);
        return;
    }
    // 2D L2-resident (M_tile=128, N_chunk=16/32) work-stealing grid
    const int32_t tile_m  = (M >= 256) ? 128 : M;
    const int32_t n_m     = (M + tile_m - 1) / tile_m;
    const int32_t chunk_n = (N <= 1024) ? 16 : 32;
    const int32_t n_o     = (N + chunk_n - 1) / chunk_n;
    const int32_t total_tasks = n_m * n_o;
    get_gemm_pool().run(total_tasks, [&](int t) {
        const int32_t mi = t / n_o;
        const int32_t oi = t % n_o;
        const int32_t m0 = mi * tile_m;
        const int32_t m1 = std::min(M, m0 + tile_m);
        const int32_t o0 = oi * chunk_n;
        const int32_t o1 = std::min(N, o0 + chunk_n);
        gemm_vnni_block<AddResidual, ApplyGelu>(Au8, Ascale, Amin, m0, m1, K, lin, Y, ldY, o0, o1);
    });
}

// Exact FP32 6x16 register-blocked GEMM (for small projection & policy/value heads)
template <bool AddResidual = false, bool ApplyGelu = false>
static inline void gemm_f32_block(
    const float* A, int32_t M, int32_t K,
    const PackedLinearF32& lin,
    float* Y, int32_t ldY,
    int32_t nb0, int32_t nb_end) noexcept
{
    const int32_t N = lin.out_dim;
    const float* Wp = lin.w_pack.data();
    const float* B = lin.bias.data();

#if defined(__AVX2__)
    int32_t nb = nb0;
    for (; nb + 1 < nb_end; nb += 2) {
        const float* wp0 = Wp + static_cast<size_t>(nb) * K * 8;
        const float* wp1 = wp0 + static_cast<size_t>(K) * 8;
        const __m256 b0 = _mm256_load_ps(B + nb * 8);
        const __m256 b1 = _mm256_load_ps(B + (nb + 1) * 8);
        const int32_t col0 = nb * 8;
        const int32_t col1 = (nb + 1) * 8;
        const bool full1 = (col1 + 8 <= N);

        auto store_row = [&](int32_t r, __m256 v0, __m256 v1) {
            float* yr = Y + static_cast<size_t>(r) * ldY;
            if constexpr (AddResidual) v0 = _mm256_add_ps(v0, _mm256_loadu_ps(yr + col0));
            _mm256_storeu_ps(yr + col0, v0);
            if (full1) {
                if constexpr (AddResidual) v1 = _mm256_add_ps(v1, _mm256_loadu_ps(yr + col1));
                _mm256_storeu_ps(yr + col1, v1);
            } else {
                alignas(32) float tmp[8];
                _mm256_store_ps(tmp, v1);
                for (int32_t j = 0; col1 + j < N; ++j) {
                    if constexpr (AddResidual) yr[col1 + j] += tmp[j];
                    else yr[col1 + j] = tmp[j];
                }
            }
        };

        int32_t m = 0;
        for (; m + 5 < M; m += 6) {
            const float* a0 = A + static_cast<size_t>(m + 0) * K;
            const float* a1 = A + static_cast<size_t>(m + 1) * K;
            const float* a2 = A + static_cast<size_t>(m + 2) * K;
            const float* a3 = A + static_cast<size_t>(m + 3) * K;
            const float* a4 = A + static_cast<size_t>(m + 4) * K;
            const float* a5 = A + static_cast<size_t>(m + 5) * K;
            __m256 c00 = b0, c01 = b1, c10 = b0, c11 = b1, c20 = b0, c21 = b1;
            __m256 c30 = b0, c31 = b1, c40 = b0, c41 = b1, c50 = b0, c51 = b1;
            for (int32_t k = 0; k < K; ++k) {
                __m256 w0 = _mm256_load_ps(wp0 + k * 8);
                __m256 w1 = _mm256_load_ps(wp1 + k * 8);
                __m256 va;
                va = _mm256_broadcast_ss(a0 + k); c00 = _mm256_fmadd_ps(va, w0, c00); c01 = _mm256_fmadd_ps(va, w1, c01);
                va = _mm256_broadcast_ss(a1 + k); c10 = _mm256_fmadd_ps(va, w0, c10); c11 = _mm256_fmadd_ps(va, w1, c11);
                va = _mm256_broadcast_ss(a2 + k); c20 = _mm256_fmadd_ps(va, w0, c20); c21 = _mm256_fmadd_ps(va, w1, c21);
                va = _mm256_broadcast_ss(a3 + k); c30 = _mm256_fmadd_ps(va, w0, c30); c31 = _mm256_fmadd_ps(va, w1, c31);
                va = _mm256_broadcast_ss(a4 + k); c40 = _mm256_fmadd_ps(va, w0, c40); c41 = _mm256_fmadd_ps(va, w1, c41);
                va = _mm256_broadcast_ss(a5 + k); c50 = _mm256_fmadd_ps(va, w0, c50); c51 = _mm256_fmadd_ps(va, w1, c51);
            }
            if constexpr (ApplyGelu) {
                c00 = fast_gelu_avx2(c00); c01 = fast_gelu_avx2(c01);
                c10 = fast_gelu_avx2(c10); c11 = fast_gelu_avx2(c11);
                c20 = fast_gelu_avx2(c20); c21 = fast_gelu_avx2(c21);
                c30 = fast_gelu_avx2(c30); c31 = fast_gelu_avx2(c31);
                c40 = fast_gelu_avx2(c40); c41 = fast_gelu_avx2(c41);
                c50 = fast_gelu_avx2(c50); c51 = fast_gelu_avx2(c51);
            }
            store_row(m + 0, c00, c01); store_row(m + 1, c10, c11); store_row(m + 2, c20, c21);
            store_row(m + 3, c30, c31); store_row(m + 4, c40, c41); store_row(m + 5, c50, c51);
        }
        for (; m < M; ++m) {
            const float* am = A + static_cast<size_t>(m) * K;
            __m256 c0 = b0, c1 = b1;
            for (int32_t k = 0; k < K; ++k) {
                __m256 va = _mm256_broadcast_ss(am + k);
                c0 = _mm256_fmadd_ps(va, _mm256_load_ps(wp0 + k * 8), c0);
                c1 = _mm256_fmadd_ps(va, _mm256_load_ps(wp1 + k * 8), c1);
            }
            if constexpr (ApplyGelu) { c0 = fast_gelu_avx2(c0); c1 = fast_gelu_avx2(c1); }
            store_row(m, c0, c1);
        }
    }
    for (; nb < nb_end; ++nb) {
        const float* wp0 = Wp + static_cast<size_t>(nb) * K * 8;
        const __m256 b0 = _mm256_load_ps(B + nb * 8);
        const int32_t col0 = nb * 8;
        const bool full0 = (col0 + 8 <= N);
        for (int32_t m = 0; m < M; ++m) {
            const float* am = A + static_cast<size_t>(m) * K;
            __m256 c0 = b0;
            for (int32_t k = 0; k < K; ++k) c0 = _mm256_fmadd_ps(_mm256_broadcast_ss(am + k), _mm256_load_ps(wp0 + k * 8), c0);
            if constexpr (ApplyGelu) c0 = fast_gelu_avx2(c0);
            float* ym = Y + static_cast<size_t>(m) * ldY;
            if (full0) {
                if constexpr (AddResidual) c0 = _mm256_add_ps(c0, _mm256_loadu_ps(ym + col0));
                _mm256_storeu_ps(ym + col0, c0);
            } else {
                alignas(32) float tmp[8];
                _mm256_store_ps(tmp, c0);
                for (int32_t j = 0; col0 + j < N; ++j) {
                    if constexpr (AddResidual) ym[col0 + j] += tmp[j];
                    else ym[col0 + j] = tmp[j];
                }
            }
        }
    }
#else
    for (int32_t nb = nb0; nb < nb_end; ++nb) {
        const float* wp0 = Wp + static_cast<size_t>(nb) * K * 8;
        const int32_t col0 = nb * 8;
        const int32_t jlim = std::min<int32_t>(8, N - col0);
        for (int32_t m = 0; m < M; ++m) {
            const float* am = A + static_cast<size_t>(m) * K;
            float acc[8];
            for (int32_t j = 0; j < jlim; ++j) acc[j] = B[col0 + j];
            for (int32_t k = 0; k < K; ++k) {
                float a = am[k];
                const float* wk = wp0 + k * 8;
                for (int32_t j = 0; j < jlim; ++j) acc[j] += a * wk[j];
            }
            float* ym = Y + static_cast<size_t>(m) * ldY + col0;
            for (int32_t j = 0; j < jlim; ++j) {
                float v = acc[j];
                if constexpr (ApplyGelu) v = fast_gelu_scalar(v);
                if constexpr (AddResidual) ym[j] += v;
                else ym[j] = v;
            }
        }
    }
#endif
}

template <bool AddResidual = false, bool ApplyGelu = false>
static inline void run_linear_f32_mt(
    const float* A, int32_t M, const PackedLinearF32& lin,
    float* Y, int32_t ldY, bool use_mt = true)
{
    if (M <= 0) return;
    int32_t K = lin.in_dim;
    int32_t n_blocks = lin.n_blocks;
    if (!use_mt || static_cast<int64_t>(M) * K * lin.out_dim < 500000 || n_blocks < 8) {
        gemm_f32_block<AddResidual, ApplyGelu>(A, M, K, lin, Y, ldY, 0, n_blocks);
        return;
    }
    int32_t n_chunks = (n_blocks + 3) / 4;
    get_gemm_pool().run(n_chunks, [&](int c) {
        int32_t nb0 = c * 4;
        int32_t nb1 = std::min(n_blocks, nb0 + 4);
        gemm_f32_block<AddResidual, ApplyGelu>(A, M, K, lin, Y, ldY, nb0, nb1);
    });
}

inline bool read_tensor_exact(FILE* fp, std::vector<float>& out, size_t expected_numel) {
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, fp) != 1) return false;
    if (static_cast<size_t>(n) != expected_numel) return false;
    out.resize(n);
    if (n > 0 && std::fread(out.data(), 4, n, fp) != n) return false;
    return true;
}

static inline void rmsnorm_batch(
    const float* X, int32_t M, int32_t D,
    const float* W, float* Y, float eps = 1e-6f) noexcept
{
    const float inv_d = 1.0f / static_cast<float>(D);
    for (int32_t m = 0; m < M; ++m) {
        const float* x = X + static_cast<size_t>(m) * D;
        float* y = Y + static_cast<size_t>(m) * D;
        float sum_sq = 0.0f;
#if defined(__AVX2__)
        __m256 acc = _mm256_setzero_ps();
        int32_t j = 0;
        for (; j + 7 < D; j += 8) {
            __m256 v = _mm256_loadu_ps(x + j);
            acc = _mm256_fmadd_ps(v, v, acc);
        }
        sum_sq = hsum256(acc);
        for (; j < D; ++j) sum_sq += x[j] * x[j];
        const float inv_rms = 1.0f / std::sqrt(sum_sq * inv_d + eps);
        const __m256 vinv = _mm256_set1_ps(inv_rms);
        j = 0;
        for (; j + 7 < D; j += 8) {
            __m256 v = _mm256_loadu_ps(x + j);
            __m256 w = _mm256_loadu_ps(W + j);
            _mm256_storeu_ps(y + j, _mm256_mul_ps(_mm256_mul_ps(v, vinv), w));
        }
        for (; j < D; ++j) y[j] = x[j] * inv_rms * W[j];
#else
        for (int32_t j = 0; j < D; ++j) sum_sq += x[j] * x[j];
        const float inv_rms = 1.0f / std::sqrt(sum_sq * inv_d + eps);
        for (int32_t j = 0; j < D; ++j) y[j] = x[j] * inv_rms * W[j];
#endif
    }
}

static inline void rmsnorm_batch_mt(
    const float* X, int32_t M, int32_t D,
    const float* W, float* Y, bool use_mt, float eps = 1e-6f) noexcept
{
    if (!use_mt || M < 16) {
        rmsnorm_batch(X, M, D, W, Y, eps);
        return;
    }
    const int32_t chunk = (M <= 64) ? 4 : 16;
    const int32_t n_chunks = (M + chunk - 1) / chunk;
    get_gemm_pool().run(n_chunks, [&](int c) {
        const int32_t m0 = c * chunk;
        const int32_t mc = std::min(chunk, M - m0);
        rmsnorm_batch(X + static_cast<size_t>(m0) * D, mc, D, W, Y + static_cast<size_t>(m0) * D, eps);
    });
}

// Fused RMSNorm + Asymmetric UINT8 Quantization (zero intermediate DRAM writes/reads, bit-exact!)
static inline void rmsnorm_quant_u8_block(
    const float* X, int32_t M, int32_t D, const float* W,
    uint8_t* out_u8, float* out_scale, float* out_min, float eps = 1e-6f) noexcept
{
    if (D > 2048 || (D & 31) != 0) {
        std::vector<float> tmp(static_cast<size_t>(M) * D);
        rmsnorm_batch(X, M, D, W, tmp.data(), eps);
        quantize_rows_u8_avx2(tmp.data(), M, D, out_u8, out_scale, out_min);
        return;
    }
    const float inv_d = 1.0f / static_cast<float>(D);
    alignas(64) float row[2048];
    for (int32_t m = 0; m < M; ++m) {
        const float* x = X + static_cast<size_t>(m) * D;
#if defined(__AVX2__)
        __m256 acc = _mm256_setzero_ps();
        for (int32_t j = 0; j < D; j += 8) {
            __m256 v = _mm256_loadu_ps(x + j);
            acc = _mm256_fmadd_ps(v, v, acc);
        }
        const float inv_rms = 1.0f / std::sqrt(hsum256(acc) * inv_d + eps);
        const __m256 vinv = _mm256_set1_ps(inv_rms);
        __m256 vmin = _mm256_set1_ps(1e30f);
        __m256 vmax = _mm256_set1_ps(-1e30f);
        for (int32_t j = 0; j < D; j += 8) {
            __m256 y = _mm256_mul_ps(_mm256_mul_ps(_mm256_loadu_ps(x + j), vinv), _mm256_loadu_ps(W + j));
            _mm256_store_ps(row + j, y);
            vmin = _mm256_min_ps(vmin, y);
            vmax = _mm256_max_ps(vmax, y);
        }
        alignas(32) float tmin[8], tmax[8];
        _mm256_store_ps(tmin, vmin);
        _mm256_store_ps(tmax, vmax);
        float amin = tmin[0], amax = tmax[0];
        for (int i = 1; i < 8; ++i) {
            if (tmin[i] < amin) amin = tmin[i];
            if (tmax[i] > amax) amax = tmax[i];
        }
        quantize_row_from_minmax_u8(row, D, amin, amax, out_u8 + static_cast<size_t>(m) * D, out_scale[m], out_min[m]);
#else
        float sum_sq = 0.0f;
        for (int32_t j = 0; j < D; ++j) sum_sq += x[j] * x[j];
        const float inv_rms = 1.0f / std::sqrt(sum_sq * inv_d + eps);
        float amin = 1e30f, amax = -1e30f;
        for (int32_t j = 0; j < D; ++j) {
            float y = x[j] * inv_rms * W[j];
            row[j] = y;
            if (y < amin) amin = y;
            if (y > amax) amax = y;
        }
        quantize_row_from_minmax_u8(row, D, amin, amax, out_u8 + static_cast<size_t>(m) * D, out_scale[m], out_min[m]);
#endif
    }
}

static inline void rmsnorm_quant_u8_mt(
    const float* X, int32_t M, int32_t D, const float* W,
    uint8_t* out_u8, float* out_scale, float* out_min, bool use_mt, float eps = 1e-6f) noexcept
{
    if (!use_mt || M < 16) {
        rmsnorm_quant_u8_block(X, M, D, W, out_u8, out_scale, out_min, eps);
        return;
    }
    const int32_t chunk = (M <= 64) ? 4 : 16;
    const int32_t n_chunks = (M + chunk - 1) / chunk;
    get_gemm_pool().run(n_chunks, [&](int c) {
        const int32_t m0 = c * chunk;
        const int32_t mc = std::min(chunk, M - m0);
        rmsnorm_quant_u8_block(
            X + static_cast<size_t>(m0) * D, mc, D, W,
            out_u8 + static_cast<size_t>(m0) * D, out_scale + m0, out_min + m0, eps);
    });
}

static inline float exact_silu_scalar(float x) noexcept {
    return x / (1.0f + std::exp(-x));
}

static inline void silu_inplace(float* X, int32_t N) noexcept {
#if defined(__AVX2__)
    const __m256 vzero = _mm256_setzero_ps();
    const __m256 vone = _mm256_set1_ps(1.0f);
    int32_t i = 0;
    for (; i + 7 < N; i += 8) {
        __m256 x = _mm256_loadu_ps(X + i);
        __m256 e = fast_exp_avx2(_mm256_sub_ps(vzero, x));
        __m256 y = _mm256_div_ps(x, _mm256_add_ps(vone, e));
        _mm256_storeu_ps(X + i, y);
    }
    for (; i < N; ++i) X[i] = exact_silu_scalar(X[i]);
#else
    for (int32_t i = 0; i < N; ++i) X[i] = exact_silu_scalar(X[i]);
#endif
}

// SwiGLU activation: gate_up [M, 2 * d_ff] -> out [M, d_ff] = silu(gate) * up
static inline void swiglu_batch(
    const float* gate_up, int32_t M, int32_t d_ff, float* out) noexcept
{
#if defined(__AVX2__)
    const __m256 vzero = _mm256_setzero_ps();
    const __m256 vone = _mm256_set1_ps(1.0f);
    for (int32_t m = 0; m < M; ++m) {
        const float* g = gate_up + static_cast<size_t>(m) * (2 * d_ff);
        const float* u = g + d_ff;
        float* o = out + static_cast<size_t>(m) * d_ff;
        int32_t j = 0;
        for (; j + 7 < d_ff; j += 8) {
            __m256 vg = _mm256_loadu_ps(g + j);
            __m256 vu = _mm256_loadu_ps(u + j);
            __m256 e = fast_exp_avx2(_mm256_sub_ps(vzero, vg));
            __m256 sg = _mm256_div_ps(vg, _mm256_add_ps(vone, e));
            _mm256_storeu_ps(o + j, _mm256_mul_ps(sg, vu));
        }
        for (; j < d_ff; ++j) o[j] = exact_silu_scalar(g[j]) * u[j];
    }
#else
    for (int32_t m = 0; m < M; ++m) {
        const float* g = gate_up + static_cast<size_t>(m) * (2 * d_ff);
        const float* u = g + d_ff;
        float* o = out + static_cast<size_t>(m) * d_ff;
        for (int32_t j = 0; j < d_ff; ++j) o[j] = exact_silu_scalar(g[j]) * u[j];
    }
#endif
}

static inline void swiglu_batch_mt(
    const float* gate_up, int32_t M, int32_t d_ff, float* out, bool use_mt) noexcept
{
    if (!use_mt || M < 8) {
        swiglu_batch(gate_up, M, d_ff, out);
        return;
    }
    const int32_t chunk = (M <= 64) ? 4 : 16;
    const int32_t n_chunks = (M + chunk - 1) / chunk;
    get_gemm_pool().run(n_chunks, [&](int c) {
        const int32_t m0 = c * chunk;
        const int32_t mc = std::min(chunk, M - m0);
        swiglu_batch(
            gate_up + static_cast<size_t>(m0) * (2 * d_ff), mc, d_ff,
            out + static_cast<size_t>(m0) * d_ff);
    });
}

// Fused SwiGLU + Asymmetric UINT8 Quantization (eliminates 100% of ff_act FP32 DRAM traffic!)
static inline void swiglu_quant_u8_block(
    const float* gate_up, int32_t M, int32_t d_ff,
    uint8_t* out_u8, float* out_scale, float* out_min) noexcept
{
    if (d_ff > 4096 || (d_ff & 31) != 0) {
        std::vector<float> tmp(static_cast<size_t>(M) * d_ff);
        swiglu_batch(gate_up, M, d_ff, tmp.data());
        quantize_rows_u8_avx2(tmp.data(), M, d_ff, out_u8, out_scale, out_min);
        return;
    }
    alignas(64) float row[4096];
#if defined(__AVX2__)
    const __m256 vzero = _mm256_setzero_ps();
    const __m256 vone = _mm256_set1_ps(1.0f);
    const __m256 vtwo = _mm256_set1_ps(2.0f);
    for (int32_t m = 0; m < M; ++m) {
        const float* g = gate_up + static_cast<size_t>(m) * (2 * d_ff);
        const float* u = g + d_ff;
        __m256 vmin = _mm256_set1_ps(1e30f);
        __m256 vmax = _mm256_set1_ps(-1e30f);
        for (int32_t j = 0; j < d_ff; j += 8) {
            __m256 vg = _mm256_loadu_ps(g + j);
            __m256 vu = _mm256_loadu_ps(u + j);
            __m256 e = fast_exp_avx2(_mm256_sub_ps(vzero, vg));
            // 1 Newton-Raphson refined rcp (23-bit exact, ~3x faster throughput than vdivps!)
            __m256 den = _mm256_add_ps(vone, e);
            __m256 rcp = _mm256_rcp_ps(den);
            rcp = _mm256_mul_ps(rcp, _mm256_fnmadd_ps(den, rcp, vtwo));
            __m256 y = _mm256_mul_ps(_mm256_mul_ps(vg, rcp), vu);
            _mm256_store_ps(row + j, y);
            vmin = _mm256_min_ps(vmin, y);
            vmax = _mm256_max_ps(vmax, y);
        }
        alignas(32) float tmin[8], tmax[8];
        _mm256_store_ps(tmin, vmin);
        _mm256_store_ps(tmax, vmax);
        float amin = tmin[0], amax = tmax[0];
        for (int i = 1; i < 8; ++i) {
            if (tmin[i] < amin) amin = tmin[i];
            if (tmax[i] > amax) amax = tmax[i];
        }
        quantize_row_from_minmax_u8(row, d_ff, amin, amax, out_u8 + static_cast<size_t>(m) * d_ff, out_scale[m], out_min[m]);
    }
#else
    for (int32_t m = 0; m < M; ++m) {
        const float* g = gate_up + static_cast<size_t>(m) * (2 * d_ff);
        const float* u = g + d_ff;
        float amin = 1e30f, amax = -1e30f;
        for (int32_t j = 0; j < d_ff; ++j) {
            float y = exact_silu_scalar(g[j]) * u[j];
            row[j] = y;
            if (y < amin) amin = y;
            if (y > amax) amax = y;
        }
        quantize_row_from_minmax_u8(row, d_ff, amin, amax, out_u8 + static_cast<size_t>(m) * d_ff, out_scale[m], out_min[m]);
    }
#endif
}

static inline void swiglu_quant_u8_mt(
    const float* gate_up, int32_t M, int32_t d_ff,
    uint8_t* out_u8, float* out_scale, float* out_min, bool use_mt) noexcept
{
    if (!use_mt || M < 8) {
        swiglu_quant_u8_block(gate_up, M, d_ff, out_u8, out_scale, out_min);
        return;
    }
    const int32_t chunk = (M <= 64) ? 4 : 16;
    const int32_t n_chunks = (M + chunk - 1) / chunk;
    get_gemm_pool().run(n_chunks, [&](int c) {
        const int32_t m0 = c * chunk;
        const int32_t mc = std::min(chunk, M - m0);
        swiglu_quant_u8_block(
            gate_up + static_cast<size_t>(m0) * (2 * d_ff), mc, d_ff,
            out_u8 + static_cast<size_t>(m0) * d_ff, out_scale + m0, out_min + m0);
    });
}

struct E2Ev2Block {
    std::vector<float> norm1_w;
    std::vector<float> q_norm_w;  // [head_dim] if qk_norm else empty
    std::vector<float> k_norm_w;  // [head_dim] if qk_norm else empty
    std::vector<float> norm2_w;

    // Exact FP32 path (used when !use_int8)
    PackedLinearF32 qkv_f32;
    PackedLinearF32 proj_f32;
    PackedLinearF32 gate_up_f32;
    PackedLinearF32 down_f32;

    // Optional Hybrid INT8 AVX-VNNI/AVX2 path (used when use_int8)
    PackedLinearI8 qkv_i8;
    PackedLinearI8 proj_i8;
    PackedLinearI8 gate_up_i8;
    PackedLinearI8 down_i8;
};

struct E2Ev4CandDecoderBlock {
    // 1. Masked Candidate Self-Attention
    std::vector<float> sa_norm_w;
    std::vector<float> sa_q_norm_w;  // [head_dim] if qk_norm
    std::vector<float> sa_k_norm_w;  // [head_dim] if qk_norm
    PackedLinearF32 sa_qkv_f32;
    PackedLinearF32 sa_proj_f32;
    PackedLinearI8  sa_qkv_i8;
    PackedLinearI8  sa_proj_i8;

    // 2. Candidate -> Full-Board Cross-Attention
    std::vector<float> ca_q_norm_in_w;
    std::vector<float> ca_q_norm_w;  // [head_dim] if qk_norm
    std::vector<float> ca_k_norm_w;  // [head_dim] if qk_norm
    PackedLinearF32 ca_q_proj_f32;
    PackedLinearF32 ca_kv_proj_f32;
    PackedLinearF32 ca_proj_f32;
    PackedLinearI8  ca_q_proj_i8;
    PackedLinearI8  ca_kv_proj_i8;
    PackedLinearI8  ca_proj_i8;

    // 3. SwiGLU FFN
    std::vector<float> ffn_norm_w;
    PackedLinearF32 gate_up_f32;
    PackedLinearF32 down_f32;
    PackedLinearI8  gate_up_i8;
    PackedLinearI8  down_i8;
};

struct E2Ev2PointerScorer {
    PackedLinearF32 fc1;
    std::vector<float> norm1_w;
    PackedLinearF32 fc2;
    PackedLinearF32 out;
};

struct E2Ev2ValueHead {
    PackedLinearF32 fc0;
    std::vector<float> norm1_w;
    PackedLinearF32 fc3;
};


} // namespace sts2
