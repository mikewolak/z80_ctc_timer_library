#include "ctc_timer.h"
#include "os_timer.h"
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <mach/mach_time.h>
#include <math.h>

struct CTC_Timer {
    CTC_Timer_Config config;
    Z80_CTC ctc;
    OSTimer* os_timer;
    
    // Statistics tracking
    pthread_mutex_t stats_mutex;
    uint64_t total_ticks;
    uint64_t total_ctc_events;
    uint64_t start_time_us;
    double cpu_usage_percent;
    
    // Jitter tracking for CTC events
    uint64_t* event_timestamps;
    double* jitter_measurements;
    size_t event_history_size;
    size_t event_history_capacity;
    
    bool is_running;
};

static uint64_t get_host_time_us(void) {
    static mach_timebase_info_data_t timebase_info = {0};
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    return (mach_absolute_time() * timebase_info.numer) / (timebase_info.denom * 1000ULL);
}

// Internal callback for system clock ticks (4MHz)
static void system_clock_callback(OSTimerCallbackInfo* info __attribute__((unused)), void* user_data) {
    CTC_Timer* timer = (CTC_Timer*)user_data;
    
    pthread_mutex_lock(&timer->stats_mutex);
    timer->total_ticks++;
    pthread_mutex_unlock(&timer->stats_mutex);
    
    // Drive the CTC with each system clock tick (4MHz rate)
    z80_ctc_clock_tick(&timer->ctc);
    
    // Call user callback if set
    if (timer->config.tick_callback) {
        timer->config.tick_callback(timer->config.user_data);
    }
}

// Internal callback for CTC events (interrupts)
static void ctc_event_callback(void* context) {
    CTC_Timer* timer = (CTC_Timer*)context;
    uint64_t timestamp_us = get_host_time_us();
    
    pthread_mutex_lock(&timer->stats_mutex);
    
    timer->total_ctc_events++;
    
    // Store timestamp for jitter analysis
    if (timer->event_history_size < timer->event_history_capacity) {
        timer->event_timestamps[timer->event_history_size] = timestamp_us;
        
        // Calculate jitter if we have previous timestamp
        if (timer->event_history_size > 0) {
            uint64_t prev_timestamp = timer->event_timestamps[timer->event_history_size - 1];
            uint64_t actual_interval = timestamp_us - prev_timestamp;
            
            // For jitter calculation, we need the expected interval
            // This will be calculated based on CTC configuration during analysis
            timer->jitter_measurements[timer->event_history_size - 1] = (double)actual_interval;
        }
        
        timer->event_history_size++;
    }
    
    pthread_mutex_unlock(&timer->stats_mutex);
}

CTC_Timer* ctc_timer_create(const CTC_Timer_Config* config) {
    CTC_Timer* timer = calloc(1, sizeof(CTC_Timer));
    if (!timer) return NULL;
    
    timer->config = *config;
    
    // Initialize CTC with system clock frequency
    z80_ctc_init(&timer->ctc, config->system_clock_hz);
    
    // Allocate event history buffers (for 60 seconds of data at 500kHz = 30M events max)
    timer->event_history_capacity = 100000; // Cap at reasonable size
    timer->event_timestamps = malloc(timer->event_history_capacity * sizeof(uint64_t));
    timer->jitter_measurements = malloc(timer->event_history_capacity * sizeof(double));
    
    if (!timer->event_timestamps || !timer->jitter_measurements) {
        free(timer->event_timestamps);
        free(timer->jitter_measurements);
        free(timer);
        return NULL;
    }
    
    pthread_mutex_init(&timer->stats_mutex, NULL);
    
    return timer;
}

void ctc_timer_destroy(CTC_Timer* timer) {
    if (!timer) return;
    
    ctc_timer_stop(timer);
    
    pthread_mutex_destroy(&timer->stats_mutex);
    free(timer->event_timestamps);
    free(timer->jitter_measurements);
    free(timer);
}

bool ctc_timer_start(CTC_Timer* timer) {
    if (!timer || timer->is_running) return false;
    
    // Use 4 MHz OS timer to provide 4 MHz system clock to CTC (matches Z80 CTC spec)
    OSTimerConfig os_config = {
        .frequency_mhz = 4.0,  // Use 4.0 MHz to match test expectations and Z80 spec
        .callback = system_clock_callback,
        .user_data = timer,
        .use_busy_wait = timer->config.busy_wait,
        .verbose = false
    };
    
    timer->os_timer = os_timer_create(&os_config);
    if (!timer->os_timer) return false;
    
    // Reset statistics
    pthread_mutex_lock(&timer->stats_mutex);
    timer->total_ticks = 0;
    timer->total_ctc_events = 0;
    timer->event_history_size = 0;
    timer->start_time_us = get_host_time_us();
    pthread_mutex_unlock(&timer->stats_mutex);
    
    timer->is_running = true;
    return true;
}

// Run the CTC timer for a specific duration (blocking call like the original)
int ctc_timer_run(CTC_Timer* timer, double duration_seconds) {
    if (!timer) return -1;
    
    // Create OS timer if it doesn't exist
    if (!timer->os_timer) {
        if (!ctc_timer_start(timer)) {
            return -1;
        }
    } else {
        // Reset statistics if timer already exists
        pthread_mutex_lock(&timer->stats_mutex);
        timer->total_ticks = 0;
        timer->total_ctc_events = 0;
        timer->event_history_size = 0;
        timer->start_time_us = get_host_time_us();
        pthread_mutex_unlock(&timer->stats_mutex);
        
        timer->is_running = true;
    }
    
    // Use the blocking os_timer_run call like the original
    int result = os_timer_run(timer->os_timer, duration_seconds);
    
    timer->is_running = false;
    return result;
}

void ctc_timer_stop(CTC_Timer* timer) {
    if (!timer || !timer->is_running) return;
    
    os_timer_stop(timer->os_timer);
    os_timer_destroy(timer->os_timer);
    timer->os_timer = NULL;
    timer->is_running = false;
}

bool ctc_timer_is_running(CTC_Timer* timer) {
    return timer && timer->is_running;
}

Z80_CTC* ctc_timer_get_ctc(CTC_Timer* timer) {
    return timer ? &timer->ctc : NULL;
}

void ctc_timer_configure_channel(CTC_Timer* timer, uint8_t channel, uint8_t control_word) {
    if (!timer) return;
    z80_ctc_write_control(&timer->ctc, channel, control_word);
}

void ctc_timer_set_time_constant(CTC_Timer* timer, uint8_t channel, uint8_t constant) {
    if (!timer) return;
    z80_ctc_write_time_constant(&timer->ctc, channel, constant);
}

void ctc_timer_set_channel_callback(CTC_Timer* timer, uint8_t channel, 
                                    Z80_CTC_Callback callback, void* context) {
    if (!timer) return;
    
    // If no callback provided, use our internal event tracker
    if (!callback) {
        z80_ctc_set_callback(&timer->ctc, channel, ctc_event_callback, timer);
    } else {
        z80_ctc_set_callback(&timer->ctc, channel, callback, context);
    }
}

void ctc_timer_trigger_input(CTC_Timer* timer, uint8_t channel, bool state) {
    if (!timer) return;
    z80_ctc_trigger_input(&timer->ctc, channel, state);
}

CTC_Timer_Stats ctc_timer_get_stats(CTC_Timer* timer) {
    CTC_Timer_Stats stats = {0};
    if (!timer) return stats;
    
    pthread_mutex_lock(&timer->stats_mutex);
    
    stats.total_ticks = timer->total_ticks;
    stats.total_ctc_events = timer->total_ctc_events;
    stats.uptime_seconds = (get_host_time_us() - timer->start_time_us) / 1000000;
    
    // Calculate jitter statistics from event history
    if (timer->event_history_size > 1) {
        double total_jitter = 0.0;
        double max_jitter = 0.0;
        size_t jitter_samples = timer->event_history_size - 1;
        
        // Calculate expected interval from the first few samples
        double expected_interval_us = 0.0;
        if (jitter_samples >= 10) {
            // Use average of first 10 intervals as expected
            double total_intervals = 0.0;
            for (size_t i = 1; i < 11 && i < timer->event_history_size; i++) {
                total_intervals += timer->event_timestamps[i] - timer->event_timestamps[i-1];
            }
            expected_interval_us = total_intervals / 10.0;
        }
        
        // Calculate jitter for all samples
        for (size_t i = 1; i < timer->event_history_size; i++) {
            uint64_t actual_interval = timer->event_timestamps[i] - timer->event_timestamps[i-1];
            double jitter = fabs((double)actual_interval - expected_interval_us);
            total_jitter += jitter;
            if (jitter > max_jitter) max_jitter = jitter;
        }
        
        stats.average_jitter_us = total_jitter / jitter_samples;
        stats.max_jitter_us = max_jitter;
    }
    
    // Get CPU usage from OS timer if available
    if (timer->os_timer) {
        OSTimerStats os_stats;
        os_timer_get_stats(timer->os_timer, &os_stats);
        stats.cpu_usage_percent = os_stats.cpu_usage_percent;
    }
    
    pthread_mutex_unlock(&timer->stats_mutex);
    
    return stats;
}

void ctc_timer_reset_stats(CTC_Timer* timer) {
    if (!timer) return;
    
    pthread_mutex_lock(&timer->stats_mutex);
    timer->total_ticks = 0;
    timer->total_ctc_events = 0;
    timer->event_history_size = 0;
    timer->start_time_us = get_host_time_us();
    pthread_mutex_unlock(&timer->stats_mutex);
}

double ctc_timer_calculate_frequency_hz(uint8_t time_constant, 
                                        Z80_CTC_Prescaler prescaler, 
                                        uint32_t system_clock_hz) {
    uint16_t actual_constant = (time_constant == 0) ? 256 : time_constant;
    return (double)system_clock_hz / (prescaler * actual_constant);
}

uint8_t ctc_timer_calculate_time_constant(double target_frequency_hz,
                                          Z80_CTC_Prescaler prescaler,
                                          uint32_t system_clock_hz) {
    if (target_frequency_hz <= 0) return 255;
    
    double divisor = (double)system_clock_hz / target_frequency_hz;
    uint16_t constant = (uint16_t)(divisor / prescaler + 0.5); // Round to nearest
    
    if (constant > 256) return 255; // Can't achieve this frequency
    if (constant == 0) return 1;   // Minimum value
    
    return (constant == 256) ? 0 : (uint8_t)constant; // 0 represents 256
}