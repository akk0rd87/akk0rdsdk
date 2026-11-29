#ifndef __AKK0RD_SDK_ANDROID_JAVA_UTF8_STRING_H__
#define __AKK0RD_SDK_ANDROID_JAVA_UTF8_STRING_H__

#include <jni.h>
#include "android_jni_ref.h"

// A Java string made from UTF-8 text, freed (DeleteLocalRef) in the destructor. Kept for the existing callers; new code
// may use AndroidJavaString / AndroidLocalRef (android_jni_ref.h). It cannot be copied: a copy used to free the same
// reference twice.
class AndroidJavaUTF8String {
public:
    AndroidJavaUTF8String(JNIEnv* jniEnvironment, const char* cString) : javaString(jniEnvironment, jniEnvironment->NewStringUTF(cString)) {}

    jstring get() const { return javaString.get(); }

private:
    AndroidLocalRef<jstring> javaString;
};

#endif
