#include "AnalogSampler.h"
#include "PerimeterReceiver.h"
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_continuous.h>
#include <esp_timer.h>

AnalogSampler analogSampler;

static const uint32_t SAMPLE_RATE = 38400;          // Alle ben tilsammen
static const uint32_t FRAME_BYTES = 512;            // 256 målinger, ca. 7 ms
static const uint32_t FRAME_SAMPLES = FRAME_BYTES / sizeof(adc_digi_output_data_t);
static const uint32_t POOL_BYTES = FRAME_BYTES * 10;
static const int SLOW_AVERAGE = 256;                // Målinger i et gennemsnit, ca. 40 ms

// Ben der kun skal bruge et gennemsnit
static const int SLOW_PINS[] = {MOTOR_LEFT_IS, MOTOR_RIGHT_IS, BATTERY_PIN};
static const int SLOW_COUNT = sizeof(SLOW_PINS) / sizeof(SLOW_PINS[0]);

struct SlowChannel {
    adc_channel_t channel;
    uint32_t sum;
    int count;
    volatile int average;
};

static SlowChannel slowChannels[SLOW_COUNT];
static adc_channel_t fastChannel;
static adc_continuous_handle_t adcHandle = nullptr;
static adc_cali_handle_t calibration = nullptr;
static PerimeterReceiver* perimeterReceiver = nullptr;
static bool running = false;

// Den faktiske hastighed måles, da ESP32 ikke rammer den ønskede præcist
static portMUX_TYPE frameMux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t frameCount = 0;
static int64_t frameTime = 0;

static bool IRAM_ATTR onFrameDone(adc_continuous_handle_t, const adc_continuous_evt_data_t*, void*) {
    portENTER_CRITICAL_ISR(&frameMux);
    frameCount++;
    frameTime = esp_timer_get_time();
    portEXIT_CRITICAL_ISR(&frameMux);
    return false;
}

// Målinger pr. sekund fra spolen, eller 0 indtil hastigheden er kendt
static float measureFastRate() {
    static uint32_t startCount = 0;
    static int64_t startTime = 0;
    static float rate = 0;

    portENTER_CRITICAL(&frameMux);
    uint32_t count = frameCount;
    int64_t time = frameTime;
    portEXIT_CRITICAL(&frameMux);

    if (startTime == 0) {
        startCount = count;
        startTime = time;
    } else if (time - startTime >= 1000000) {
        rate = (count - startCount) * (FRAME_SAMPLES / 2) * 1e6f / (time - startTime);
        startCount = count;
        startTime = time;
    }
    return rate;
}

static void samplerTask(void*) {
    static uint8_t frame[FRAME_BYTES];
    static int16_t fastSamples[FRAME_SAMPLES];

    while (true) {
        uint32_t length = 0;
        esp_err_t result = adc_continuous_read(adcHandle, frame, sizeof(frame), &length, 1000);
        if (result == ESP_ERR_INVALID_STATE) {
            perimeterReceiver->samplesLost(); // Vi var for langsomme
        }
        if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
            continue;
        }

        int fastCount = 0;
        const adc_digi_output_data_t* data = reinterpret_cast<const adc_digi_output_data_t*>(frame);
        for (uint32_t i = 0; i < length / sizeof(*data); i++) {
            if (data[i].type1.channel == fastChannel) {
                fastSamples[fastCount++] = data[i].type1.data;
                continue;
            }
            for (SlowChannel& slow : slowChannels) {
                if (data[i].type1.channel == slow.channel) {
                    slow.sum += data[i].type1.data;
                    if (++slow.count == SLOW_AVERAGE) {
                        slow.average = slow.sum / SLOW_AVERAGE;
                        slow.sum = 0;
                        slow.count = 0;
                    }
                }
            }
        }

        float rate = measureFastRate();
        if (rate > 0) {
            perimeterReceiver->addSamples(fastSamples, fastCount, rate);
        }
    }
}

static bool startAdc() {
    adc_unit_t unit;
    adc_digi_pattern_config_t pattern[SLOW_COUNT * 2] = {};
    if (adc_continuous_io_to_channel(PERIMETER_SIGNAL_PIN, &unit, &fastChannel) != ESP_OK || unit != ADC_UNIT_1) {
        return false; // ADC2 kan ikke bruges mens WiFi kører
    }
    for (int i = 0; i < SLOW_COUNT; i++) {
        if (adc_continuous_io_to_channel(SLOW_PINS[i], &unit, &slowChannels[i].channel) != ESP_OK ||
            unit != ADC_UNIT_1) {
            return false;
        }
        pattern[i * 2].channel = fastChannel;
        pattern[i * 2 + 1].channel = slowChannels[i].channel;
    }
    for (adc_digi_pattern_config_t& entry : pattern) {
        entry.atten = ADC_ATTEN_DB_12;
        entry.unit = ADC_UNIT_1;
        entry.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;
    }

    adc_continuous_handle_cfg_t handleConfig = {};
    handleConfig.max_store_buf_size = POOL_BYTES;
    handleConfig.conv_frame_size = FRAME_BYTES;
    if (adc_continuous_new_handle(&handleConfig, &adcHandle) != ESP_OK) {
        adcHandle = nullptr;
        return false;
    }

    adc_continuous_config_t config = {};
    config.pattern_num = SLOW_COUNT * 2;
    config.adc_pattern = pattern;
    config.sample_freq_hz = SAMPLE_RATE;
    config.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    config.format = ADC_DIGI_OUTPUT_FORMAT_TYPE1;

    adc_continuous_evt_cbs_t callbacks = {};
    callbacks.on_conv_done = onFrameDone;

    if (adc_continuous_config(adcHandle, &config) != ESP_OK ||
        adc_continuous_register_event_callbacks(adcHandle, &callbacks, nullptr) != ESP_OK ||
        adc_continuous_start(adcHandle) != ESP_OK) {
        adc_continuous_deinit(adcHandle);
        adcHandle = nullptr;
        return false;
    }
    return true;
}

bool AnalogSampler::begin(PerimeterReceiver* receiver) {
    perimeterReceiver = receiver;

    adc_cali_line_fitting_config_t calibrationConfig = {};
    calibrationConfig.unit_id = ADC_UNIT_1;
    calibrationConfig.atten = ADC_ATTEN_DB_12;
    calibrationConfig.bitwidth = ADC_BITWIDTH_12;
    calibrationConfig.default_vref = 1100;
    if (adc_cali_create_scheme_line_fitting(&calibrationConfig, &calibration) != ESP_OK) {
        calibration = nullptr;
    }

    if (!startAdc()) {
        Serial.println("[Analog] Could not start sampling - perimeter wire DISABLED");
        return false;
    }

    // Kerne 0: loop() og kursstyringen kører på kerne 1
    if (xTaskCreatePinnedToCore(samplerTask, "analog", 4096, nullptr, 2, nullptr, 0) != pdPASS) {
        adc_continuous_stop(adcHandle);
        adc_continuous_deinit(adcHandle);
        adcHandle = nullptr;
        Serial.println("[Analog] Could not start task - perimeter wire DISABLED");
        return false;
    }

    running = true;
    return true;
}

float AnalogSampler::readMilliVolts(int pin) {
    if (!running) {
        const int SAMPLES = 10;
        uint32_t sum = 0;
        for (int i = 0; i < SAMPLES; i++) {
            sum += analogReadMilliVolts(pin);
        }
        return (float)sum / SAMPLES;
    }

    for (int i = 0; i < SLOW_COUNT; i++) {
        if (SLOW_PINS[i] != pin) {
            continue;
        }
        int average = slowChannels[i].average;
        // Kalibreringen giver ca. 140 mV ved 0, så under LOW_RAW bruges en ret
        // linje ned til 0. Ellers ligner en tom indgang en strøm i motoren.
        const int LOW_RAW = 200;
        int milliVolts = 0;
        if (calibration != nullptr &&
            adc_cali_raw_to_voltage(calibration, max(average, LOW_RAW), &milliVolts) == ESP_OK) {
            return average < LOW_RAW ? (float)milliVolts * average / LOW_RAW : milliVolts;
        }
        return average * 3300.0f / 4095.0f;
    }
    return 0;
}
