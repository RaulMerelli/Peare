#include "ApkSignatureCrypto.h"

#include <QCryptographicHash>

#include <algorithm>
#include <cstdint>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#elif defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <jni.h>
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include <openssl/evp.h>
#include <openssl/x509.h>
#include <openssl/rsa.h>
#endif

namespace peare {
namespace {

struct Algorithm {
    QCryptographicHash::Algorithm digest;
    const char* digestName;
    const char* opensslDigest;
    const char* javaName;
    bool pss;
    bool asymmetric;
};

bool algorithmFor(int id, Algorithm* algorithm) {
    if (!algorithm) return false;
    switch (id) {
    case 0x0101:
        *algorithm = {QCryptographicHash::Sha256, "SHA256",
                      "SHA256", "SHA256withRSA/PSS", true, true};
        return true;
    case 0x0102:
        *algorithm = {QCryptographicHash::Sha512, "SHA512",
                      "SHA512", "SHA512withRSA/PSS", true, true};
        return true;
    case 0x0103:
        *algorithm = {QCryptographicHash::Sha256, "SHA256",
                      "SHA256", "SHA256withRSA", false, true};
        return true;
    case 0x0104:
        *algorithm = {QCryptographicHash::Sha512, "SHA512",
                      "SHA512", "SHA512withRSA", false, true};
        return true;
    case 0x0201:
        *algorithm = {QCryptographicHash::Sha256, "SHA256",
                      "SHA256", "SHA256withECDSA", false, true};
        return true;
    case 0x0202:
        *algorithm = {QCryptographicHash::Sha512, "SHA512",
                      "SHA512", "SHA512withECDSA", false, true};
        return true;
    case 0x0301:
        *algorithm = {QCryptographicHash::Sha256, "SHA256",
                      "SHA256", "SHA256withDSA", false, true};
        return true;
    default:
        return false;
    }
}

#if defined(Q_OS_WIN)
bool derPairToRaw(const QByteArray& der, int width, QByteArray* raw) {
    if (!raw || der.size() < 8 || quint8(der.at(0)) != 0x30) return false;
    int cursor = 1;
    auto readLength = [&](int* value) {
        if (cursor >= der.size()) return false;
        const quint8 first = quint8(der.at(cursor++));
        quint64 length = first;
        if (first & 0x80) {
            const int count = first & 0x7f;
            if (count < 1 || count > 4 || der.size() - cursor < count) return false;
            length = 0;
            for (int i = 0; i < count; ++i)
                length = (length << 8) | quint8(der.at(cursor++));
        }
        if (length > quint64(der.size() - cursor)) return false;
        *value = int(length);
        return true;
    };
    int sequenceSize = 0;
    if (!readLength(&sequenceSize) || sequenceSize != der.size() - cursor) return false;
    QByteArray result(width * 2, '\0');
    for (int item = 0; item < 2; ++item) {
        if (cursor >= der.size() || quint8(der.at(cursor++)) != 0x02) return false;
        int size = 0;
        if (!readLength(&size) || size < 1 || size > width + 1 ||
            der.size() - cursor < size) return false;
        if (quint8(der.at(cursor)) & 0x80) return false;
        while (size > 1 && der.at(cursor) == 0) { ++cursor; --size; }
        if (size > width) return false;
        std::copy(der.constData() + cursor, der.constData() + cursor + size,
                  result.data() + item * width + width - size);
        cursor += size;
    }
    if (cursor != der.size()) return false;
    *raw = result;
    return true;
}

bool verifyWindows(const Algorithm& algorithm, int id, const QByteArray& certificate,
                   const QByteArray& data, const QByteArray& signature, bool* supported) {
    if (supported) *supported = true;
    if (id == 0x0301) {
        if (supported) *supported = false;
        return false;
    }
    BCRYPT_KEY_HANDLE key = nullptr;
    PCCERT_CONTEXT cert = CertCreateCertificateContext(X509_ASN_ENCODING,
        reinterpret_cast<const BYTE*>(certificate.constData()), DWORD(certificate.size()));
    if (!cert) return false;
    const BOOL imported = CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING,
        &cert->pCertInfo->SubjectPublicKeyInfo, 0, nullptr, &key);
    CertFreeCertificateContext(cert);
    if (!imported || !key) return false;
    const QByteArray digest = QCryptographicHash::hash(data, algorithm.digest);
    QByteArray encodedSignature = signature;
    ULONG flags = 0;
    const wchar_t* digestName = algorithm.digest == QCryptographicHash::Sha256
        ? BCRYPT_SHA256_ALGORITHM : BCRYPT_SHA512_ALGORITHM;
    BCRYPT_PKCS1_PADDING_INFO pkcs1 = {digestName};
    BCRYPT_PSS_PADDING_INFO pss = {digestName, ULONG(digest.size())};
    if ((id & 0xff00) == 0x0200) {
        DWORD bits = 0;
        DWORD bytes = 0;
        int width = 0;
        if (BCryptGetProperty(key, BCRYPT_KEY_LENGTH,
                reinterpret_cast<PUCHAR>(&bits), sizeof(bits), &bytes, 0) >= 0 &&
            bytes == sizeof(bits) && bits > 0)
            width = int((bits + 7) / 8);
        if (width <= 0 || !derPairToRaw(signature, width, &encodedSignature)) {
            BCryptDestroyKey(key);
            if (supported) *supported = false;
            return false;
        }
    } else if (algorithm.pss) {
        flags = BCRYPT_PAD_PSS;
    } else {
        flags = BCRYPT_PAD_PKCS1;
    }
    void* padding = algorithm.pss ? static_cast<void*>(&pss)
                                  : static_cast<void*>(&pkcs1);
    const NTSTATUS status = BCryptVerifySignature(key,
        (id & 0xff00) == 0x0200 ? nullptr : padding,
        reinterpret_cast<PUCHAR>(const_cast<char*>(digest.constData())),
        ULONG(digest.size()),
        reinterpret_cast<PUCHAR>(encodedSignature.data()),
        ULONG(encodedSignature.size()), flags);
    const bool verified = status >= 0;
    BCryptDestroyKey(key);
    return verified;
}
#endif

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
bool verifyLinux(const Algorithm& algorithm, const QByteArray& certificate,
                 const QByteArray& data, const QByteArray& signature) {
    const unsigned char* cursor = reinterpret_cast<const unsigned char*>(certificate.constData());
    X509* cert = d2i_X509(nullptr, &cursor, certificate.size());
    if (!cert || cursor != reinterpret_cast<const unsigned char*>(certificate.constData()) +
                         certificate.size()) {
        if (cert) X509_free(cert);
        return false;
    }
    EVP_PKEY* key = X509_get_pubkey(cert);
    X509_free(cert);
    if (!key) return false;
    EVP_MD_CTX* context = EVP_MD_CTX_new();
    EVP_PKEY_CTX* keyContext = nullptr;
    const EVP_MD* digest = EVP_get_digestbyname(algorithm.opensslDigest);
    bool ok = context && digest && EVP_DigestVerifyInit(context, &keyContext, digest,
                                                        nullptr, key) == 1;
    if (ok && algorithm.pss) {
        ok = EVP_PKEY_CTX_set_rsa_padding(keyContext, RSA_PKCS1_PSS_PADDING) == 1 &&
             EVP_PKEY_CTX_set_rsa_mgf1_md(keyContext, digest) == 1 &&
             EVP_PKEY_CTX_set_rsa_pss_saltlen(keyContext,
                                               EVP_MD_size(digest)) == 1;
    }
    if (ok)
        ok = EVP_DigestVerify(context,
            reinterpret_cast<const unsigned char*>(signature.constData()),
            std::size_t(signature.size()),
            reinterpret_cast<const unsigned char*>(data.constData()),
            std::size_t(data.size())) == 1;
    if (context) EVP_MD_CTX_free(context);
    EVP_PKEY_free(key);
    return ok;
}
#endif

#if defined(Q_OS_ANDROID)
bool verifyAndroid(const Algorithm& algorithm, const QByteArray& certificate,
                   const QByteArray& data, const QByteArray& signature) {
    if (certificate.size() > 0x7fffffff || data.size() > 0x7fffffff ||
        signature.size() > 0x7fffffff) return false;
    QJniEnvironment env;
    if (!env.isValid()) return false;
    JNIEnv* jni = env.jniEnv();
    jbyteArray certBytes = jni->NewByteArray(certificate.size());
    jbyteArray dataBytes = jni->NewByteArray(data.size());
    jbyteArray sigBytes = jni->NewByteArray(signature.size());
    if (!certBytes || !dataBytes || !sigBytes) {
        if (certBytes) jni->DeleteLocalRef(certBytes);
        if (dataBytes) jni->DeleteLocalRef(dataBytes);
        if (sigBytes) jni->DeleteLocalRef(sigBytes);
        return false;
    }
    jni->SetByteArrayRegion(certBytes, 0, certificate.size(),
        reinterpret_cast<const jbyte*>(certificate.constData()));
    jni->SetByteArrayRegion(dataBytes, 0, data.size(),
        reinterpret_cast<const jbyte*>(data.constData()));
    jni->SetByteArrayRegion(sigBytes, 0, signature.size(),
        reinterpret_cast<const jbyte*>(signature.constData()));
    jclass factoryClass = jni->FindClass("java/security/cert/CertificateFactory");
    jclass streamClass = jni->FindClass("java/io/ByteArrayInputStream");
    jclass signatureClass = jni->FindClass("java/security/Signature");
    jclass certificateClass = jni->FindClass("java/security/cert/Certificate");
    jobject input = nullptr;
    jobject factory = nullptr;
    jobject cert = nullptr;
    jobject key = nullptr;
    jobject verifier = nullptr;
    jmethodID factoryGet = factoryClass ? jni->GetStaticMethodID(factoryClass, "getInstance",
        "(Ljava/lang/String;)Ljava/security/cert/CertificateFactory;") : nullptr;
    jmethodID streamCtor = streamClass ? jni->GetMethodID(streamClass, "<init>", "([B)V") : nullptr;
    jmethodID generate = factoryClass ? jni->GetMethodID(factoryClass, "generateCertificate",
        "(Ljava/io/InputStream;)Ljava/security/cert/Certificate;") : nullptr;
    jmethodID publicKey = certificateClass ? jni->GetMethodID(certificateClass,
        "getPublicKey", "()Ljava/security/PublicKey;") : nullptr;
    jmethodID signatureGet = signatureClass ? jni->GetStaticMethodID(signatureClass, "getInstance",
        "(Ljava/lang/String;)Ljava/security/Signature;") : nullptr;
    jmethodID initVerify = signatureClass ? jni->GetMethodID(signatureClass, "initVerify",
        "(Ljava/security/PublicKey;)V") : nullptr;
    jmethodID update = signatureClass ? jni->GetMethodID(signatureClass, "update", "([B)V") : nullptr;
    jmethodID verify = signatureClass ? jni->GetMethodID(signatureClass, "verify", "([B)Z") : nullptr;
    jstring x509 = jni->NewStringUTF("X.509");
    jstring name = jni->NewStringUTF(algorithm.pss ? "RSASSA-PSS" : algorithm.javaName);
    if (factoryGet && streamCtor && generate && publicKey && signatureGet && initVerify &&
        update && verify && x509 && name) {
        factory = jni->CallStaticObjectMethod(factoryClass, factoryGet, x509);
        input = jni->NewObject(streamClass, streamCtor, certBytes);
        if (factory && input) cert = jni->CallObjectMethod(factory, generate, input);
        if (cert) key = jni->CallObjectMethod(cert, publicKey);
        if (key) verifier = jni->CallStaticObjectMethod(signatureClass, signatureGet, name);
        if (verifier && algorithm.pss && !jni->ExceptionCheck()) {
            jclass pssClass = jni->FindClass("java/security/spec/PSSParameterSpec");
            jclass mgfClass = jni->FindClass("java/security/spec/MGF1ParameterSpec");
            jclass specClass = jni->FindClass("java/security/spec/AlgorithmParameterSpec");
            const char* fieldName = algorithm.digest == QCryptographicHash::Sha256
                ? "SHA256" : "SHA512";
            jfieldID digestField = mgfClass ? jni->GetStaticFieldID(mgfClass, fieldName,
                "Ljava/security/spec/MGF1ParameterSpec;") : nullptr;
            jobject mgf = digestField ? jni->GetStaticObjectField(mgfClass, digestField) : nullptr;
            jmethodID pssCtor = pssClass ? jni->GetMethodID(pssClass, "<init>",
                "(Ljava/lang/String;Ljava/lang/String;Ljava/security/spec/AlgorithmParameterSpec;II)V")
                : nullptr;
            jmethodID setParameter = specClass ? jni->GetMethodID(signatureClass, "setParameter",
                "(Ljava/security/spec/AlgorithmParameterSpec;)V") : nullptr;
            jstring hashName = jni->NewStringUTF(algorithm.digestName);
            jstring mgfName = jni->NewStringUTF("MGF1");
            jobject params = pssCtor && mgf
                ? jni->NewObject(pssClass, pssCtor, hashName, mgfName, mgf,
                                 algorithm.digest == QCryptographicHash::Sha256 ? 32 : 64, 1)
                : nullptr;
            if (params && setParameter)
                jni->CallVoidMethod(verifier, setParameter, params);
            if (pssClass) jni->DeleteLocalRef(pssClass);
            if (mgfClass) jni->DeleteLocalRef(mgfClass);
            if (specClass) jni->DeleteLocalRef(specClass);
            if (mgf) jni->DeleteLocalRef(mgf);
            if (hashName) jni->DeleteLocalRef(hashName);
            if (mgfName) jni->DeleteLocalRef(mgfName);
            if (params) jni->DeleteLocalRef(params);
        }
        if (verifier && key && !jni->ExceptionCheck())
            jni->CallVoidMethod(verifier, initVerify, key);
        if (verifier && key && !jni->ExceptionCheck())
            jni->CallVoidMethod(verifier, update, dataBytes);
    }
    const jboolean result = verifier && key && !jni->ExceptionCheck()
        ? jni->CallBooleanMethod(verifier, verify, sigBytes) : JNI_FALSE;
    const bool ok = result == JNI_TRUE && !jni->ExceptionCheck();
    if (jni->ExceptionCheck()) jni->ExceptionClear();
    if (factoryClass) jni->DeleteLocalRef(factoryClass);
    if (streamClass) jni->DeleteLocalRef(streamClass);
    if (signatureClass) jni->DeleteLocalRef(signatureClass);
    if (certificateClass) jni->DeleteLocalRef(certificateClass);
    if (input) jni->DeleteLocalRef(input);
    if (factory) jni->DeleteLocalRef(factory);
    if (cert) jni->DeleteLocalRef(cert);
    if (key) jni->DeleteLocalRef(key);
    if (verifier) jni->DeleteLocalRef(verifier);
    if (x509) jni->DeleteLocalRef(x509);
    if (name) jni->DeleteLocalRef(name);
    jni->DeleteLocalRef(certBytes);
    jni->DeleteLocalRef(dataBytes);
    jni->DeleteLocalRef(sigBytes);
    return ok;
}
#endif

}

bool verifyApkSignature(int algorithmId, const QByteArray& certificateDer,
                        const QByteArray& data, const QByteArray& signature,
                        bool* supported) {
    if (supported) *supported = false;
    Algorithm algorithm;
    if (!algorithmFor(algorithmId, &algorithm) || certificateDer.isEmpty() ||
        data.isEmpty() || signature.isEmpty()) return false;
    if (supported) *supported = true;
#if defined(Q_OS_WIN)
    bool backendSupported = true;
    const bool verified = verifyWindows(algorithm, algorithmId, certificateDer, data, signature,
                                        &backendSupported);
    if (!backendSupported && supported) *supported = false;
    return verified;
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    return verifyLinux(algorithm, certificateDer, data, signature);
#elif defined(Q_OS_ANDROID)
    return verifyAndroid(algorithm, certificateDer, data, signature);
#else
    if (supported) *supported = false;
    return false;
#endif
}

}
