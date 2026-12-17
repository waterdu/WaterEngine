#include "waterengine/config/atomic_save.hpp"

#include <cassert>
#include <cstdio>
#include <string>

int main() {
    using namespace waterengine::config;

    // 1. Seal + verify roundtrip
    const std::string sealed = seal_checksum_line("GAME|v=1|vol=80");
    std::string body;
    assert(verify_checksum_line(sealed, body));
    assert(body == "GAME|v=1|vol=80");

    // 2. Tamper detection
    std::string tampered = sealed;
    tampered[0] = 'X';
    assert(!verify_checksum_line(tampered, body));
    assert(!verify_checksum_line("GAME|v=1|sum=notanumber", body));
    assert(!verify_checksum_line("GAME|v=1", body));

    // 3. Atomic write + read roundtrip
    const std::string path = "atomic_save_test_tmp.sav";
    std::remove(path.c_str());
    assert(write_file_atomic(path, sealed));
    std::string loaded;
    assert(read_file_text(path, loaded));
    assert(loaded == sealed);
    std::remove(path.c_str());

    return 0;
}
