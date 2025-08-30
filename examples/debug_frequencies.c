#include "ctc_timer.h"
#include <stdio.h>
#include <math.h>

int main() {
    uint32_t system_clock = 2000000; // 2MHz
    
    printf("Z80 CTC Frequency Analysis (2MHz System Clock)\n");
    printf("===============================================\n\n");
    
    printf("Prescaler 16:\n");
    printf("-------------\n");
    printf("Min frequency: %.2f Hz (TC=256)\n", (double)system_clock / (16 * 256));
    printf("Max frequency: %.2f Hz (TC=1)\n", (double)system_clock / (16 * 1));
    
    printf("\nPrescaler 256:\n");
    printf("--------------\n");
    printf("Min frequency: %.2f Hz (TC=256)\n", (double)system_clock / (256 * 256));
    printf("Max frequency: %.2f Hz (TC=1)\n", (double)system_clock / (256 * 1));
    
    printf("\nTest specific frequencies:\n");
    printf("-------------------------\n");
    
    double test_freqs[] = {1, 10, 100, 1000, 10000, 100000};
    int num_freqs = sizeof(test_freqs) / sizeof(test_freqs[0]);
    
    for (int i = 0; i < num_freqs; i++) {
        double target = test_freqs[i];
        printf("\nTarget: %.0f Hz\n", target);
        
        // Try prescaler 256
        double divisor = (double)system_clock / target;
        double tc_256 = divisor / 256.0;
        if (tc_256 >= 1.0 && tc_256 <= 256.0) {
            uint8_t tc = (uint8_t)(tc_256 + 0.5);
            double actual = (double)system_clock / (256 * tc);
            double error = fabs(actual - target) / target * 100.0;
            printf("  PS 256: TC=%d, actual=%.2f Hz, error=%.1f%%\n", tc, actual, error);
        } else {
            printf("  PS 256: Not possible (TC=%.2f)\n", tc_256);
        }
        
        // Try prescaler 16
        double tc_16 = divisor / 16.0;
        if (tc_16 >= 1.0 && tc_16 <= 256.0) {
            uint8_t tc = (uint8_t)(tc_16 + 0.5);
            double actual = (double)system_clock / (16 * tc);
            double error = fabs(actual - target) / target * 100.0;
            printf("  PS 16:  TC=%d, actual=%.2f Hz, error=%.1f%%\n", tc, actual, error);
        } else {
            printf("  PS 16:  Not possible (TC=%.2f)\n", tc_16);
        }
    }
    
    return 0;
}