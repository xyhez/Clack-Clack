#pragma once

#include <QByteArray>

#include <openssl/evp.h>

/**
 * @brief ed25519 验签（原始消息，不做预哈希）。
 *
 * 与更新清单的验签规则一致：签名对象是清单原始字节，签名是 64 字节。
 */
namespace Ed25519 {

inline bool verify(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey)
{
    if (signature.size() != 64 || publicKey.size() != 32) {
        return false;
    }

    EVP_PKEY *key = EVP_PKEY_new_raw_public_key(
        EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char *>(publicKey.constData()),
        static_cast<size_t>(publicKey.size()));
    if (!key) {
        return false;
    }

    EVP_MD_CTX *context = EVP_MD_CTX_new();
    bool verified = false;
    if (context && EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key) == 1) {
        verified = EVP_DigestVerify(context, reinterpret_cast<const unsigned char *>(signature.constData()),
                                    static_cast<size_t>(signature.size()),
                                    reinterpret_cast<const unsigned char *>(message.constData()),
                                    static_cast<size_t>(message.size()))
            == 1;
    }

    if (context) {
        EVP_MD_CTX_free(context);
    }
    EVP_PKEY_free(key);
    return verified;
}

} // namespace Ed25519
