#include "ctc_timer.h"
#include <stdio.h>
#include <unistd.h>

static void simple_callback(void* context) {
    int* counter = (int*)context;
    (*counter)++;
    printf("CTC event %d\n", *counter);
}

int main() {
    printf("Simple CTC Timer Test\n");
    printf("====================\n");
    
    // Create CTC timer with 2MHz system clock
    CTC_Timer_Config config = {
        .system_clock_hz = 2000000,  // 2MHz
        .busy_wait = true,
        .tick_callback = NULL,
        .user_data = NULL
    };
    
    printf("Creating CTC timer...\n");
    CTC_Timer* timer = ctc_timer_create(&config);
    if (!timer) {
        printf("ERROR: Failed to create CTC timer\n");
        return 1;
    }
    
    // Configure for 1kHz (should work with prescaler 16, TC=125)
    printf("Configuring CTC for 1kHz...\n");
    uint8_t control_word = 0x86;  // Interrupt enable, timer mode, prescaler 16, time constant follows
    ctc_timer_configure_channel(timer, 0, control_word);
    ctc_timer_set_time_constant(timer, 0, 125);  // 2MHz / (16 * 125) = 1kHz
    
    int event_count = 0;
    ctc_timer_set_channel_callback(timer, 0, simple_callback, &event_count);
    
    printf("Starting timer...\n");
    if (!ctc_timer_start(timer)) {
        printf("ERROR: Failed to start timer\n");
        ctc_timer_destroy(timer);
        return 1;
    }
    
    printf("Running for 3 seconds...\n");
    sleep(3);
    
    CTC_Timer_Stats stats = ctc_timer_get_stats(timer);
    printf("\nResults:\n");
    printf("  Total system ticks: %llu\n", stats.total_ticks);
    printf("  Total CTC events: %llu\n", stats.total_ctc_events);
    printf("  Event count: %d\n", event_count);
    printf("  Expected events: ~3\n");
    
    ctc_timer_stop(timer);
    ctc_timer_destroy(timer);
    
    return 0;
}