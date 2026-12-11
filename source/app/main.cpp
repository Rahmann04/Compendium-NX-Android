#include <borealis.hpp>

#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <string>
#include <exception>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <SDL.h>
#include <SDL_system.h>
#include <jni.h>
#endif

#include "app_state.hpp"
#include "debug_script.hpp"
#include "main_activity.hpp"
#include "platform.hpp"
#include "runtime_log.hpp"
#include "ui.hpp"

namespace app {

void writeRuntimeLog(const char* level, const char* stage, const char* message) {
#ifdef __ANDROID__
    JNIEnv* env = reinterpret_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) return;
    jclass logger = env->FindClass("com/borealis/demo/CompendiumLogger");
    if (!logger) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    jmethodID method = env->GetStaticMethodID(
        logger, "logNative",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V"
    );
    if (!method) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(logger);
        return;
    }
    jstring javaLevel = env->NewStringUTF(level ? level : "INFO");
    if (!javaLevel || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(logger);
        return;
    }
    jstring javaStage = env->NewStringUTF(stage ? stage : "NATIVE");
    if (!javaStage || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(javaLevel);
        env->DeleteLocalRef(logger);
        return;
    }
    jstring javaMessage = env->NewStringUTF(message ? message : "");
    if (!javaMessage || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(javaLevel);
        env->DeleteLocalRef(javaStage);
        env->DeleteLocalRef(logger);
        return;
    }
    env->CallStaticVoidMethod(logger, method, javaLevel, javaStage, javaMessage);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(javaLevel);
    env->DeleteLocalRef(javaStage);
    env->DeleteLocalRef(javaMessage);
    env->DeleteLocalRef(logger);
#else
    (void)level;
    (void)stage;
    (void)message;
#endif
}

}  // namespace app

namespace {

#ifdef __ANDROID__
void SDLCALL sdlLogCallback(void*, int category,
                            SDL_LogPriority priority, const char* message) {
    const char* level = "INFO";
    if (priority >= SDL_LOG_PRIORITY_ERROR) level = "ERROR";
    else if (priority >= SDL_LOG_PRIORITY_WARN) level = "WARN";
    else if (priority <= SDL_LOG_PRIORITY_DEBUG) level = "DEBUG";
    char entry[2048];
    std::snprintf(entry, sizeof(entry), "category=%d %s",
                  category, message ? message : "");
    app::writeRuntimeLog(level, "SDL", entry);
}
#endif

}

int main(int argc, char* argv[]) {
    app::writeRuntimeLog("INFO", "MAIN", "MAIN_ENTERED");

#ifdef __ANDROID__
    SDL_LogSetOutputFunction(sdlLogCallback, nullptr);
    app::writeRuntimeLog("INFO", "SDL", "SDL_LOG_CAPTURE_ENABLED");
#endif

    try {
#ifdef __ANDROID__
        const char* internalStorage = SDL_AndroidGetInternalStoragePath();
        if (!internalStorage || !*internalStorage || chdir(internalStorage) != 0)
            throw std::runtime_error("Cannot enter app internal storage.");

        struct stat resourceStatus {};
        if (stat("resources", &resourceStatus) != 0 ||
            !S_ISDIR(resourceStatus.st_mode))
            throw std::runtime_error("App resources directory is missing.");

        app::writeRuntimeLog("INFO", "ANDROID_STORAGE", "ANDROID_RESOURCE_CWD_READY");
#endif

        for (int i = 1; i < argc; i++) {
            if (std::strcmp(argv[i], "-d") == 0)
                brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
            if (std::strcmp(argv[i], "-v") == 0)
                brls::Application::enableDebuggingView(true);
        }

        app::writeRuntimeLog("INFO", "BOREALIS", "BOREALIS_INIT_START");
        if (!brls::Application::init()) {
            app::writeRuntimeLog("FATAL", "BOREALIS", "BOREALIS_INIT_FAILED");
            brls::Logger::error("Unable to init Borealis application");
            return EXIT_FAILURE;
        }
        app::writeRuntimeLog("INFO", "BOREALIS", "BOREALIS_INIT_SUCCESS");

        app::writeRuntimeLog("INFO", "WINDOW", "WINDOW_CREATE_BEGIN");
        brls::Application::createWindow(APP_TITLE);
        app::writeRuntimeLog("INFO", "WINDOW", "WINDOW_CREATED");

        app::writeRuntimeLog("INFO", "BRAND_FONTS", "BRAND_FONT_LOAD_BEGIN");
        app::ui::loadBrandFonts();
        app::writeRuntimeLog("INFO", "BRAND_FONTS", "BRAND_FONT_LOAD_COMPLETE");

        app::writeRuntimeLog("INFO", "THEME", "THEME_SETUP_BEGIN");
        brls::Application::getPlatform()->setThemeVariant(
            brls::ThemeVariant::DARK);
        app::ui::applyTheme();
        app::writeRuntimeLog("INFO", "THEME", "THEME_SETUP_SUCCESS");
        brls::Application::setGlobalQuit(true);

        app::writeRuntimeLog("INFO", "PLATFORM", "PLATFORM_INIT_START");
        app::platform::init();
        app::writeRuntimeLog("INFO", "PLATFORM", "PLATFORM_INIT_SUCCESS");

        app::writeRuntimeLog("INFO", "APP_STATE", "APP_STATE_INIT_START");
        app::AppState::get().init();
        app::writeRuntimeLog("INFO", "APP_STATE", "APP_STATE_INIT_SUCCESS");

        app::writeRuntimeLog("INFO", "MAIN_ACTIVITY", "MAIN_ACTIVITY_CONSTRUCT_BEGIN");
        auto* mainActivity = new app::MainActivity();
        app::writeRuntimeLog("INFO", "MAIN_ACTIVITY", "MAIN_ACTIVITY_CONSTRUCT_SUCCESS");
        app::writeRuntimeLog("INFO", "MAIN_ACTIVITY", "MAIN_ACTIVITY_PUSH_BEGIN");
        brls::Application::pushActivity(mainActivity);
        app::writeRuntimeLog("INFO", "MAIN_ACTIVITY", "MAIN_ACTIVITY_PUSHED");

        app::debug::startScriptFromEnv();
        app::writeRuntimeLog("INFO", "MAIN_LOOP", "MAIN_LOOP_START");

        while (brls::Application::mainLoop())
            app::debug::afterFrame();

        app::writeRuntimeLog("INFO", "MAIN_LOOP", "MAIN_LOOP_EXIT");

        app::AppState::get().shutdown();
        app::writeRuntimeLog("INFO", "APP_STATE", "APP_STATE_SHUTDOWN");

        app::platform::exit();
        app::writeRuntimeLog("INFO", "PLATFORM", "PLATFORM_EXIT");

        app::writeRuntimeLog("INFO", "MAIN", "MAIN_SUCCESS");
        return EXIT_SUCCESS;

    } catch (const std::exception& error) {
        app::writeRuntimeLog("FATAL", "NATIVE_EXCEPTION", error.what());
        return EXIT_FAILURE;
    } catch (...) {
        app::writeRuntimeLog("FATAL", "NATIVE_EXCEPTION", "UNKNOWN_NATIVE_EXCEPTION");
        return EXIT_FAILURE;
    }
}
