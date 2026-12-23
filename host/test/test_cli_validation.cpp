#define main flex_fsk_tx_main
#include "../flex-fsk-tx.cpp"
#undef main

#include <math.h>

static int failures = 0;

static void expect(bool condition, const char* name) {
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition) {
        ++failures;
    }
}

static void run_wizard(const char* typed) {
    stdin = fmemopen((void*)typed, strlen(typed), "r");
    device_cfg = {};
    collect_default_configuration();
    fclose(stdin);
}

int main() {
    run_wizard("37137\n929x\n929.6125\n10.5\n10\n");
    expect(device_cfg.default_capcode == 37137, "wizard accepts capcode 37137");
    expect(fabs(device_cfg.default_frequency - 929.6125) < 1e-4, "wizard rejects 929x and keeps asking");
    expect(device_cfg.default_power == 10, "wizard rejects 10.5 dBm and keeps asking");

    run_wizard("2000000\n4297068542\n700\n931937500\n931.93751\n931.9375\n18\n20.0\n20\n");
    expect(device_cfg.default_capcode == 4297068542ULL, "wizard rejects capcode 2000000, accepts 4297068542");
    expect(fabs(device_cfg.default_frequency - 931.9375) < 1e-4, "wizard rejects 700, Hz and 5 decimals, accepts 931.9375");
    expect(device_cfg.default_power == 20, "wizard rejects 18 and 20.0 dBm, accepts 20");

    printf("%s: %d failure(s)\n", failures == 0 ? "OK" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
