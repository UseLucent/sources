#pragma once
// Port of decrypt_model_file (oracle main.py:261-286).
//
// The shipped .onnx models are AES-256-CBC with a 16-byte IV prefix and PKCS#7 padding,
// decrypted in memory. The key is the same hardcoded one the python build uses - it has to
// be, or existing model files stop loading. (Per-session keying is a separate, later
// concern; see protocol/spec.md §6 for the payload DLL.)
//
// Windows BCrypt instead of OpenCV: one less dependency on the hot path.

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace clarity::core {

// The V2.2-era key, byte-identical to the oracle's AES_KEY_HEX.
inline constexpr const char* MODEL_KEY_HEX =
    "37f730f86676988b92a2354a975b45e6d1f9ac143305b3dc384635f9f0b2c000";

using bytes = std::vector<std::uint8_t>;

// Layout: [16 byte IV][ciphertext]. Throws std::runtime_error with python-matching
// reasons (bad key length, short file, non-block-aligned ciphertext, bad padding).
bytes decrypt_model_blob(std::span<const std::uint8_t> blob);

// Reads `path` then decrypts. Throws on missing file.
bytes decrypt_model_file(const std::filesystem::path& path);

// PKCS#7 strip with block size 16. Returns false on malformed padding. Exposed for tests.
bool pkcs7_unpad(bytes& data, std::size_t block_size = 16);

// raw AES-256-CBC decrypt, no unpadding (exposed for tests)
bytes aes256_cbc_decrypt(std::span<const std::uint8_t> key,
                         std::span<const std::uint8_t> iv,
                         std::span<const std::uint8_t> ciphertext);

}  // namespace clarity::core
