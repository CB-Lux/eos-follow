// Small SHA-256 (FIPS 180-4), used to store the admin password as a salted hash.
#pragma once

#include <string>

namespace eos {

// Lower-case hex digest of the bytes in 'data'.
std::string sha256Hex(const std::string &data);

}  // namespace eos
