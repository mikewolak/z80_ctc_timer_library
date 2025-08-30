#ifndef CTC_TIMER_H
#define CTC_TIMER_H

#include "z80_ctc.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CTC_Timer CTC_Timer;

typedef struct {
    uint32_t system_clock_hz;          // System clock frequency (default: 2000000 for 2MHz)
    bool busy_wait;                    // Use busy-wait for precise timing
    void (*tick_callback)(void* user_data);  // Called on each system tick
    void* user_data;                   // User data for callbacks
} CTC_Timer_Config;

typedef struct {
    uint64_t total_ticks;
    uint64_t total_ctc_events;         // Total CTC timer/counter events
    double average_jitter_us;
    double max_jitter_us;
    double cpu_usage_percent;
    uint64_t uptime_seconds;
} CTC_Timer_Stats;

// Core functions
CTC_Timer* ctc_timer_create(const CTC_Timer_Config* config);
void ctc_timer_destroy(CTC_Timer* timer);
bool ctc_timer_start(CTC_Timer* timer);
int ctc_timer_run(CTC_Timer* timer, double duration_seconds);
void ctc_timer_stop(CTC_Timer* timer);
bool ctc_timer_is_running(CTC_Timer* timer);

// CTC access functions
Z80_CTC* ctc_timer_get_ctc(CTC_Timer* timer);
void ctc_timer_configure_channel(CTC_Timer* timer, uint8_t channel, uint8_t control_word);
void ctc_timer_set_time_constant(CTC_Timer* timer, uint8_t channel, uint8_t constant);
void ctc_timer_set_channel_callback(CTC_Timer* timer, uint8_t channel, 
                                    Z80_CTC_Callback callback, void* context);
void ctc_timer_trigger_input(CTC_Timer* timer, uint8_t channel, bool state);

// Statistics and monitoring
CTC_Timer_Stats ctc_timer_get_stats(CTC_Timer* timer);
void ctc_timer_reset_stats(CTC_Timer* timer);

// Utility functions
double ctc_timer_calculate_frequency_hz(uint8_t time_constant, 
                                        Z80_CTC_Prescaler prescaler, 
                                        uint32_t system_clock_hz);
uint8_t ctc_timer_calculate_time_constant(double target_frequency_hz,
                                          Z80_CTC_Prescaler prescaler,
                                          uint32_t system_clock_hz);

#ifdef __cplusplus
}
#endif

#endif // CTC_TIMER_H