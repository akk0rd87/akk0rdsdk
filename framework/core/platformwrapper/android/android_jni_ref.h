#ifndef __AKK0RD_SDK_ANDROID_JNI_REF_H__
#define __AKK0RD_SDK_ANDROID_JNI_REF_H__

#include <jni.h>
#include <string>
#include <string_view>

// RAII wrappers for JNI local references and strings.
//
// The SDL main thread is a native thread that was attached once and never returns to Java. Local references made
// on it are therefore not freed by a return to Java: a forgotten one stays, and the local reference table keeps
// growing until the process is killed ("local reference table overflow"). The objects below free their reference
// when they go out of scope, however the scope is left (an early return, a failed check).
//
// They cannot be copied: two copies would free the same reference twice. They can be moved.

// Any local reference: jclass, jstring, jobject, jbyteArray, jobjectArray... DeleteLocalRef in the destructor.
template <typename T>
class AndroidLocalRef {
public:
    AndroidLocalRef(JNIEnv* env, T ref) : env(env), ref(ref) {}
    ~AndroidLocalRef() {
        if (ref) {
            env->DeleteLocalRef(ref);
        }
    }
    AndroidLocalRef(const AndroidLocalRef&) = delete;
    AndroidLocalRef& operator=(const AndroidLocalRef&) = delete;
    AndroidLocalRef(AndroidLocalRef&& other) noexcept : env(other.env), ref(other.ref) { other.ref = nullptr; }
    AndroidLocalRef& operator=(AndroidLocalRef&&) = delete;

    T get() const { return ref; }
    explicit operator bool() const { return ref != nullptr; }

private:
    JNIEnv* env;
    T ref;
};

// A Java string made from UTF-8 text, for as long as the object lives.
inline AndroidLocalRef<jstring> AndroidJavaString(JNIEnv* env, const char* text) {
    return AndroidLocalRef<jstring>(env, env->NewStringUTF(text));
}
inline AndroidLocalRef<jstring> AndroidJavaString(JNIEnv* env, const std::string& text) {
    return AndroidJavaString(env, text.c_str());
}

// The UTF-8 text of a Java string; given back to Java (ReleaseStringUTFChars) in the destructor.
class AndroidUTF8Chars {
public:
    AndroidUTF8Chars(JNIEnv* env, jstring s) : env(env), s(s), chars(s ? env->GetStringUTFChars(s, nullptr) : nullptr) {}
    ~AndroidUTF8Chars() {
        if (chars) {
            env->ReleaseStringUTFChars(s, chars);
        }
    }
    AndroidUTF8Chars(const AndroidUTF8Chars&) = delete;
    AndroidUTF8Chars& operator=(const AndroidUTF8Chars&) = delete;

    explicit operator bool() const { return chars != nullptr; }
    const char* c_str() const { return chars ? chars : ""; }
    std::string_view view() const { return chars ? std::string_view(chars) : std::string_view(); }

private:
    JNIEnv* env;
    jstring s;
    const char* chars;
};

// A Java exception the last call left (the Java method threw): printed to the log (ExceptionDescribe) and cleared,
// true if there was one. A JNI call with one pending aborts a debug build, and in a release build its result is
// undefined.
inline bool AndroidJavaExceptionCleared(JNIEnv* env) {
    if (!env->ExceptionCheck()) {
        return false;
    }
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

// The String a static Java method returns, as std::string: the reference and the chars given back, a null as "", a
// Java exception cleared (a JNI call with one pending aborts a debug build).
inline std::string AndroidJavaStringResult(JNIEnv* env, jclass cls, jmethodID method) {
    if (!cls || !method) {
        return std::string();
    }
    const AndroidLocalRef<jstring> s(env, static_cast<jstring>(env->CallStaticObjectMethod(cls, method)));
    if (AndroidJavaExceptionCleared(env)) {
        return std::string();
    }
    const AndroidUTF8Chars chars(env, s.get());
    return std::string(chars.view());
}

#endif
