#pragma once
// Crypto primitives, all libsodium. Nothing is hand-rolled (spec §12, decision D5):
// a wrong comparison operator or a forgotten length check here silently undoes the whole
// auth design, so the primitives come from an audited library and the wrappers stay thin.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace clarity::core::crypto {

inline constexpr std::size_t ED25519_PUBLIC_KEY_LEN = 32;
inline constexpr std::size_t ED25519_SIG_LEN = 64;
inline constexpr std::size_t SHA256_LEN = 32;
inline constexpr std::size_t AES256_KEY_LEN = 32;
inline constexpr std::size_t AESGCM_NONCE_LEN = 12;
inline constexpr std::size_t AESGCM_TAG_LEN = 16;

using bytes = std::vector<std::uint8_t>;
using byte_span = std::span<const std::uint8_t>;

// process-wide sodium_init(); safe to call repeatedly, returns false if unavailable
bool init();

// --- encoding ---------------------------------------------------------------
bytes from_hex(std::string_view hex);
std::string to_hex(byte_span data);
std::string b64url_encode(byte_span data);
bool b64url_decode(std::string_view text, bytes& out);

// --- comparisons ------------------------------------------------------------
// constant-time; use for nonces, session keys, tags and signatures
bool constant_time_eq(byte_span a, byte_span b);

// --- signatures -------------------------------------------------------------
bool ed25519_verify(byte_span signature, byte_span message, byte_span public_key);

// --- hashing ----------------------------------------------------------------
void sha256(byte_span data, std::span<std::uint8_t, SHA256_LEN> out);

// --- macs -------------------------------------------------------------------
// response = HMAC-SHA256(key, message)  (spec §5.2)
bool hmac_sha256(byte_span key, byte_span message,
                 std::span<std::uint8_t, SHA256_LEN> out);

// --- kdf --------------------------------------------------------------------
// HKDF-SHA256 used for the payload key (spec §4). Returns false on bad parameters.
bool hkdf_sha256(byte_span ikm, byte_span salt, byte_span info,
                 std::span<std::uint8_t> out);

// --- aead -------------------------------------------------------------------
// AES-256-GCM, detached tag. Returns false if the tag does not authenticate.
bool aes256_gcm_open(byte_span key, byte_span nonce, byte_span aad,
                     byte_span ciphertext, byte_span tag, bytes& out);
bool aes256_gcm_seal(byte_span key, byte_span nonce, byte_span aad,
                     byte_span plaintext, bytes& ciphertext,
                     std::span<std::uint8_t, AESGCM_TAG_LEN> tag);

// true when the CPU/OS supports AES-GCM through libsodium (AES-NI); the payload path
// depends on it, so it is checked once at startup rather than assumed
bool aes256_gcm_available();

// --- random -----------------------------------------------------------------
bytes random_bytes(std::size_t n);
void memzero(std::span<std::uint8_t> data);

}  // namespace clarity::core::crypto
