#include <stdio.h>
#include <unistd.h>
#include <math.h>
#include "z80_ctc.h"

static uint64_t event_count = 0;
static uint64_t system_ticks = 0;

// Simple callback for CTC events
static void ctc_event_callback(void* context) {
    event_count++;
    printf("CTC Event %llu at system tick %llu\n", event_count, system_ticks);
}

int main() {
    printf("Direct Z80 CTC Test\n");
    printf("==================\n");
    
    // Initialize CTC with 2MHz system clock
    Z80_CTC ctc;
    z80_ctc_init(&ctc, 2000000);
    
    // Configure Channel 0 for 1kHz timer (2MHz / (16 * 125) = 1600Hz)
    printf("Configuring Channel 0 for ~1.6kHz (TC=125, Prescaler=16)...\n");
    
    // Control word: 10000110 = Interrupt enable, Timer mode, Prescaler 16, Time constant follows
    z80_ctc_write_control(&ctc, 0, 0x86);
    z80_ctc_write_time_constant(&ctc, 0, 125);  // Time constant = 125
    z80_ctc_set_callback(&ctc, 0, ctc_event_callback, NULL);
    
    // Manually drive the CTC with system clock ticks
    printf("Driving CTC with manual system clock ticks...\n");
    printf("Expected frequency: 2MHz / (16 * 125) = 1600 Hz\n");
    printf("So we should see 1 CTC event every 1250 system ticks\n\n");
    
    // Drive for equivalent of 10ms (20,000 ticks at 2MHz)
    for (system_ticks = 1; system_ticks <= 20000; system_ticks++) {
        z80_ctc_clock_tick(&ctc);
        
        // Show progress every 5000 ticks
        if (system_ticks % 5000 == 0) {
            printf("System tick %llu, CTC events: %llu\n", system_ticks, event_count);
        }
    }
    
    printf("\nFinal Results:\n");
    printf("System ticks: %llu\n", system_ticks - 1);
    printf("CTC events: %llu\n", event_count);
    printf("Actual frequency: %.2f Hz (based on 10ms test)\n", event_count * 100.0);
    printf("Expected frequency: 1600 Hz\n");
    printf("Error: %.1f%%\n", fabs(event_count * 100.0 - 1600.0) / 1600.0 * 100.0);
    
    return 0;
}