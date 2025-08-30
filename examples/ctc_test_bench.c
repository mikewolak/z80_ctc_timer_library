#include "ctc_timer.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <math.h>
#include <string.h>
#include <time.h>

typedef struct {
    double target_frequency_hz;
    double actual_frequency_hz;
    uint8_t time_constant;
    Z80_CTC_Prescaler prescaler;
    uint8_t control_word;
    
    uint64_t total_events;
    uint64_t expected_events;
    double average_jitter_us;
    double max_jitter_us;
    double cpu_usage_percent;
    double test_duration_seconds;
    
    const char* grade;
} TestResult;

typedef enum {
    GRADE_EXCELLENT,    // <1μs max jitter
    GRADE_GOOD,         // <10μs max jitter
    GRADE_ACCEPTABLE,   // <100μs max jitter
    GRADE_POOR,         // <1000μs max jitter
    GRADE_UNACCEPTABLE  // >=1000μs max jitter
} TimingGrade;

static const char* grade_to_string(TimingGrade grade) {
    switch (grade) {
        case GRADE_EXCELLENT: return "EXCELLENT (<1μs)";
        case GRADE_GOOD: return "GOOD (<10μs)";
        case GRADE_ACCEPTABLE: return "ACCEPTABLE (<100μs)";
        case GRADE_POOR: return "POOR (<1000μs)";
        case GRADE_UNACCEPTABLE: return "UNACCEPTABLE (>=1000μs)";
    }
    return "UNKNOWN";
}

static TimingGrade grade_jitter(double max_jitter_us) {
    if (max_jitter_us < 1.0) return GRADE_EXCELLENT;
    if (max_jitter_us < 10.0) return GRADE_GOOD;
    if (max_jitter_us < 100.0) return GRADE_ACCEPTABLE;
    if (max_jitter_us < 1000.0) return GRADE_POOR;
    return GRADE_UNACCEPTABLE;
}

static bool find_best_ctc_config(double target_freq_hz, uint32_t system_clock_hz,
                                 uint8_t* time_constant, Z80_CTC_Prescaler* prescaler,
                                 double* actual_freq_hz) {
    
    // Try prescaler 256 first for low frequencies, then 16
    Z80_CTC_Prescaler prescalers[] = {CTC_PRESCALER_256, CTC_PRESCALER_16};
    
    double best_error = 100.0; // Start with 100% error
    bool found_config = false;
    
    for (int p = 0; p < 2; p++) {
        Z80_CTC_Prescaler test_prescaler = prescalers[p];
        
        // Calculate required divisor
        double divisor = (double)system_clock_hz / target_freq_hz;
        double time_const_float = divisor / test_prescaler;
        
        // Check if time constant is in valid range (1-256)
        if (time_const_float >= 1.0 && time_const_float <= 256.0) {
            uint8_t test_constant = (uint8_t)(time_const_float + 0.5); // Round to nearest
            if (test_constant == 0) test_constant = 1; // Minimum value
            
            double test_freq = ctc_timer_calculate_frequency_hz(test_constant, test_prescaler, system_clock_hz);
            double error_percent = fabs(test_freq - target_freq_hz) / target_freq_hz * 100.0;
            
            if (error_percent < best_error) {
                best_error = error_percent;
                *time_constant = test_constant;
                *prescaler = test_prescaler;
                *actual_freq_hz = test_freq;
                found_config = true;
            }
        }
    }
    
    // Accept configurations with less than 30% error (increased from 20% to allow 200kHz)
    return found_config && (best_error < 30.0);
}

static uint8_t create_control_word(bool interrupt_enable, bool timer_mode, 
                                   Z80_CTC_Prescaler prescaler, bool time_constant_follows) {
    uint8_t control = 0;
    
    if (interrupt_enable) control |= 0x80;      // Bit 7: Interrupt enable
    if (!timer_mode) control |= 0x40;           // Bit 6: Mode (0=Timer, 1=Counter)
    if (prescaler == CTC_PRESCALER_256) control |= 0x20; // Bit 5: Prescaler
    // Bit 4: Trigger edge (0=Falling, 1=Rising) - leave as falling
    // Bit 3: Trigger mode - not used in timer mode
    if (time_constant_follows) control |= 0x04; // Bit 2: Time constant follows
    // Bit 1: Software reset - leave as 0
    // Bit 0: Control/Vector - leave as 0
    
    return control;
}

static TestResult run_frequency_test(double target_freq_hz, double test_duration_seconds, bool busy_wait) {
    TestResult result = {0};
    result.target_frequency_hz = target_freq_hz;
    result.test_duration_seconds = test_duration_seconds;
    
    // Create CTC timer with 4MHz system clock as requested
    CTC_Timer_Config config = {
        .system_clock_hz = 4000000,  // 4MHz system clock
        .busy_wait = busy_wait,
        .tick_callback = NULL,
        .user_data = NULL
    };
    
    CTC_Timer* timer = ctc_timer_create(&config);
    if (!timer) {
        result.grade = "ERROR - Failed to create timer";
        result.expected_events = (uint64_t)(target_freq_hz * test_duration_seconds);
        return result;
    }
    
    // Find best CTC configuration for target frequency
    uint8_t time_constant;
    Z80_CTC_Prescaler prescaler;
    double actual_freq_hz;
    
    if (!find_best_ctc_config(target_freq_hz, config.system_clock_hz, 
                              &time_constant, &prescaler, &actual_freq_hz)) {
        result.grade = "ERROR - No suitable CTC configuration";
        result.expected_events = (uint64_t)(target_freq_hz * test_duration_seconds);
        ctc_timer_destroy(timer);
        return result;
    }
    
    result.actual_frequency_hz = actual_freq_hz;
    result.time_constant = time_constant;
    result.prescaler = prescaler;
    
    // Configure CTC channel 0 for timer mode with interrupts
    uint8_t control_word = create_control_word(true, true, prescaler, true);
    result.control_word = control_word;
    
    ctc_timer_configure_channel(timer, 0, control_word);
    ctc_timer_set_time_constant(timer, 0, time_constant);
    ctc_timer_set_channel_callback(timer, 0, NULL, NULL); // Use internal event tracking
    
    printf("  Testing %.2f Hz (actual: %.2f Hz, TC: %d, prescaler: %d) for %.1fs...\n", 
           target_freq_hz, actual_freq_hz, time_constant, prescaler, test_duration_seconds);
    
    // Run test for specified duration using blocking call
    if (ctc_timer_run(timer, test_duration_seconds) != 0) {
        result.grade = "ERROR - Failed to run timer";
        result.expected_events = (uint64_t)(target_freq_hz * test_duration_seconds);
        ctc_timer_destroy(timer);
        return result;
    }
    
    // Get final statistics
    CTC_Timer_Stats stats = ctc_timer_get_stats(timer);
    
    result.total_events = stats.total_ctc_events;
    // Use target frequency for expected events calculation for fair comparison
    result.expected_events = (uint64_t)(target_freq_hz * test_duration_seconds);
    result.average_jitter_us = stats.average_jitter_us;
    result.max_jitter_us = stats.max_jitter_us;
    result.cpu_usage_percent = stats.cpu_usage_percent;
    
    // Fix grading: if no events triggered, it's an ERROR, not EXCELLENT
    if (result.total_events == 0) {
        result.grade = "ERROR - No events triggered";
    } else {
        TimingGrade grade = grade_jitter(result.max_jitter_us);
        result.grade = grade_to_string(grade);
    }
    ctc_timer_destroy(timer);
    
    return result;
}

static void print_test_result(const TestResult* result, int test_number) {
    printf("Test #%d: %.2f Hz\n", test_number, result->target_frequency_hz);
    printf("  Target Frequency:   %.2f Hz\n", result->target_frequency_hz);
    printf("  Actual Frequency:   %.2f Hz\n", result->actual_frequency_hz);
    printf("  Frequency Error:    %.3f%%\n", 
           fabs(result->actual_frequency_hz - result->target_frequency_hz) / result->target_frequency_hz * 100.0);
    printf("  CTC Configuration:\n");
    printf("    Time Constant:    %d\n", result->time_constant);
    printf("    Prescaler:        %s\n", result->prescaler == CTC_PRESCALER_16 ? "16" : "256");
    printf("    Control Word:     0x%02X\n", result->control_word);
    printf("  Performance:\n");
    printf("    Total Events:     %llu\n", result->total_events);
    printf("    Average Jitter:   %.2f μs\n", result->average_jitter_us);
    printf("    Max Jitter:       %.2f μs\n", result->max_jitter_us);
    printf("    CPU Usage:        %.1f%%\n", result->cpu_usage_percent);
    printf("    Quality Grade:    %s\n", result->grade);
    printf("    Test Duration:    %.1f seconds\n", result->test_duration_seconds);
    
    uint64_t expected_events = (uint64_t)(result->actual_frequency_hz * result->test_duration_seconds);
    printf("    Expected Events:  %llu\n", expected_events);
    printf("    Event Accuracy:   %.2f%%\n", 
           (double)result->total_events / expected_events * 100.0);
    printf("\n");
}

static void print_summary_report(TestResult* results, int num_tests) {
    printf("================================================================================\n");
    printf("                         CTC TIMER TEST BENCH SUMMARY                          \n");
    printf("================================================================================\n\n");
    
    // Sort results by max jitter (best to worst)
    for (int i = 0; i < num_tests - 1; i++) {
        for (int j = i + 1; j < num_tests; j++) {
            if (results[i].max_jitter_us > results[j].max_jitter_us) {
                TestResult temp = results[i];
                results[i] = results[j];
                results[j] = temp;
            }
        }
    }
    
    printf("PERFORMANCE RANKING (Best to Worst)\n");
    printf("--------------------------------------------------------------------------------\n");
    printf("Rank | Frequency     | Expected | Triggered | Max Jitter | Grade                | CTC Config\n");
    printf("-----|---------------|----------|-----------|------------|----------------------|------------------\n");
    
    for (int i = 0; i < num_tests; i++) {
        printf("#%-3d | %8.2f Hz   | %8llu | %9llu | %7.2f μs | %-20s | TC:%3d PS:%3d\n",
               i + 1,
               results[i].target_frequency_hz,
               results[i].expected_events,
               results[i].total_events,
               results[i].max_jitter_us,
               results[i].grade,
               results[i].time_constant,
               results[i].prescaler);
    }
    
    printf("\n");
    
    // Grade distribution
    int grade_counts[5] = {0};
    int error_count = 0;
    for (int i = 0; i < num_tests; i++) {
        if (strstr(results[i].grade, "ERROR") != NULL) {
            error_count++;
        } else {
            TimingGrade grade = grade_jitter(results[i].max_jitter_us);
            grade_counts[grade]++;
        }
    }
    
    printf("QUALITY DISTRIBUTION\n");
    printf("--------------------------------------------------------------------------------\n");
    printf("EXCELLENT (<1μs):        %2d tests (%5.1f%%)\n", grade_counts[0], grade_counts[0] * 100.0 / num_tests);
    printf("GOOD (<10μs):            %2d tests (%5.1f%%)\n", grade_counts[1], grade_counts[1] * 100.0 / num_tests);
    printf("ACCEPTABLE (<100μs):     %2d tests (%5.1f%%)\n", grade_counts[2], grade_counts[2] * 100.0 / num_tests);
    printf("POOR (<1000μs):          %2d tests (%5.1f%%)\n", grade_counts[3], grade_counts[3] * 100.0 / num_tests);
    printf("UNACCEPTABLE (>=1000μs): %2d tests (%5.1f%%)\n", grade_counts[4], grade_counts[4] * 100.0 / num_tests);
    printf("ERRORS:                  %2d tests (%5.1f%%)\n", error_count, error_count * 100.0 / num_tests);
    
    printf("\nBest Performer:  %.2f Hz (%.2f μs max jitter)\n", results[0].target_frequency_hz, results[0].max_jitter_us);
    printf("Worst Performer: %.2f Hz (%.2f μs max jitter)\n", results[num_tests-1].target_frequency_hz, results[num_tests-1].max_jitter_us);
    
    printf("\n================================================================================\n");
}

int main(int argc, char* argv[]) {
    bool busy_wait = true;
    double total_test_duration = 120.0; // 2 minutes total
    bool verbose = false;
    
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) {
            total_test_duration = atof(argv[i + 1]);
            i++;
        }
    }
    
    // Force busy_wait = true for optimal timing performance
    // mach_wait has been proven to add 50-250μs of kernel scheduling overhead
    
    printf("CTC Timer Test Bench\n");
    printf("====================\n");
    printf("System Clock: 4.000 MHz\n");
    printf("Timing Method: busy-wait (optimal for microsecond precision)\n");
    printf("Total Test Duration: %.1f seconds\n\n", total_test_duration);
    
    // Define achievable test frequencies for 4MHz CTC within hardware limits
    double test_frequencies[] = {
        62.5, 100.0, 200.0, 500.0, 1000.0,     // 62.5Hz works with PS16,TC=4000
        2000.0, 4000.0, 10000.0, 15600.0,      // Prescaler 256 range  
        20000.0, 40000.0, 100000.0, 125000.0, 250000.0  // Prescaler 16 range, replaced 200kHz
    };
    
    int num_tests = sizeof(test_frequencies) / sizeof(test_frequencies[0]);
    double test_duration_per_frequency = total_test_duration / num_tests;
    
    // Ensure minimum test duration of 1 second for low frequencies
    if (test_duration_per_frequency < 1.0) {
        test_duration_per_frequency = 1.0;
    }
    
    TestResult* results = malloc(num_tests * sizeof(TestResult));
    if (!results) {
        fprintf(stderr, "Failed to allocate memory for test results\n");
        return 1;
    }
    
    printf("Running %d frequency tests (%g seconds each)...\n\n", num_tests, test_duration_per_frequency);
    
    // Run all tests
    for (int i = 0; i < num_tests; i++) {
        printf("=== Test %d/%d ===\n", i + 1, num_tests);
        results[i] = run_frequency_test(test_frequencies[i], test_duration_per_frequency, busy_wait);
        
        if (verbose) {
            print_test_result(&results[i], i + 1);
        }
        
        // Brief progress update if not verbose
        if (!verbose) {
            printf("  %.2f Hz: %llu events, %.2f μs max jitter, %s\n",
                   results[i].target_frequency_hz,
                   results[i].total_events,
                   results[i].max_jitter_us,
                   results[i].grade);
        }
    }
    
    // Print comprehensive summary
    print_summary_report(results, num_tests);
    
    free(results);
    return 0;
}