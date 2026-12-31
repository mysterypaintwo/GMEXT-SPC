// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// Android: connects the native methods of SPCNative.java to gm_api.cpp.
#include <jni.h>

extern "C" {
double __spc_native_load(const char*, double, double);
double __spc_native_unload();
double __spc_native_start_at(double, double, double);
double __spc_native_start_tick();
double __spc_native_render(char*, double);
double __spc_native_output(double, double, double);
double __spc_native_sfx_play(const char*, double, double, double);
double __spc_native_sfx_stop(double);
double __spc_native_sfx_playing(double);
double __spc_native_sfx_set(double, double, double);
double __spc_native_sfx_set_gain(double);
double __spc_native_set_echo(double);
double __spc_native_set_echo_param(double, double, double);
double __spc_native_echo_param(double);
double __spc_native_set_channel_mute(double, double);
double __spc_native_monitor(char*, double);
double __spc_native_set_gain(double);
double __spc_native_set_normalize(double, double);
double __spc_native_ready();
double __spc_native_normalize_db();
double __spc_native_info_load(const char*, double);
const char* __spc_native_info_string(double);
double __spc_native_info_real(double);
}

namespace {

using D = jdouble;

// Start of a GameMaker buffer, or null. Its reported capacity is not checked,
// because GameMaker only passes on an address.
char* address(JNIEnv* env, jobject buffer) {
    return buffer ? static_cast<char*>(env->GetDirectBufferAddress(buffer)) : nullptr;
}

D load(JNIEnv* env, jclass, jobject file, D size, D loop) {
    const char* data = address(env, file);
    return data ? __spc_native_load(data, size, loop) : 0;
}
D info_load(JNIEnv* env, jclass, jobject file, D size) {
    const char* data = address(env, file);
    return data ? __spc_native_info_load(data, size) : 0;
}
D render(JNIEnv* env, jclass, jobject out, D frames) {
    return __spc_native_render(address(env, out), frames);
}
D sfx_play(JNIEnv* env, jclass, jobject file, D size, D channel, D gain) {
    return __spc_native_sfx_play(address(env, file), size, channel, gain);
}
D monitor(JNIEnv* env, jclass, jobject out, D offset) {
    return __spc_native_monitor(address(env, out), offset);
}
// As bytes, because JNI's own string function needs a special kind of UTF-8.
jbyteArray info_string(JNIEnv* env, jclass, D field) {
    const char* text = __spc_native_info_string(field);
    jsize length = 0;
    while (text[length]) length++;
    jbyteArray bytes = env->NewByteArray(length);
    if (bytes) env->SetByteArrayRegion(bytes, 0, length, reinterpret_cast<const jbyte*>(text));
    return bytes;
}

template <double (*F)()> D call0(JNIEnv*, jclass) { return F(); }
template <double (*F)(double)> D call1(JNIEnv*, jclass, D a) { return F(a); }
template <double (*F)(double, double)> D call2(JNIEnv*, jclass, D a, D b) { return F(a, b); }
template <double (*F)(double, double, double)> D call3(JNIEnv*, jclass, D a, D b, D c) { return F(a, b, c); }

template <class F> JNINativeMethod method(const char* name, const char* signature, F* function) {
    return { name, signature, reinterpret_cast<void*>(function) };
}

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* env;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass target = env->FindClass("com/mysterypaint/spc/SPCNative");
    if (!target) return JNI_ERR;
    const JNINativeMethod methods[] = {
        method("load", "(Ljava/nio/ByteBuffer;DD)D", load),
        method("unload", "()D", call0<__spc_native_unload>),
        method("startAt", "(DDD)D", call3<__spc_native_start_at>),
        method("startTick", "()D", call0<__spc_native_start_tick>),
        method("render", "(Ljava/nio/ByteBuffer;D)D", render),
        method("output", "(DDD)D", call3<__spc_native_output>),
        method("sfxPlay", "(Ljava/nio/ByteBuffer;DDD)D", sfx_play),
        method("sfxStop", "(D)D", call1<__spc_native_sfx_stop>),
        method("sfxPlaying", "(D)D", call1<__spc_native_sfx_playing>),
        method("sfxSet", "(DDD)D", call3<__spc_native_sfx_set>),
        method("sfxSetGain", "(D)D", call1<__spc_native_sfx_set_gain>),
        method("setEcho", "(D)D", call1<__spc_native_set_echo>),
        method("setEchoParam", "(DDD)D", call3<__spc_native_set_echo_param>),
        method("echoParam", "(D)D", call1<__spc_native_echo_param>),
        method("setChannelMute", "(DD)D", call2<__spc_native_set_channel_mute>),
        method("monitor", "(Ljava/nio/ByteBuffer;D)D", monitor),
        method("setGain", "(D)D", call1<__spc_native_set_gain>),
        method("setNormalize", "(DD)D", call2<__spc_native_set_normalize>),
        method("ready", "()D", call0<__spc_native_ready>),
        method("normalizeDb", "()D", call0<__spc_native_normalize_db>),
        method("infoLoad", "(Ljava/nio/ByteBuffer;D)D", info_load),
        method("infoString", "(D)[B", info_string),
        method("infoReal", "(D)D", call1<__spc_native_info_real>),
    };
    return env->RegisterNatives(target, methods, sizeof methods / sizeof *methods) == JNI_OK ? JNI_VERSION_1_6 : JNI_ERR;
}
