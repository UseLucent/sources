// Parity test: model decryption (AES-256-CBC + PKCS#7).

#include "check.h"
#include "core/crypto.h"
#include "core/model_crypto.h"
#include "parity/fixture_io.h"

#include <nlohmann/json.hpp>

#include <string>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;

json load_json(const char* n) { return json::parse(load_text(n)); }
}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::core;

    const auto f = load_json("model_crypto");

    const auto blob = crypto::from_hex(f.at("blob_hex").get<std::string>());
    const auto want_plain = f.at("plaintext_hex").get<std::string>();
    const auto key = crypto::from_hex(f.at("key_hex").get<std::string>());

    CHECK_EQ(key.size(), 32u);
    CHECK_EQ(f.at("key_hex").get<std::string>(), std::string(MODEL_KEY_HEX));

    // correct blob -> exact plaintext
    const auto plain = decrypt_model_blob(blob);
    CHECK_EQ(crypto::to_hex(plain), want_plain);
    CHECK_EQ(plain.size(), f.at("plaintext_len").get<std::size_t>());

    // corrupted final ciphertext block -> padding must fail, not silently truncate
    const auto bad = crypto::from_hex(f.at("bad_blob_hex").get<std::string>());
    bool threw = false;
    try {
        (void)decrypt_model_blob(bad);
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK_MSG(threw, "corrupted ciphertext must raise a padding error");

    // header-only blob -> too short
    const auto short_blob = crypto::from_hex(f.at("short_blob_hex").get<std::string>());
    threw = false;
    try {
        (void)decrypt_model_blob(short_blob);
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK_MSG(threw, "iv-only blob must be rejected");

    // PKCS#7 edge cases
    {
        bytes ok{1, 2, 3, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13};
        CHECK(pkcs7_unpad(ok));
        CHECK_EQ(ok.size(), 3u);

        bytes full(16, 16);                     // a whole pad block
        CHECK(pkcs7_unpad(full));
        CHECK_EQ(full.size(), 0u);

        bytes wrong{1, 2, 3, 4, 4, 4, 9, 4};    // not all pad bytes equal
        CHECK(!pkcs7_unpad(wrong));

        bytes zero{1, 2, 3, 0};                 // zero is invalid, 1..16 only
        CHECK(!pkcs7_unpad(zero));

        bytes big{1, 2, 17};                    // > block size
        CHECK(!pkcs7_unpad(big));

        bytes empty;
        CHECK(!pkcs7_unpad(empty));
    }

    return clarity::check::finish("model_crypto_parity");
}
