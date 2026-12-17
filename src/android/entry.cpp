#include "waterengine/version.hpp"

#include <jni.h>
#include <string>

extern "C" JNIEXPORT jstring JNICALL
Java_org_waterengine_debug_MainActivity_coreVersion(JNIEnv* env, jclass) {
    const std::string version{waterengine::version()};
    return env->NewStringUTF(version.c_str());
}
