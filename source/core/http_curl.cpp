#include <curl/curl.h>

#include <chrono>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <exception>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "http.hpp"

namespace mm {

namespace {

// Keep Android transfer buffers and range concurrency aligned with the desktop profile.
// Large files use up to four range streams when the server supports them; otherwise the
// existing single-stream fallback remains in place.
#ifdef __ANDROID__
constexpr long kCurlBufferSize = 512L * 1024L;
constexpr long kDnsCacheTimeout = 60L;
constexpr uint64_t kParallelDownloadThreshold = 8ULL * 1024 * 1024;
#else
constexpr long kCurlBufferSize = 512L * 1024L;
constexpr long kDnsCacheTimeout = 600L;
constexpr uint64_t kParallelDownloadThreshold = 8ULL * 1024 * 1024;
#endif

struct CurlGlobal {
    CurlGlobal() { curl_global_init(CURL_GLOBAL_DEFAULT); }
    ~CurlGlobal() { curl_global_cleanup(); }
};

size_t appendToString(char* ptr, size_t size, size_t nmemb, void* userdata) {
    static_cast<std::string*>(userdata)->append(ptr, size * nmemb);
    return size * nmemb;
}

size_t writeToFile(char* ptr, size_t size, size_t nmemb, void* userdata) {
    return std::fwrite(ptr, size, nmemb, static_cast<FILE*>(userdata)) * size;
}

struct RangeWriter {
    int fd;
    uint64_t offset;
    uint64_t expected;
    uint64_t written = 0;
};

size_t writeRangeToFile(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* w = static_cast<RangeWriter*>(userdata);
    if (size && nmemb > SIZE_MAX / size) return 0;
    const size_t bytes = size * nmemb;
    if (w->written > w->expected || bytes > w->expected - w->written) return 0;

    size_t done = 0;
    while (done < bytes) {
        const auto n = pwrite(w->fd, ptr + done, bytes - done,
                              static_cast<off_t>(w->offset + w->written + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return done;
        done += static_cast<size_t>(n);
    }
    w->written += done;
    return done;
}

struct RangeHeader {
    unsigned long long from = 0;
    unsigned long long to = 0;
    unsigned long long total = 0;
    bool valid = false;
};

size_t rangeHeaderCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    if (size && nmemb > SIZE_MAX / size) return 0;
    const size_t bytes = size * nmemb;
    auto* h = static_cast<RangeHeader*>(userdata);
    std::string line(ptr, bytes);
    std::string lower = line;
    for (auto& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (lower.rfind("http/", 0) == 0) *h = RangeHeader{};
    if (lower.rfind("content-range:", 0) == 0) {
        unsigned long long from, to, total;
        if (std::sscanf(lower.c_str() + 14, " bytes %llu-%llu/%llu",
                        &from, &to, &total) == 3) {
            h->from = from;
            h->to = to;
            h->total = total;
            h->valid = true;
        }
    }
    return bytes;
}

// Called about once a second, also while connecting, so cancelAll() stops every request quickly.
struct Progress {
    const std::atomic<bool>* cancelled;
    const DownloadProgressFn* fn = nullptr;
    std::atomic<bool>* localCancelled = nullptr;
    std::mutex* progressMutex = nullptr;
    std::atomic<uint64_t>* workerDone = nullptr;
    size_t workerCount = 0;
    size_t workerIndex = 0;
    uint64_t totalBytes = 0;
    std::atomic<bool>* callbackCancelled = nullptr;
};

int progressCb(void* userdata, curl_off_t dltotal, curl_off_t dlnow, curl_off_t, curl_off_t) {
    auto* p = static_cast<Progress*>(userdata);
    if (*p->cancelled || (p->localCancelled && *p->localCancelled)) return 1;

    if (p->workerDone && p->workerCount) {
        p->workerDone[p->workerIndex].store(static_cast<uint64_t>(dlnow));
    }

    if (p->fn && *p->fn) {
        bool keepGoing = true;
        if (p->progressMutex) {
            std::lock_guard lock(*p->progressMutex);
            uint64_t done = static_cast<uint64_t>(dlnow);
            if (p->workerDone && p->workerCount) {
                done = 0;
                for (size_t i = 0; i < p->workerCount; ++i)
                    done += p->workerDone[i].load();
            }
            keepGoing = (*p->fn)(done, p->totalBytes ? p->totalBytes : static_cast<uint64_t>(dltotal));
        } else {
            keepGoing = (*p->fn)(static_cast<uint64_t>(dlnow), static_cast<uint64_t>(dltotal));
        }
        if (!keepGoing) {
            if (p->callbackCancelled) p->callbackCancelled->store(true);
            if (p->localCancelled) p->localCancelled->store(true);
            return 1;
        }
    }
    return 0;
}

// Shared between all requests (from any thread): DNS answers and TLS sessions, so a burst of
// small requests to the same host skips most of the handshake.
CURLSH* sharedState() {
    // Never destroyed: download threads may still be finishing while the app exits.
    static auto* locks = new std::mutex[CURL_LOCK_DATA_LAST];
    static CURLSH* share = [] {
        CURLSH* s = curl_share_init();
        curl_share_setopt(s, CURLSHOPT_LOCKFUNC, +[](CURL*, curl_lock_data data, curl_lock_access, void*) { locks[data].lock(); });
        curl_share_setopt(s, CURLSHOPT_UNLOCKFUNC, +[](CURL*, curl_lock_data data, void*) { locks[data].unlock(); });
        curl_share_setopt(s, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
        curl_share_setopt(s, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);
        // Not CURL_LOCK_DATA_CONNECT: libcurl doesn't support sharing connections across threads.
        return s;
    }();
    return share;
}

// Handles are kept from request to request: each keeps its connections open, so the next
// request to the same host (most go to GameBanana) skips the TCP and TLS handshakes. On the
// Switch every new TLS connection goes through the system's SSL service and loads the
// certificate list; a page of thumbnails used to start dozens of them at once. A request
// borrows an idle handle (or makes one) and gives it back when done, so there are as many as
// requests ever ran at once.
class Lease {
public:
    Lease() = default;
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    ~Lease() {
        if (!h_) return;
        std::lock_guard lock(mutex());
        idle().push_back(h_);
    }
    // The handle with its options cleared (open connections and caches stay).
    CURL* fresh() {
        if (!h_) {
            std::lock_guard lock(mutex());
            if (!idle().empty()) {
                h_ = idle().back();
                idle().pop_back();
            }
        }
        if (h_)
            curl_easy_reset(h_);
        else
            h_ = curl_easy_init();
        if (!h_) throw std::runtime_error("curl_easy_init failed");
        return h_;
    }

private:
    // Never destroyed: requests may still be finishing while the app exits.
    static std::mutex& mutex() {
        static auto* m = new std::mutex;
        return *m;
    }
    static std::vector<CURL*>& idle() {
        static auto* v = new std::vector<CURL*>;
        return *v;
    }
    CURL* h_ = nullptr;
};

// `progress` must outlive the request.
CURL* makeHandle(Lease& lease, const std::string& url, const std::string& userAgent, const std::string& caBundle, const Progress& progress) {
    if (*progress.cancelled) throw std::runtime_error("cancelled");
    CURL* h = lease.fresh();
    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_BUFFERSIZE, kCurlBufferSize);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);  // required with threads (DNS timeouts use signals otherwise)
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, progressCb);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, &progress);
    curl_easy_setopt(h, CURLOPT_SHARE, sharedState());
    curl_easy_setopt(h, CURLOPT_DNS_CACHE_TIMEOUT, kDnsCacheTimeout);  // Android can change networks; avoid keeping DNS answers stale for too long.
    curl_easy_setopt(h, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(h, CURLOPT_USERAGENT, userAgent.c_str());
#ifdef __ANDROID__
    // Prefer HTTP/2 over TLS when the server supports it; libcurl falls back to HTTP/1.1.
    curl_easy_setopt(h, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
#endif
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 1L);  // abort if stalled for 60s
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");
    // Only web protocols, also after redirects.
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https,http");
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(h, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS | CURLPROTO_HTTP));
    curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
    if (!caBundle.empty()) {
        curl_easy_setopt(h, CURLOPT_CAINFO, caBundle.c_str());
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
    } else {
#ifdef __SWITCH__
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
#endif
    }
    return h;
}

// Failures the network causes rather than the server: worth one more try, which usually works
// (a kept connection the server had closed, a slow lookup, a dropped packet).
bool transient(CURLcode rc) {
    switch (rc) {
        case CURLE_OPERATION_TIMEDOUT:
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_CONNECT:
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_SEND_ERROR:
        case CURLE_RECV_ERROR:
        case CURLE_GOT_NOTHING:
        case CURLE_PARTIAL_FILE:
            return true;
        default:
            return false;
    }
}

// Retry one transient transport failure after a short backoff. Keep the delay
// cancellation-aware so leaving the screen or shutting down does not wait on a timer.
template <typename Attempt>
CURLcode withRetry(const std::atomic<bool>& cancelled, Attempt attempt) {
    auto rc = attempt(0);
    if (rc == CURLE_OK || !transient(rc) || cancelled) return rc;

    for (int waited = 0; waited < 300 && !cancelled; waited += 25)
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    if (cancelled) return rc;
    return attempt(1);
}

void check(CURL* h, CURLcode rc) {
    if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CACERT_BADFILE)
        throw std::runtime_error(std::string("secure connection failed: ") + curl_easy_strerror(rc) +
                                 ". Check the console's date and time.");
    if (rc != CURLE_OK) throw std::runtime_error(std::string("network error: ") + curl_easy_strerror(rc));
    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    if (status < 200 || status >= 300) throw HttpStatusError(status);
}

}  // namespace

CurlHttpClient::CurlHttpClient(std::string userAgent, std::string caBundle)
    : userAgent_(std::move(userAgent)), caBundle_(std::move(caBundle)) {
    static CurlGlobal global;
}

CurlHttpClient::~CurlHttpClient() = default;

std::string CurlHttpClient::get(const std::string& url) {
    Progress prog{&cancelled_};
    std::string body;
    Lease lease;
    CURL* h = nullptr;
    auto rc = withRetry(cancelled_, [&](int) {
        h = makeHandle(lease, url, userAgent_, caBundle_, prog);
        body.clear();
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, appendToString);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &body);
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 60L);
        return curl_easy_perform(h);
    });
    check(h, rc);
    return body;
}

void CurlHttpClient::download(const std::string& url, const fs::path& dest, const DownloadProgressFn& progress) {
    constexpr uint64_t parallelThreshold = kParallelDownloadThreshold;

    fs::create_directories(dest.parent_path());
    auto part = dest;
    part += ".part";

    auto discard = [&] {
        std::error_code ec;
        fs::remove(part, ec);
    };

    auto finish = [&] {
        std::error_code ec;
        fs::remove(dest, ec);
        fs::rename(part, dest);
    };

    auto singleDownload = [&] {
        Progress prog{&cancelled_, &progress};
        FILE* f = nullptr;
        Lease lease;
        CURL* h = nullptr;

        auto cleanup = [&] {
            if (f) std::fclose(f);
            f = nullptr;
            discard();
        };

        try {
            bool started = false;
            auto attempt = [&](int) {
                if (f) std::fclose(f);
                f = std::fopen(part.string().c_str(), "wb");
                if (!f) throw std::runtime_error("cannot write " + part.string());
                std::setvbuf(f, nullptr, _IOFBF, 1 << 18);
                h = makeHandle(lease, url, userAgent_, caBundle_, prog);
                curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeToFile);
                curl_easy_setopt(h, CURLOPT_WRITEDATA, f);
                auto r = curl_easy_perform(h);
                curl_off_t got = 0;
                curl_easy_getinfo(h, CURLINFO_SIZE_DOWNLOAD_T, &got);
                started = got > 0;
                return r;
            };

            auto rc = attempt(0);
            if (rc != CURLE_OK && transient(rc) && !started && !cancelled_)
                rc = attempt(1);
            check(h, rc);

            if (std::fclose(f) != 0) {
                f = nullptr;
                throw std::runtime_error("write failed (SD card full?)");
            }
            f = nullptr;
        } catch (...) {
            cleanup();
            throw;
        }
    };

    if (cancelled_) throw std::runtime_error("cancelled");

    int64_t fileSize = -1;
    std::string finalUrl;
    bool supportsRanges = false;
    try {
        // One 0-0 request supplies size, range support, and the post-redirect URL.
        fileSize = contentLengthAndRange(url, &finalUrl, &supportsRanges);
    } catch (...) {
        if (cancelled_) throw;
    }

    bool parallelDone = false;

    if (fileSize >= static_cast<int64_t>(parallelThreshold) && !cancelled_) {
        try {
            if (supportsRanges && !finalUrl.empty()) {
                const uint64_t total = static_cast<uint64_t>(fileSize);

                // Use file size for the initial concurrency. Later downloads adapt to the
                // last successful parallel transfer's measured throughput.
                size_t connectionCount = total < 32ULL * 1024 * 1024 ? 2
                    : total < 128ULL * 1024 * 1024 ? 3 : 4;
                const uint64_t previousSpeed = lastDownloadSpeedBps_.load();
                if (previousSpeed > 0 && previousSpeed < 512ULL * 1024)
                    connectionCount = std::min<size_t>(connectionCount, 2);
                else if (previousSpeed > 0 && previousSpeed < 3ULL * 1024 * 1024)
                    connectionCount = std::min<size_t>(connectionCount, 3);

                const int fd = ::open(part.string().c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0666);
                if (fd < 0) throw std::runtime_error("cannot create temporary download file");
                if (ftruncate(fd, static_cast<off_t>(total)) != 0) {
                    ::close(fd);
                    discard();
                    throw std::runtime_error("cannot allocate temporary download file");
                }

                std::atomic<bool> localCancelled{false};
                std::atomic<bool> callbackCancelled{false};
                std::vector<std::atomic<uint64_t>> workerDone(connectionCount);
                std::vector<std::atomic<bool>> rangeComplete(connectionCount);
                for (size_t i = 0; i < connectionCount; ++i) {
                    workerDone[i].store(0);
                    rangeComplete[i].store(false);
                }
                std::mutex progressMutex;
                std::vector<std::thread> workers;
                workers.reserve(connectionCount);
                const auto transferStarted = std::chrono::steady_clock::now();

                const uint64_t chunkSize = (total + connectionCount - 1) / connectionCount;

                try {
                    for (size_t i = 0; i < connectionCount; ++i) {
                        const uint64_t from = i * chunkSize;
                        if (from >= total) break;
                        const uint64_t to = std::min(total - 1, from + chunkSize - 1);
                        const uint64_t expected = to - from + 1;

                        workers.emplace_back([&, i, from, to, expected] {
                            try {
                                RangeWriter writer{fd, from, expected};
                                RangeHeader header;
                                Progress prog{&cancelled_};
                                prog.fn = &progress;
                                prog.localCancelled = &localCancelled;
                                prog.progressMutex = &progressMutex;
                                prog.workerDone = workerDone.data();
                                prog.workerCount = connectionCount;
                                prog.workerIndex = i;
                                prog.totalBytes = total;
                                prog.callbackCancelled = &callbackCancelled;

                                Lease lease;
                                CURL* h = nullptr;
                                const auto range = std::to_string(from) + "-" + std::to_string(to);
                                bool rangeDone = false;
                                std::string lastError;

                                // Retry this segment independently. A failed worker must not
                                // cancel healthy workers; each retry overwrites only its own range.
                                for (int attempt = 0; attempt < 3 && !rangeDone; ++attempt) {
                                    if (cancelled_ || localCancelled) break;
                                    writer.written = 0;
                                    header = RangeHeader{};
                                    workerDone[i].store(0);

                                    h = makeHandle(lease, finalUrl, userAgent_, caBundle_, prog);
                                    curl_easy_setopt(h, CURLOPT_RANGE, range.c_str());
                                    curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "identity");
                                    curl_easy_setopt(h, CURLOPT_HTTP_CONTENT_DECODING, 0L);
                                    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, rangeHeaderCb);
                                    curl_easy_setopt(h, CURLOPT_HEADERDATA, &header);
                                    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeRangeToFile);
                                    curl_easy_setopt(h, CURLOPT_WRITEDATA, &writer);
                                    curl_easy_setopt(h, CURLOPT_TIMEOUT, 0L);
                                    const auto rc = curl_easy_perform(h);

                                    long status = 0;
                                    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);

                                    const bool retryableStatus = status == 408 || status == 425 ||
                                        status == 429 || status >= 500;
                                    if (rc != CURLE_OK || retryableStatus) {
                                        lastError = rc != CURLE_OK
                                            ? std::string("range transfer failed: ") + curl_easy_strerror(rc)
                                            : "range server temporarily unavailable (HTTP " + std::to_string(status) + ")";
                                        const bool retryable = retryableStatus ||
                                            (rc != CURLE_OK && transient(rc));
                                        if (retryable && attempt < 2 && !cancelled_ && !localCancelled) {
                                            // Exponential backoff with a small per-worker offset to
                                            // avoid every connection retrying at exactly the same time.
                                            const int delayMs = 300 * (1 << attempt) + static_cast<int>((i * 37) % 120);
                                            for (int waited = 0; waited < delayMs &&
                                                 !cancelled_ && !localCancelled; waited += 25)
                                                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                                            continue;
                                        }
                                        if (retryableStatus) throw HttpStatusError(status);
                                        throw std::runtime_error(lastError);
                                    }

                                    if (status != 206 || !header.valid ||
                                        header.from != from || header.to != to ||
                                        header.total != total || writer.written != expected) {
                                        throw std::runtime_error("server returned an invalid byte range");
                                    }

                                    rangeDone = true;
                                    workerDone[i].store(expected);
                                    rangeComplete[i].store(true);
                                }

                                if (!rangeDone && !cancelled_ && !localCancelled)
                                    throw std::runtime_error(lastError.empty() ? "range transfer was not completed" : lastError);
                            } catch (...) {
                                // Leave this range incomplete; the recovery pass below retries it.
                                // Do not cancel healthy sibling workers for a segment-local failure.
                            }
                        });
                    }
                } catch (...) {
                    localCancelled.store(true);
                    for (auto& worker : workers)
                        if (worker.joinable()) worker.join();
                    ::close(fd);
                    discard();
                    throw;
                }

                for (auto& worker : workers)
                    if (worker.joinable()) worker.join();

                // Recover only incomplete ranges in the same temporary file. Completed
                // ranges remain untouched; a retry starts at that range's first byte.
                if (!cancelled_ && !callbackCancelled && !localCancelled) {
                    for (size_t i = 0; i < connectionCount; ++i) {
                        const uint64_t from = i * chunkSize;
                        if (from >= total) break;
                        const uint64_t to = std::min(total - 1, from + chunkSize - 1);
                        const uint64_t expected = to - from + 1;
                        if (rangeComplete[i].load()) continue;

                        try {
                            RangeWriter writer{fd, from, expected};
                            RangeHeader header;
                            Progress prog{&cancelled_};
                            prog.fn = &progress;
                            prog.localCancelled = &localCancelled;
                            prog.progressMutex = &progressMutex;
                            prog.workerDone = workerDone.data();
                            prog.workerCount = connectionCount;
                            prog.workerIndex = i;
                            prog.totalBytes = total;
                            prog.callbackCancelled = &callbackCancelled;

                            Lease lease;
                            CURL* h = nullptr;
                            const auto range = std::to_string(from) + "-" + std::to_string(to);
                            bool rangeDone = false;

                            for (int attempt = 0; attempt < 3 && !rangeDone; ++attempt) {
                                if (cancelled_ || localCancelled) break;
                                writer.written = 0;
                                header = RangeHeader{};
                                workerDone[i].store(0);

                                h = makeHandle(lease, finalUrl, userAgent_, caBundle_, prog);
                                curl_easy_setopt(h, CURLOPT_RANGE, range.c_str());
                                curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "identity");
                                curl_easy_setopt(h, CURLOPT_HTTP_CONTENT_DECODING, 0L);
                                curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, rangeHeaderCb);
                                curl_easy_setopt(h, CURLOPT_HEADERDATA, &header);
                                curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeRangeToFile);
                                curl_easy_setopt(h, CURLOPT_WRITEDATA, &writer);
                                curl_easy_setopt(h, CURLOPT_TIMEOUT, 0L);
                                const auto rc = curl_easy_perform(h);

                                long status = 0;
                                curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
                                const bool retryableStatus = status == 408 || status == 425 ||
                                    status == 429 || status >= 500;
                                if (rc != CURLE_OK || retryableStatus) {
                                    const bool retryable = retryableStatus ||
                                        (rc != CURLE_OK && transient(rc));
                                    if (retryable && attempt < 2 && !cancelled_ && !localCancelled) {
                                        const int delayMs = 350 * (1 << attempt) +
                                            static_cast<int>((i * 53) % 150);
                                        for (int waited = 0; waited < delayMs &&
                                             !cancelled_ && !localCancelled; waited += 25)
                                            std::this_thread::sleep_for(std::chrono::milliseconds(25));
                                        continue;
                                    }
                                    break;
                                }

                                if (status != 206 || !header.valid ||
                                    header.from != from || header.to != to ||
                                    header.total != total || writer.written != expected)
                                    break;

                                rangeDone = true;
                                workerDone[i].store(expected);
                                rangeComplete[i].store(true);
                            }
                            // An unsuccessful recovery leaves this range incomplete; the
                            // final completeness check safely falls back to a single-stream download.
                        } catch (...) {
                            // Keep the file open and let the final completeness check decide.
                        }
                    }
                }

                const bool cancelled = cancelled_ || callbackCancelled || localCancelled;
                bool allRangesDone = true;
                for (size_t i = 0; i < connectionCount; ++i) {
                    const uint64_t from = i * chunkSize;
                    if (from >= total) break;
                    const uint64_t expected = std::min(total - 1, from + chunkSize - 1) - from + 1;
                    if (!rangeComplete[i].load() || workerDone[i].load() != expected) {
                        allRangesDone = false;
                        break;
                    }
                }
                const bool success = allRangesDone && !cancelled;

                if (::close(fd) != 0 && success) {
                    discard();
                    throw std::runtime_error("failed to close temporary download file");
                }

                if (cancelled) {
                    discard();
                    throw std::runtime_error("cancelled");
                }

                if (success) {
                    parallelDone = true;
                    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - transferStarted).count();
                    if (elapsed > 0)
                        lastDownloadSpeedBps_.store(
                            static_cast<uint64_t>((total * 1000000ULL) / static_cast<uint64_t>(elapsed)));
                } else {
                    discard();
                }
            }
        } catch (...) {
            if (cancelled_) throw;
            discard();
        }
    }

    if (!parallelDone) {
        if (cancelled_) {
            discard();
            throw std::runtime_error("cancelled");
        }
        singleDownload();
    }

    if (cancelled_) {
        discard();
        throw std::runtime_error("cancelled");
    }

    finish();
}
std::string CurlHttpClient::getRange(const std::string& url, uint64_t from, uint64_t to, std::string* finalUrl) {
    struct State {
        std::string body;
        size_t limit;
    } st{{}, static_cast<size_t>(to - from + 1)};
    Progress prog{&cancelled_};
    auto range = std::to_string(from) + "-" + std::to_string(to);
    Lease lease;
    CURL* h = nullptr;
    auto rc = withRetry(cancelled_, [&](int) {
        h = makeHandle(lease, url, userAgent_, caBundle_, prog);
        st.body.clear();
        curl_easy_setopt(h, CURLOPT_RANGE, range.c_str());
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &st);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, +[](char* buf, size_t size, size_t n, void* ud) -> size_t {
            auto* s = static_cast<State*>(ud);
            if (s->body.size() + size * n > s->limit) return 0;  // the whole file is coming: stop
            s->body.append(buf, size * n);
            return size * n;
        });
        return curl_easy_perform(h);
    });
    long status = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    if (rc == CURLE_WRITE_ERROR || (rc == CURLE_OK && status == 200)) throw std::runtime_error("the server doesn't support partial downloads");
    if (rc != CURLE_OK) throw std::runtime_error(std::string("network error: ") + curl_easy_strerror(rc));
    if (status != 206) throw HttpStatusError(status);
    if (finalUrl) {
        char* effective = nullptr;
        curl_easy_getinfo(h, CURLINFO_EFFECTIVE_URL, &effective);
        *finalUrl = effective ? effective : url;
    }
    return st.body;
}

int64_t CurlHttpClient::contentLength(const std::string& url) {
    return contentLengthAndRange(url, nullptr, nullptr);
}

int64_t CurlHttpClient::contentLengthAndRange(const std::string& url,
                                               std::string* finalUrl,
                                               bool* supportsRanges) {
    // A single-byte range request provides the size and verifies range support.
    // If the server ignores Range, stop after a small amount of data and use Content-Length.
    struct State {
        int64_t total = -1, length = -1;
        size_t received = 0;
    } st;
    if (supportsRanges) *supportsRanges = false;
    Progress prog{&cancelled_};
    Lease lease;
    CURL* h = nullptr;
    const auto rc = withRetry(cancelled_, [&](int) {
        st = State{};
        h = makeHandle(lease, url, userAgent_, caBundle_, prog);
        curl_easy_setopt(h, CURLOPT_RANGE, "0-0");
        curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "identity");
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 20L);
        curl_easy_setopt(h, CURLOPT_HEADERDATA, &st);
        curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, +[](char* buf, size_t size, size_t n, void* ud) -> size_t {
            auto* state = static_cast<State*>(ud);
            std::string line(buf, size * n);
            auto lower = line;
            for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (lower.rfind("http/", 0) == 0) *state = State{};
            if (lower.rfind("content-range:", 0) == 0) {
                auto slash = lower.rfind('/');
                if (slash != std::string::npos &&
                    std::isdigit(static_cast<unsigned char>(lower[slash + 1])))
                    state->total = std::stoll(lower.substr(slash + 1));
            }
            if (lower.rfind("content-length:", 0) == 0)
                state->length = std::stoll(lower.substr(15));
            return size * n;
        });
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &st);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, +[](char*, size_t size, size_t n, void* ud) -> size_t {
            auto* state = static_cast<State*>(ud);
            state->received += size * n;
            return state->received > 4096 ? 0 : size * n;
        });
        return curl_easy_perform(h);
    });

    if (rc != CURLE_OK && rc != CURLE_WRITE_ERROR)
        check(h, rc);

    long status = 0;
    if (h) curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
    if (supportsRanges)
        *supportsRanges = status == 206 && st.total > 0 && st.received == 1;
    if (finalUrl && h) {
        char* effective = nullptr;
        curl_easy_getinfo(h, CURLINFO_EFFECTIVE_URL, &effective);
        *finalUrl = effective ? effective : url;
    }
    return st.total > 0 ? st.total : st.length > 1 ? st.length : -1;
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

}  // namespace mm
