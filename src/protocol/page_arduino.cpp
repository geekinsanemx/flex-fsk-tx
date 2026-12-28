#include "../protocol/page_arduino.h"

#include "../core/storage.h"

PageParams page_params_defaults() {
    PageParams defaults;
    defaults.capcode = settings.default_capcode;
    defaults.frequency_mhz = settings.default_frequency;
    defaults.power_dbm = (int8_t)settings.default_txpower;
    defaults.mail_drop = false;
    return defaults;
}
