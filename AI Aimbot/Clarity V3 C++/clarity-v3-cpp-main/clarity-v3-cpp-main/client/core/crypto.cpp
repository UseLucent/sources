#include "core/crypto.h"

#include <sodium.h>

#include <cstring>
#include <stdexcept>

namespace clarity::core::crypto {
namespace {

bool ensure_init() {
    static const bool ok = (sodium_init() >= 0);
    return ok;
}

// hex nibble -> value, -1 on invalid
int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

bool init() { return ensure_init(); }

// --- encoding ---------------------------------------------------------------

bytes from_hex(std::string_view hex) {
    if (hex.size() % 2 != 0) {
        throw std::invalid_argument("from_hex: odd length");
    }
    bytes out(hex.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            throw std::invalid_argument("from_hex: bad digit");
        }
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return out;
}

std::string to_hex(byte_span data) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.resize(data.size() * 2);
    for (std::size_t i = 0; i < data.size(); ++i) {
        out[i * 2] = kDigits[data[i] >> 4];
        out[i * 2 + 1] = kDigits[data[i] & 0x0F];
    }
    return out;
}

std::string b64url_encode(byte_span data) {
    if (!ensure_init()) return {};
    // unpadded urlsafe output is at most 4/3 the input plus slack
    std::string out(sodium_base64_ENCODED_LEN(
        data.size(), sodium_base64_VARIANT_URLSAFE_NO_PADDING), '\0');
    sodium_bin2base64(out.data(), out.size(), data.data(), data.size(),
                      sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    out.resize(std::strlen(out.c_str()));
    return out;
}

bool b64url_decode(std::string_view text, bytes& out) {
    if (!ensure_init()) return false;
    out.resize((text.size() * 3) / 4 + 4);
    std::size_t written = 0;
    const int rc = sodium_base642bin(out.data(), out.size(), text.data(), text.size(),
                                     nullptr, &written, nullptr,
                                     sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    if (rc != 0) return false;
    out.resize(written);
    return true;
}

// --- comparisons ------------------------------------------------------------

bool constant_time_eq(byte_span a, byte_span b) {
    if (a.size() != b.size()) return false;
    if (a.empty()) return true;
    return sodium_memcmp(a.data(), b.data(), a.size()) == 0;
}

// --- signatures -------------------------------------------------------------

bool ed25519_verify(byte_span signature, byte_span message, byte_span public_key) {
    if (!ensure_init()) return false;
    if (signature.size() != ED25519_SIG_LEN || public_key.size() != ED25519_PUBLIC_KEY_LEN) {
        return false;
    }
    return crypto_sign_verify_detached(signature.data(), message.data(), message.size(),
                                       public_key.data()) == 0;
}

// --- hashing ----------------------------------------------------------------

void sha256(byte_span data, std::span<std::uint8_t, SHA256_LEN> out) {
    ensure_init();
    crypto_hash_sha256(out.data(), data.data(), data.size());
}

// --- macs -------------------------------------------------------------------

bool hmac_sha256(byte_span key, byte_span message,
                 std::span<std::uint8_t, SHA256_LEN> out) {
    if (!ensure_init()) return false;
    crypto_auth_hmacsha256_state state;
    if (crypto_auth_hmacsha256_init(&state, key.data(), key.size()) != 0) return false;
    crypto_auth_hmacsha256_update(&state, message.data(),
                                  static_cast<unsigned long long>(message.size()));
    crypto_auth_hmacsha256_final(&state, out.data());
    return true;
}

// --- kdf --------------------------------------------------------------------

bool hkdf_sha256(byte_span ikm, byte_span salt, byte_span info,
                 std::span<std::uint8_t> out) {
    if (!ensure_init()) return false;
    if (out.empty()) return true;

    unsigned char prk[crypto_kdf_hkdf_sha256_KEYBYTES];
    // libsodium tolerates a null salt (treated as zero-filled) via the 0-length form
    crypto_kdf_hkdf_sha256_extract(prk, salt.data(), salt.size(), ikm.data(), ikm.size());

    std::size_t produced = 0;
    std::uint8_t counter = 1;
    unsigned char block[SHA256_LEN];
    std::size_t block_len = 0;
    bytes prev;
    prev.reserve(SHA256_LEN * 2);

    // standard HKDF-Expand, so out may exceed one hash block
    while (produced < out.size()) {
        bytes input;
        input.reserve(prev.size() + info.size() + 1);
        input.insert(input.end(), prev.begin(), prev.end());
        input.insert(input.end(), info.begin(), info.end());
        input.push_back(counter);

        crypto_auth_hmacsha256_state st;
        crypto_auth_hmacsha256_init(&st, prk, sizeof(prk));
        crypto_auth_hmacsha256_update(&st, input.data(),
                                      static_cast<unsigned long long>(input.size()));
        crypto_auth_hmacsha256_final(&st, block);
        block_len = SHA256_LEN;

        const std::size_t take = (out.size() - produced) < block_len
                                     ? (out.size() - produced)
                                     : block_len;
        std::memcpy(out.data() + produced, block, take);
        produced += take;

        prev.assign(block, block + block_len);
        ++counter;
        if (counter == 0 && produced < out.size()) return false;  // > 255 blocks
    }

    sodium_memzero(prk, sizeof(prk));
    return true;
}

// --- aead -------------------------------------------------------------------

bool aes256_gcm_available() { return ensure_init() && crypto_aead_aes256gcm_is_available(); }

bool aes256_gcm_open(byte_span key, byte_span nonce, byte_span aad,
                     byte_span ciphertext, byte_span tag, bytes& out) {
    if (!ensure_init()) return false;
    if (key.size() != AES256_KEY_LEN || nonce.size() != AESGCM_NONCE_LEN) return false;
    if (tag.size() != AESGCM_TAG_LEN) return false;

    out.resize(ciphertext.size());
    unsigned long long written = 0;
    const int rc = crypto_aead_aes256gcm_decrypt_detached(
        out.data(), nullptr, ciphertext.data(),
        static_cast<unsigned long long>(ciphertext.size()), tag.data(), aad.data(),
        static_cast<unsigned long long>(aad.size()), nonce.data(), key.data());
    if (rc != 0) {
        out.clear();
        return false;
    }
    out.resize(static_cast<std::size_t>(written) + ciphertext.size());
    return true;
}

bool aes256_gcm_seal(byte_span key, byte_span nonce, byte_span aad,
                     byte_span plaintext, bytes& ciphertext,
                     std::span<std::uint8_t, AESGCM_TAG_LEN> tag) {
    if (!ensure_init()) return false;
    if (key.size() != AES256_KEY_LEN || nonce.size() != AESGCM_NONCE_LEN) return false;

    ciphertext.resize(plaintext.size());
    unsigned long long written = 0;
    const int rc = crypto_aead_aes256gcm_encrypt_detached(
        ciphertext.data(), tag.data(), &written, plaintext.data(),
        static_cast<unsigned long long>(plaintext.size()), aad.data(),
        static_cast<unsigned long long>(aad.size()), nullptr, nonce.data(), key.data());
    return rc == 0;
}

// --- random -----------------------------------------------------------------

bytes random_bytes(std::size_t n) {
    bytes out(n);
    if (ensure_init() && n > 0) randombytes_buf(out.data(), n);
    return out;
}

void memzero(std::span<std::uint8_t> data) {
    if (!data.empty()) sodium_memzero(data.data(), data.size());
}

}  // namespace clarity::core::crypto
