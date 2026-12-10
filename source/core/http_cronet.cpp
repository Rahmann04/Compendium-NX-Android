#include "http.hpp"

#ifdef __ANDROID__

#include <jni.h>

#include <atomic>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

namespace mm {
namespace {

JavaVM* gJavaVm = nullptr;
jclass gCronetBridgeClass = nullptr;
std::mutex gJniMutex;

class EnvScope {
public:
    EnvScope() {
        if (!gJavaVm) throw std::runtime_error("Android Java VM is not available");
        const jint state = gJavaVm->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (state == JNI_OK) return;
        if (state != JNI_EDETACHED ||
            gJavaVm->AttachCurrentThread(&env_, nullptr) != JNI_OK) {
            env_ = nullptr;
            throw std::runtime_error("Could not attach network thread to Java VM");
        }
        attached_ = true;
    }

    ~EnvScope() {
        if (attached_ && gJavaVm) gJavaVm->DetachCurrentThread();
    }

    JNIEnv* get() const { return env_; }

private:
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

std::string javaString(JNIEnv* env, jstring value) {
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

[[noreturn]] void throwJavaException(JNIEnv* env) {
    jthrowable exception = env->ExceptionOccurred();
    env->ExceptionClear();
    std::string message = "Cronet request failed";
    if (exception) {
        jclass throwableClass = env->FindClass("java/lang/Throwable");
        if (throwableClass) {
            jmethodID getMessage = env->GetMethodID(
                throwableClass, "getMessage", "()Ljava/lang/String;");
            if (getMessage) {
                auto text = static_cast<jstring>(
                    env->CallObjectMethod(exception, getMessage));
                if (!env->ExceptionCheck() && text) message = javaString(env, text);
                if (text) env->DeleteLocalRef(text);
            }
            env->DeleteLocalRef(throwableClass);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(exception);
    }

    constexpr const char* statusPrefix = "HTTP_STATUS:";
    if (message.rfind(statusPrefix, 0) == 0) {
        try {
            throw HttpStatusError(std::stol(message.substr(std::char_traits<char>::length(statusPrefix))));
        } catch (const HttpStatusError&) {
            throw;
        } catch (...) {
            // Preserve the Java error if its status suffix is malformed.
        }
    }
    throw std::runtime_error(message);
}

jclass bridgeClass(JNIEnv* env) {
    std::lock_guard<std::mutex> lock(gJniMutex);
    if (!gCronetBridgeClass) {
        jclass local = env->FindClass("com/borealis/demo/CronetBridge");
        if (!local) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            throw std::runtime_error("CronetBridge Java class is unavailable");
        }
        gCronetBridgeClass = static_cast<jclass>(env->NewGlobalRef(local));
        env->DeleteLocalRef(local);
        if (!gCronetBridgeClass) throw std::runtime_error("Could not retain CronetBridge class");
    }
    return gCronetBridgeClass;
}

class CronetGetClient {
public:
    explicit CronetGetClient(std::string userAgent)
        : userAgent_(std::move(userAgent)) {}

    std::string get(const std::string& url) {
        if (cancelled_) throw std::runtime_error("cancelled");
        EnvScope scope;
        JNIEnv* env = scope.get();
        jclass bridge = bridgeClass(env);
        jmethodID method = env->GetStaticMethodID(
            bridge, "get", "(Ljava/lang/String;Ljava/lang/String;)[B");
        if (!method) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            throw std::runtime_error("CronetBridge.get method is unavailable");
        }

        jstring jUrl = env->NewStringUTF(url.c_str());
        jstring jAgent = env->NewStringUTF(userAgent_.c_str());
        if (!jUrl || !jAgent) {
            if (jUrl) env->DeleteLocalRef(jUrl);
            if (jAgent) env->DeleteLocalRef(jAgent);
            throw std::runtime_error("Could not allocate Java request arguments");
        }

        auto result = static_cast<jbyteArray>(
            env->CallStaticObjectMethod(bridge, method, jUrl, jAgent));
        env->DeleteLocalRef(jUrl);
        env->DeleteLocalRef(jAgent);
        if (env->ExceptionCheck()) {
            if (cancelled_) {
                env->ExceptionClear();
                throw std::runtime_error("cancelled");
            }
            throwJavaException(env);
        }
        if (!result) throw std::runtime_error("Cronet returned an empty response object");

        const jsize length = env->GetArrayLength(result);
        std::string body(static_cast<size_t>(length), '\0');
        if (length > 0) {
            env->GetByteArrayRegion(result, 0, length,
                reinterpret_cast<jbyte*>(body.data()));
        }
        env->DeleteLocalRef(result);
        if (env->ExceptionCheck()) throwJavaException(env);
        if (cancelled_) throw std::runtime_error("cancelled");
        return body;
    }

    void cancelAll() {
        cancelled_.store(true);
        try {
            EnvScope scope;
            JNIEnv* env = scope.get();
            jclass bridge = bridgeClass(env);
            jmethodID method = env->GetStaticMethodID(bridge, "cancelAll", "()V");
            if (!method) {
                if (env->ExceptionCheck()) env->ExceptionClear();
                return;
            }
            env->CallStaticVoidMethod(bridge, method);
            if (env->ExceptionCheck()) env->ExceptionClear();
        } catch (...) {
            // Shutdown must remain noexcept even if the VM is already stopping.
        }
    }

private:
    std::string userAgent_;
    std::atomic<bool> cancelled_{false};
};

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    gJavaVm = vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
        return JNI_ERR;
    jclass local = env->FindClass("com/borealis/demo/CronetBridge");
    if (!local) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return JNI_ERR;
    }
    gCronetBridgeClass = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
    return gCronetBridgeClass ? JNI_VERSION_1_6 : JNI_ERR;
}

class AndroidHybridHttpClient::Impl {
public:
    Impl(std::string userAgent, std::string caBundle)
        : curl(std::make_unique<CurlHttpClient>(userAgent, std::move(caBundle))),
          cronet(std::make_unique<CronetGetClient>(std::move(userAgent))) {}

    std::unique_ptr<CurlHttpClient> curl;
    std::unique_ptr<CronetGetClient> cronet;
};

AndroidHybridHttpClient::AndroidHybridHttpClient(std::string userAgent, std::string caBundle)
    : impl_(std::make_unique<Impl>(std::move(userAgent), std::move(caBundle))) {}

AndroidHybridHttpClient::~AndroidHybridHttpClient() = default;

std::string AndroidHybridHttpClient::get(const std::string& url) {
    return impl_->cronet->get(url);
}

void AndroidHybridHttpClient::download(const std::string& url, const fs::path& dest,
                                       const DownloadProgressFn& progress) {
    impl_->curl->download(url, dest, progress);
}

int64_t AndroidHybridHttpClient::contentLength(const std::string& url) {
    return impl_->curl->contentLength(url);
}

std::string AndroidHybridHttpClient::getRange(const std::string& url, uint64_t from,
                                              uint64_t to, std::string* finalUrl) {
    return impl_->curl->getRange(url, from, to, finalUrl);
}

void AndroidHybridHttpClient::cancelAll() {
    impl_->cronet->cancelAll();
    impl_->curl->cancelAll();
}

}  // namespace mm

#endif  // __ANDROID__
