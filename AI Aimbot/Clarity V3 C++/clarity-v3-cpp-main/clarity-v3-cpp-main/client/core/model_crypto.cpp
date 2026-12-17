#include "core/model_crypto.h"

#include "core/crypto.h"

#include <windows.h>
#include <bcrypt.h>

#include <fstream>
#include <stdexcept>
#include <string>


namespace clarity::core {
namespace {

constexpr std::size_t kBlock = 16;

struct AlgHandle {
    BCRYPT_ALG_HANDLE handle = nullptr;

    AlgHandle() {
        if (::BCryptOpenAlgorithmProvider(&handle, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) {
            throw std::runtime_error("BCryptOpenAlgorithmProvider failed");
        }
        if (::BCryptSetProperty(handle, BCRYPT_CHAINING_MODE,
                                reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)),
                                sizeof(BCRYPT_CHAIN_MODE_CBC), 0) < 0) {
            ::BCryptCloseAlgorithmProvider(handle, 0);
            throw std::runtime_error("BCryptSetProperty(CBC) failed");
        }
    }
    ~AlgHandle() {
        if (handle) ::BCryptCloseAlgorithmProvider(handle, 0);
    }
    AlgHandle(const AlgHandle&) = delete;
    AlgHandle& operator=(const AlgHandle&) = delete;
};

struct KeyHandle {
    BCRYPT_KEY_HANDLE handle = nullptr;
    ~KeyHandle() {
        if (handle) ::BCryptDestroyKey(handle);
    }
};

}  // namespace

bytes aes256_cbc_decrypt(std::span<const std::uint8_t> key,
                         std::span<const std::uint8_t> iv,
                         std::span<const std::uint8_t> ciphertext) {
    if (key.size() != 32) throw std::runtime_error("key must be 32 bytes for AES-256");
    if (iv.size() != kBlock) throw std::runtime_error("iv must be 16 bytes");
    if (ciphertext.empty() || ciphertext.size() % kBlock != 0) {
        throw std::runtime_error("ciphertext is not a multiple of the block size");
    }

    AlgHandle alg;
    KeyHandle key_handle;

    if (::BCryptGenerateSymmetricKey(alg.handle, &key_handle.handle, nullptr, 0,
                                     const_cast<PUCHAR>(key.data()),
                                     static_cast<ULONG>(key.size()), 0) < 0) {
        throw std::runtime_error("BCryptGenerateSymmetricKey failed");
    }

    bytes iv_copy(iv.begin(), iv.end());

    // query the required output size, then decrypt in one shot
    ULONG needed = 0;
    if (::BCryptDecrypt(key_handle.handle, const_cast<PUCHAR>(ciphertext.data()),
                        static_cast<ULONG>(ciphertext.size()), nullptr,
                        iv_copy.data(), static_cast<ULONG>(iv_copy.size()), nullptr, 0,
                        &needed, 0) < 0) {
        throw std::runtime_error("BCryptDecrypt(size) failed");
    }

    bytes out(needed);
    if (::BCryptDecrypt(key_handle.handle, const_cast<PUCHAR>(ciphertext.data()),
                        static_cast<ULONG>(ciphertext.size()), nullptr,
                        iv_copy.data(), static_cast<ULONG>(iv_copy.size()), out.data(),
                        static_cast<ULONG>(out.size()), &needed, 0) < 0) {
        throw std::runtime_error("BCryptDecrypt failed");
    }
    out.resize(needed);
    return out;
}

bool pkcs7_unpad(bytes& data, std::size_t block_size) {
    if (data.empty()) return false;
    const std::uint8_t pad = data.back();
    if (pad == 0 || pad > block_size) return false;
    if (pad > data.size()) return false;
    for (std::size_t i = 0; i < pad; ++i) {
        if (data[data.size() - 1 - i] != pad) return false;
    }
    data.resize(data.size() - pad);
    return true;
}

bytes decrypt_model_blob(std::span<const std::uint8_t> blob) {
    // oracle: iv = data[:16]; encrypted = data[16:]
    if (blob.size() <= kBlock) throw std::runtime_error("model file too short");

    bytes key;
    if (!crypto::b64url_decode(MODEL_KEY_HEX, key)) {
        // the key is hex, not b64 - decode it directly
        key.clear();
    }
    if (key.size() != 32) {
        const std::string hex(MODEL_KEY_HEX);
        key.resize(hex.size() / 2);
        for (std::size_t i = 0; i < key.size(); ++i) {
            auto nib = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int hi = nib(hex[i * 2]);
            const int lo = nib(hex[i * 2 + 1]);
            if (hi < 0 || lo < 0) throw std::runtime_error("bad hex in the model key");
            key[i] = static_cast<std::uint8_t>((hi << 4) | lo);
        }
    }
    if (key.size() != 32) throw std::runtime_error("key must be 32 bytes for AES-256");

    bytes plain = aes256_cbc_decrypt(key, blob.first(kBlock), blob.subspan(kBlock));
    if (!pkcs7_unpad(plain)) throw std::runtime_error("bad PKCS#7 padding");
    return plain;
}

bytes decrypt_model_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open model: " + path.string());

    file.seekg(0, std::ios::end);
    const auto size = static_cast<std::size_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    bytes blob(size);
    file.read(reinterpret_cast<char*>(blob.data()), static_cast<std::streamsize>(size));
    if (!file) throw std::runtime_error("cannot read model: " + path.string());

    return decrypt_model_blob(blob);
}

}  // namespace clarity::core
