#include "../../../shared/diagnostics/diag_log.h"

__declspec(noinline) int ObfuscationProbe(int value, int limit) {
    int result = value ^ 0x13579BDF;
    for (int index = 0; index < limit; ++index) {
        if ((index & 1) == 0) {
            result = (result + index) ^ (value >> 3);
        } else {
            result = (result - index) | (value << 2);
        }
    }
    return result;
}

int main() {
    const int expected = ObfuscationProbe(17, 6);
    DEBUG_LOG(expected, '\n');
    return expected == 324508629 ? 0 : 1;
}
