#pragma once
#ifndef __AKK0RD_SDK_ANDROID_INAPP_BILLING_H__
#define __AKK0RD_SDK_ANDROID_INAPP_BILLING_H__

#include <jni.h>
#include "android_jni_ref.h"

static jclass    AndroidBillingClass    = nullptr;
static jmethodID midQueryProductDetails = nullptr;
static jmethodID midRestorePurchases    = nullptr;
static jmethodID midPurchaseProdItem    = nullptr;
static jmethodID midConsumeProductItem  = nullptr;

class AndroidBillingManager
{

private:

public:
    static bool Init(JNIEnv* jniEnv);
    static bool QueryProductDetails(JNIEnv* jniEnv, const std::vector<std::string>& ProductSKUList);
    static bool RestorePurchases(JNIEnv* jniEnv);
    static bool PurchaseProdItem(JNIEnv* jniEnv, const char* ProductSKU);
    static bool ConsumeProductItem(JNIEnv* jniEnv, const char* PurchaseToken, const char* ProductSKU);

    //Запрещаем создавать экземпляр класса AndroidBillingManager
    AndroidBillingManager() = delete;
    ~AndroidBillingManager() = delete;
    AndroidBillingManager(AndroidBillingManager& rhs)  = delete; // Копирующий: конструктор
    AndroidBillingManager(AndroidBillingManager&& rhs) = delete; // Перемещающий: конструктор
    AndroidBillingManager& operator= (AndroidBillingManager&& rhs) = delete; // Оператор перемещающего присваивания
};

//----------
//----------
//----------

bool AndroidBillingManager::Init(JNIEnv* jniEnv)
{
    bool Result = true;
    const AndroidLocalRef<jclass> localClass(jniEnv, jniEnv->FindClass("org/akkord/lib/BillingManager"));
    if(!localClass)
    {
        jniEnv->ExceptionClear();  // ClassNotFoundError: the next JNI call with it pending aborts a debug build
        logError("Could not find BillingManager class");
        return false;
    }

    AndroidBillingClass = reinterpret_cast<jclass>(jniEnv->NewGlobalRef(localClass.get()));

    // A method not found leaves NoSuchMethodError pending: cleared at once, or the next JNI call (the next lookup too)
    // aborts a debug build
    const auto method = [jniEnv](const char* name, const char* signature) {
        jmethodID id = jniEnv->GetStaticMethodID(AndroidBillingClass, name, signature);
        if(!id) jniEnv->ExceptionClear();
        return id;
    };

    // Common Initialize method
    jmethodID BillingInit = method("initialize", "()V");
    if(!BillingInit)
    {
        logError("Initialize Java method not Found");
        return false;
    }

    jniEnv->CallStaticVoidMethod(AndroidBillingClass, BillingInit);
    if(AndroidJavaExceptionCleared(jniEnv))
    {
        logError("BillingManager.initialize threw an exception");
        return false;
    }

    midQueryProductDetails = method("queryProductDetails", "([Ljava/lang/String;)V");
    midRestorePurchases    = method("restorePurchases", "()V");
    midPurchaseProdItem    = method("purchaseProdItem", "(Ljava/lang/String;)V");
    midConsumeProductItem  = method("consumeProductItem", "(Ljava/lang/String;Ljava/lang/String;)V");

    if(midQueryProductDetails == nullptr) { Result = false; logError("Java midQueryProductDetails load error"); }
    if(midRestorePurchases    == nullptr) { Result = false; logError("Java midRestorePurchases    load error"); }
    if(midPurchaseProdItem    == nullptr) { Result = false; logError("Java midPurchaseProdItem    load error"); }
    if(midConsumeProductItem  == nullptr) { Result = false; logError("Java midConsumeProductItem  load error"); }

    return Result;
}

bool AndroidBillingManager::QueryProductDetails(JNIEnv* jniEnv, const std::vector<std::string>& ProductSKUList)
{
    //https://communities.ca.com/docs/DOC-99575135
    //jmethodID QueryProductDetails = jniEnv->GetStaticMethodID(AndroidBillingClass, "QueryProductDetails", "([Ljava/lang/String;)V");
    if(!midQueryProductDetails)
    {
        logError("QueryProductDetails Java method not Found");
        return false;
    }

    // Every local reference freed here: on the SDL thread nothing frees them, and the prices are asked again and again
    // (each was left before: the String class, the empty string, the array and a string per product)
    const AndroidLocalRef<jclass> stringClass(jniEnv, jniEnv->FindClass("java/lang/String"));
    const AndroidLocalRef<jobjectArray> Java_array(jniEnv, jniEnv->NewObjectArray(ProductSKUList.size(), stringClass.get(), nullptr));
    if(!Java_array)
    {
        logError("QueryProductDetails: could not make the array of products");
        return false;
    }

    int i = 0;
    for(const auto& v : ProductSKUList) {
        const AndroidLocalRef<jstring> sku = AndroidJavaString(jniEnv, v);
        jniEnv->SetObjectArrayElement(Java_array.get(), i, sku.get());
        ++i;
    }

    jniEnv->CallStaticVoidMethod(AndroidBillingClass, midQueryProductDetails, Java_array.get());
    if(AndroidJavaExceptionCleared(jniEnv))
    {
        logError("BillingManager.queryProductDetails threw an exception");
        return false;
    }
    return true;
}

bool AndroidBillingManager::RestorePurchases(JNIEnv* jniEnv)
{
    if(!midRestorePurchases)
    {
        logError("RestorePurchases Java method not Found");
        return false;
    }

    jniEnv->CallStaticVoidMethod(AndroidBillingClass, midRestorePurchases);
    if(AndroidJavaExceptionCleared(jniEnv))
    {
        logError("BillingManager.restorePurchases threw an exception");
        return false;
    }

    return true;
}

bool AndroidBillingManager::PurchaseProdItem(JNIEnv* jniEnv, const char* ProductSKU)
{
    if(!midPurchaseProdItem)
    {
        logError("PurchaseProdItem Java method not Found");
        return false;
    }

    const AndroidLocalRef<jstring> prod_jstring = AndroidJavaString(jniEnv, ProductSKU);
    jniEnv->CallStaticVoidMethod(AndroidBillingClass, midPurchaseProdItem, prod_jstring.get());
    if(AndroidJavaExceptionCleared(jniEnv))
    {
        logError("BillingManager.purchaseProdItem threw an exception");
        return false;
    }

    return true;
}

bool AndroidBillingManager::ConsumeProductItem(JNIEnv* jniEnv, const char* PurchaseToken, const char* ProductSKU)
{
    if(!midConsumeProductItem)
    {
        logError("ConsumeProductItem Java method not Found");
        return false;
    }

    const AndroidLocalRef<jstring> purch_jstring = AndroidJavaString(jniEnv, PurchaseToken);
    const AndroidLocalRef<jstring> prod_jstring  = AndroidJavaString(jniEnv, ProductSKU);
    jniEnv->CallStaticVoidMethod(AndroidBillingClass, midConsumeProductItem, purch_jstring.get(), prod_jstring.get());
    if(AndroidJavaExceptionCleared(jniEnv))
    {
        logError("BillingManager.consumeProductItem threw an exception");
        return false;
    }

    return true;
}

#endif // __AKK0RD_SDK_ANDROID_INAPP_BILLING_H__