#include "ctc_timer.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <mach/mach_time.h>

// High precision timing structure for each CTC event
typedef struct {
    uint64_t event_number;
    uint64_t mach_timestamp;      // High precision mach_absolute_time
    double timestamp_us;          // Microsecond timestamp
    double interval_from_start_us; // Time since test start
    double interval_from_prev_us;  // Time since previous event
    double expected_interval_us;   // Expected interval based on CTC config
    double timing_error_us;       // Error vs expected timing
    double timing_error_percent;  // Percentage error
} CTC_Event_Record;

// Comprehensive test configuration
typedef struct {
    char test_name[64];
    double target_frequency_hz;
    uint8_t time_constant;
    Z80_CTC_Prescaler prescaler;
    uint8_t control_word;
    double actual_frequency_hz;
    double expected_interval_us;
    
    // Test parameters
    double test_duration_seconds;
    uint64_t expected_event_count;
    
    // Results
    uint64_t actual_event_count;
    double actual_average_frequency_hz;
    double frequency_error_percent;
    
    // Timing statistics
    double min_interval_us;
    double max_interval_us;
    double average_interval_us;
    double interval_std_dev_us;
    
    // Error statistics
    double min_error_us;
    double max_error_us;
    double average_error_us;
    double rms_error_us;
    double max_error_percent;
    double average_error_percent;
    
    // Jitter analysis
    double peak_to_peak_jitter_us;
    double jitter_std_dev_us;
    
    // Event records (limited to reasonable size)
    CTC_Event_Record *events;
    size_t event_capacity;
    size_t event_count;
    
    // Test quality grade
    char quality_grade[32];
    char performance_notes[256];
} Comprehensive_Test_Result;

// Global test state
static Comprehensive_Test_Result *current_test = NULL;
static uint64_t test_start_time = 0;
static mach_timebase_info_data_t timebase_info = {0};

// High precision timing functions
static inline uint64_t get_mach_time(void) {
    return mach_absolute_time();
}

static inline double mach_to_microseconds(uint64_t mach_time) {
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    return (double)(mach_time * timebase_info.numer) / (timebase_info.denom * 1000.0);
}

// CTC event callback with high precision timing capture
static void comprehensive_ctc_callback(void* context __attribute__((unused))) {
    if (!current_test || current_test->event_count >= current_test->event_capacity) {
        return;
    }
    
    // Capture timestamp as quickly as possible
    uint64_t event_mach_time = get_mach_time();
    double event_timestamp_us = mach_to_microseconds(event_mach_time);
    
    CTC_Event_Record *event = &current_test->events[current_test->event_count];
    event->event_number = current_test->event_count + 1;
    event->mach_timestamp = event_mach_time;
    event->timestamp_us = event_timestamp_us;
    event->interval_from_start_us = mach_to_microseconds(event_mach_time - test_start_time);
    event->expected_interval_us = current_test->expected_interval_us;
    
    // Calculate interval from previous event
    if (current_test->event_count > 0) {
        CTC_Event_Record *prev_event = &current_test->events[current_test->event_count - 1];
        event->interval_from_prev_us = event->timestamp_us - prev_event->timestamp_us;
        
        // Calculate timing error
        event->timing_error_us = event->interval_from_prev_us - event->expected_interval_us;
        event->timing_error_percent = (event->timing_error_us / event->expected_interval_us) * 100.0;
    } else {
        event->interval_from_prev_us = 0.0;
        event->timing_error_us = 0.0;
        event->timing_error_percent = 0.0;
    }
    
    current_test->event_count++;
}

// Create comprehensive test configuration
static Comprehensive_Test_Result* create_test_config(const char* name, double target_freq_hz, 
                                                    uint8_t time_constant, Z80_CTC_Prescaler prescaler,
                                                    double test_duration_seconds, uint32_t system_clock_hz) {
    Comprehensive_Test_Result *test = calloc(1, sizeof(Comprehensive_Test_Result));
    if (!test) return NULL;
    
    strncpy(test->test_name, name, sizeof(test->test_name) - 1);
    test->target_frequency_hz = target_freq_hz;
    test->time_constant = time_constant;
    test->prescaler = prescaler;
    test->test_duration_seconds = test_duration_seconds;
    
    // Calculate actual frequency and expected interval
    test->actual_frequency_hz = ctc_timer_calculate_frequency_hz(time_constant, prescaler, system_clock_hz);
    test->expected_interval_us = 1000000.0 / test->actual_frequency_hz;
    test->expected_event_count = (uint64_t)(test->actual_frequency_hz * test_duration_seconds);
    
    // Create control word
    test->control_word = 0x80;  // Interrupt enable
    test->control_word |= 0x04; // Time constant follows
    if (prescaler == CTC_PRESCALER_256) {
        test->control_word |= 0x20;  // Prescaler 256
    }
    // Timer mode is default (bit 6 = 0)
    
    // Allocate event storage (cap at reasonable size)
    test->event_capacity = (size_t)fmin(test->expected_event_count + 1000, 100000);
    test->events = calloc(test->event_capacity, sizeof(CTC_Event_Record));
    
    if (!test->events) {
        free(test);
        return NULL;
    }
    
    return test;
}

// Statistical analysis functions
static void calculate_statistics(Comprehensive_Test_Result *test) {
    if (test->event_count < 2) return;
    
    // Initialize min/max values
    test->min_interval_us = test->events[1].interval_from_prev_us;
    test->max_interval_us = test->events[1].interval_from_prev_us;
    test->min_error_us = test->events[1].timing_error_us;
    test->max_error_us = test->events[1].timing_error_us;
    
    double sum_intervals = 0.0;
    double sum_errors = 0.0;
    double sum_error_squares = 0.0;
    double sum_error_percent = 0.0;
    double max_error_percent = 0.0;
    
    // Calculate basic statistics
    for (size_t i = 1; i < test->event_count; i++) {
        CTC_Event_Record *event = &test->events[i];
        
        // Interval statistics
        sum_intervals += event->interval_from_prev_us;
        if (event->interval_from_prev_us < test->min_interval_us) {
            test->min_interval_us = event->interval_from_prev_us;
        }
        if (event->interval_from_prev_us > test->max_interval_us) {
            test->max_interval_us = event->interval_from_prev_us;
        }
        
        // Error statistics
        sum_errors += event->timing_error_us;
        sum_error_squares += event->timing_error_us * event->timing_error_us;
        sum_error_percent += fabs(event->timing_error_percent);
        
        if (fabs(event->timing_error_percent) > max_error_percent) {
            max_error_percent = fabs(event->timing_error_percent);
        }
        
        if (event->timing_error_us < test->min_error_us) {
            test->min_error_us = event->timing_error_us;
        }
        if (event->timing_error_us > test->max_error_us) {
            test->max_error_us = event->timing_error_us;
        }
    }
    
    size_t interval_count = test->event_count - 1;
    test->average_interval_us = sum_intervals / interval_count;
    test->average_error_us = sum_errors / interval_count;
    test->average_error_percent = sum_error_percent / interval_count;
    test->max_error_percent = max_error_percent;
    
    // Calculate RMS error
    test->rms_error_us = sqrt(sum_error_squares / interval_count);
    
    // Calculate standard deviations
    double sum_interval_var = 0.0;
    for (size_t i = 1; i < test->event_count; i++) {
        double dev = test->events[i].interval_from_prev_us - test->average_interval_us;
        sum_interval_var += dev * dev;
    }
    test->interval_std_dev_us = sqrt(sum_interval_var / interval_count);
    test->jitter_std_dev_us = test->interval_std_dev_us;
    
    // Peak-to-peak jitter
    test->peak_to_peak_jitter_us = test->max_interval_us - test->min_interval_us;
    
    // Calculate actual frequency and frequency error
    // For tests that hit the event capacity limit, use the actual captured duration
    // instead of the scheduled test duration to get accurate frequency measurement
    double actual_capture_duration_seconds;
    if (test->event_count >= test->event_capacity) {
        // High-frequency test that hit the capture limit - use actual capture duration
        double capture_duration_us = test->events[test->event_count - 1].timestamp_us - test->events[0].timestamp_us;
        actual_capture_duration_seconds = capture_duration_us / 1000000.0;
    } else {
        // Low-frequency test that captured all events - use scheduled duration
        actual_capture_duration_seconds = test->test_duration_seconds;
    }
    
    // Event count includes the initial event at t=0, so we use (event_count - 1) for intervals
    test->actual_average_frequency_hz = (test->event_count - 1) / actual_capture_duration_seconds;
    // Compare measured frequency against CTC CALCULATED frequency (not target)
    // This shows how close our timing measurements are to the hardware's actual frequency
    test->frequency_error_percent = ((test->actual_average_frequency_hz - test->actual_frequency_hz) / test->actual_frequency_hz) * 100.0;
}

// Quality grading system
static void grade_test_performance(Comprehensive_Test_Result *test) {
    double max_jitter = test->peak_to_peak_jitter_us;
    double freq_error = fabs(test->frequency_error_percent);
    
    if (max_jitter < 1.0 && freq_error < 0.01) {
        strcpy(test->quality_grade, "EXCELLENT");
        strcpy(test->performance_notes, "Sub-microsecond jitter, <0.01% frequency error");
    } else if (max_jitter < 10.0 && freq_error < 0.1) {
        strcpy(test->quality_grade, "VERY GOOD");
        strcpy(test->performance_notes, "<10μs jitter, <0.1% frequency error");
    } else if (max_jitter < 100.0 && freq_error < 1.0) {
        strcpy(test->quality_grade, "GOOD");
        strcpy(test->performance_notes, "<100μs jitter, <1% frequency error");
    } else if (max_jitter < 1000.0 && freq_error < 5.0) {
        strcpy(test->quality_grade, "ACCEPTABLE");
        strcpy(test->performance_notes, "<1ms jitter, <5% frequency error");
    } else if (max_jitter < 10000.0 && freq_error < 10.0) {
        strcpy(test->quality_grade, "POOR");
        strcpy(test->performance_notes, "<10ms jitter, <10% frequency error");
    } else {
        strcpy(test->quality_grade, "UNACCEPTABLE");
        strcpy(test->performance_notes, ">10ms jitter or >10% frequency error");
    }
}

// Run comprehensive test
static Comprehensive_Test_Result* run_comprehensive_test(const char* name, double target_freq_hz,
                                                        uint8_t time_constant, Z80_CTC_Prescaler prescaler,
                                                        double test_duration_seconds, bool busy_wait) {
    printf("=== %s ===\n", name);
    printf("Target: %.2f Hz, TC: %d, Prescaler: %s\n", 
           target_freq_hz, time_constant, prescaler == CTC_PRESCALER_16 ? "16" : "256");
    
    // Create test configuration
    Comprehensive_Test_Result *test = create_test_config(name, target_freq_hz, time_constant, 
                                                        prescaler, test_duration_seconds, 4000000);  // 4MHz system clock
    if (!test) {
        printf("ERROR: Failed to create test configuration\n\n");
        return NULL;
    }
    
    printf("Calculated actual frequency: %.6f Hz\n", test->actual_frequency_hz);
    printf("Expected interval: %.6f μs\n", test->expected_interval_us);
    printf("Control word: 0x%02X\n", test->control_word);
    
    // Create CTC timer
    CTC_Timer_Config config = {
        .system_clock_hz = 4000000,  // 4MHz system clock to match Z80 CTC spec
        .busy_wait = busy_wait,
        .tick_callback = NULL,
        .user_data = NULL
    };
    
    CTC_Timer* timer = ctc_timer_create(&config);
    if (!timer) {
        printf("ERROR: Failed to create CTC timer\n\n");
        free(test->events);
        free(test);
        return NULL;
    }
    
    // Configure CTC channel
    ctc_timer_configure_channel(timer, 0, test->control_word);
    ctc_timer_set_time_constant(timer, 0, time_constant);
    ctc_timer_set_channel_callback(timer, 0, comprehensive_ctc_callback, NULL);
    
    // Set global test state
    current_test = test;
    test_start_time = get_mach_time();
    
    printf("Running test for %.3f seconds...\n", test_duration_seconds);
    
    // Run the test
    int result = ctc_timer_run(timer, test_duration_seconds);
    
    if (result != 0) {
        printf("ERROR: CTC timer run failed\n\n");
        ctc_timer_destroy(timer);
        free(test->events);
        free(test);
        current_test = NULL;
        return NULL;
    }
    
    // Calculate statistics
    test->actual_event_count = test->event_count;
    calculate_statistics(test);
    grade_test_performance(test);
    
    // Cleanup
    ctc_timer_destroy(timer);
    current_test = NULL;
    
    printf("Test completed: %zu events captured\n\n", test->event_count);
    return test;
}

// Print detailed test results
static void print_detailed_results(Comprehensive_Test_Result *test) {
    printf("================================================================================\n");
    printf("DETAILED TEST RESULTS: %s\n", test->test_name);
    printf("================================================================================\n\n");
    
    // Configuration
    printf("CTC CONFIGURATION:\n");
    printf("  Target Frequency:     %.6f Hz\n", test->target_frequency_hz);
    printf("  Time Constant:        %d\n", test->time_constant);
    printf("  Prescaler:            %s\n", test->prescaler == CTC_PRESCALER_16 ? "16" : "256");
    printf("  Control Word:         0x%02X\n", test->control_word);
    printf("  System Clock:         1.000000 MHz\n");
    printf("  Calculated Frequency: %.6f Hz\n", test->actual_frequency_hz);
    printf("  Expected Interval:    %.6f μs\n\n", test->expected_interval_us);
    
    // Test parameters
    printf("TEST PARAMETERS:\n");
    printf("  Test Duration:        %.3f seconds\n", test->test_duration_seconds);
    printf("  Expected Events:      %llu\n", test->expected_event_count);
    printf("  Actual Events:        %llu\n\n", (unsigned long long)test->actual_event_count);
    
    // Frequency analysis
    printf("FREQUENCY ANALYSIS:\n");
    printf("  Target Frequency:     %.6f Hz\n", test->target_frequency_hz);
    printf("  Calculated Frequency: %.6f Hz\n", test->actual_frequency_hz);
    printf("  Measured Frequency:   %.6f Hz\n", test->actual_average_frequency_hz);
    printf("  Frequency Error:      %.6f%% (%.6f Hz off target)\n", 
           test->frequency_error_percent, 
           test->actual_average_frequency_hz - test->target_frequency_hz);
    printf("  Calculated vs Target: %.6f%% error\n\n",
           ((test->actual_frequency_hz - test->target_frequency_hz) / test->target_frequency_hz) * 100.0);
    
    // Timing statistics
    printf("TIMING STATISTICS:\n");
    printf("  Expected Interval:    %.6f μs\n", test->expected_interval_us);
    printf("  Average Interval:     %.6f μs\n", test->average_interval_us);
    printf("  Min Interval:         %.6f μs\n", test->min_interval_us);
    printf("  Max Interval:         %.6f μs\n", test->max_interval_us);
    printf("  Interval Std Dev:     %.6f μs\n\n", test->interval_std_dev_us);
    
    // Error analysis
    printf("ERROR ANALYSIS:\n");
    printf("  Average Error:        %.6f μs (%.6f%%)\n", test->average_error_us, test->average_error_percent);
    printf("  Min Error:            %.6f μs\n", test->min_error_us);
    printf("  Max Error:            %.6f μs\n", test->max_error_us);
    printf("  Max Error Percent:    %.6f%%\n", test->max_error_percent);
    printf("  RMS Error:            %.6f μs\n\n", test->rms_error_us);
    
    // Jitter analysis
    printf("JITTER ANALYSIS:\n");
    printf("  Peak-to-Peak Jitter:  %.6f μs\n", test->peak_to_peak_jitter_us);
    printf("  Jitter Std Dev:       %.6f μs\n\n", test->jitter_std_dev_us);
    
    // Quality assessment
    printf("QUALITY ASSESSMENT:\n");
    printf("  Grade:                %s\n", test->quality_grade);
    printf("  Performance Notes:    %s\n\n", test->performance_notes);
    
    // Sample timing data (first 10 and last 10 events)
    printf("SAMPLE TIMING DATA:\n");
    printf("Event# | Timestamp(μs) | Interval(μs) | Error(μs) | Error(%%)\n");
    printf("-------|---------------|--------------|-----------|----------\n");
    
    size_t sample_count = fmin(10, test->event_count);
    for (size_t i = 1; i < sample_count; i++) {
        CTC_Event_Record *event = &test->events[i];
        printf("%6llu | %13.3f | %12.6f | %9.6f | %8.4f\n",
               (unsigned long long)event->event_number, event->interval_from_start_us,
               event->interval_from_prev_us, event->timing_error_us,
               event->timing_error_percent);
    }
    
    if (test->event_count > 20) {
        printf("  ...  |      ...      |     ...      |    ...    |   ...\n");
        for (size_t i = test->event_count - 10; i < test->event_count; i++) {
            CTC_Event_Record *event = &test->events[i];
            printf("%6llu | %13.3f | %12.6f | %9.6f | %8.4f\n",
                   (unsigned long long)event->event_number, event->interval_from_start_us,
                   event->interval_from_prev_us, event->timing_error_us,
                   event->timing_error_percent);
        }
    }
    printf("\n");
}

// Print summary table
static void print_summary_table(Comprehensive_Test_Result **tests, int num_tests) {
    printf("================================================================================\n");
    printf("                    COMPREHENSIVE CTC TEST SUMMARY                             \n");
    printf("================================================================================\n\n");
    
    printf("Test Configuration Details:\n");
    printf("Rank | Test Name              | Target(Hz) | TC | PS | Actual(Hz) | Freq Err(%%) | Max Jitter(μs) | Grade\n");
    printf("-----|------------------------|------------|----|----|------------|--------------|----------------|----------\n");
    
    for (int i = 0; i < num_tests; i++) {
        if (!tests[i]) continue;
        
        printf("%4d | %-22s | %10.2f | %2d |%3s | %10.6f | %12.6f | %14.6f | %s\n",
               i + 1, tests[i]->test_name,
               tests[i]->target_frequency_hz,
               tests[i]->time_constant,
               tests[i]->prescaler == CTC_PRESCALER_16 ? "16" : "256",
               tests[i]->actual_frequency_hz,
               tests[i]->frequency_error_percent,
               tests[i]->peak_to_peak_jitter_us,
               tests[i]->quality_grade);
    }
    printf("\n");
}

int main(int argc, char* argv[]) {
    bool busy_wait = true;
    double test_duration = 5.0;
    bool verbose __attribute__((unused)) = false;
    bool detailed_output = false;
    
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "--detailed") == 0) {
            detailed_output = true;
        } else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) {
            test_duration = atof(argv[i + 1]);
            i++;
        }
    }
    
    // Force busy_wait = true for optimal timing performance
    // mach_wait has been proven to add 50-250μs of kernel scheduling overhead
    
    printf("COMPREHENSIVE CTC TIMER TEST SUITE\n");
    printf("==================================\n");
    printf("System Clock: 4.000 MHz\n");
    printf("Timing Method: busy-wait (optimal for microsecond precision)\n");
    printf("Test Duration: %.1f seconds per test\n", test_duration);
    printf("High Precision Timing: mach_absolute_time()\n\n");
    
    // Initialize timing system
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    // Define comprehensive test suite
    Comprehensive_Test_Result *tests[20];
    int test_count = 0;
    
    // Low frequency tests (prescaler 256) - 4MHz system clock
    // For 4MHz clock: Frequency = 4000000 / (prescaler * time_constant)
    tests[test_count++] = run_comprehensive_test("Low Freq 100Hz PS256", 100.0, 156, CTC_PRESCALER_256, test_duration, busy_wait);  // 4MHz/(256*156) = 100.16Hz
    tests[test_count++] = run_comprehensive_test("Low Freq 200Hz PS256", 200.0, 78, CTC_PRESCALER_256, test_duration, busy_wait);   // 4MHz/(256*78) = 200.32Hz
    tests[test_count++] = run_comprehensive_test("Low Freq 500Hz PS256", 500.0, 31, CTC_PRESCALER_256, test_duration, busy_wait);   // 4MHz/(256*31) = 504.03Hz
    tests[test_count++] = run_comprehensive_test("Low Freq 976Hz PS256", 976.0, 16, CTC_PRESCALER_256, test_duration, busy_wait);   // 4MHz/(256*16) = 976.56Hz
    
    // Medium frequency tests (prescaler 16) - 4MHz system clock 
    tests[test_count++] = run_comprehensive_test("Med Freq 1kHz PS16", 1000.0, 250, CTC_PRESCALER_16, test_duration, busy_wait);  // 4MHz/(16*250) = 1000Hz
    tests[test_count++] = run_comprehensive_test("Med Freq 2kHz PS16", 2000.0, 125, CTC_PRESCALER_16, test_duration, busy_wait);  // 4MHz/(16*125) = 2000Hz
    tests[test_count++] = run_comprehensive_test("Med Freq 5kHz PS16", 5000.0, 50, CTC_PRESCALER_16, test_duration, busy_wait);   // 4MHz/(16*50) = 5000Hz
    tests[test_count++] = run_comprehensive_test("Med Freq 10kHz PS16", 10000.0, 25, CTC_PRESCALER_16, test_duration, busy_wait); // 4MHz/(16*25) = 10000Hz
    
    // High frequency tests (prescaler 16) - 4MHz system clock
    tests[test_count++] = run_comprehensive_test("High Freq 20.8kHz PS16", 20833.0, 12, CTC_PRESCALER_16, test_duration, busy_wait); // 4MHz/(16*12) = 20833Hz
    tests[test_count++] = run_comprehensive_test("High Freq 50kHz PS16", 50000.0, 5, CTC_PRESCALER_16, test_duration, busy_wait);    // 4MHz/(16*5) = 50000Hz
    tests[test_count++] = run_comprehensive_test("High Freq 125kHz PS16", 125000.0, 2, CTC_PRESCALER_16, test_duration, busy_wait);  // 4MHz/(16*2) = 125000Hz
    tests[test_count++] = run_comprehensive_test("Ultra High 250kHz PS16", 250000.0, 1, CTC_PRESCALER_16, test_duration, busy_wait); // 4MHz/(16*1) = 250000Hz
    
    // Edge case tests - 4MHz system clock
    tests[test_count++] = run_comprehensive_test("Max TC 255 PS16", 980.0, 255, CTC_PRESCALER_16, test_duration, busy_wait);  // 4MHz/(16*255) = 980.39Hz
    tests[test_count++] = run_comprehensive_test("Min TC 1 PS16", 250000.0, 1, CTC_PRESCALER_16, test_duration, busy_wait);  // 4MHz/(16*1) = 250000Hz
    tests[test_count++] = run_comprehensive_test("Max TC 255 PS256", 61.0, 255, CTC_PRESCALER_256, test_duration, busy_wait); // 4MHz/(256*255) = 61.27Hz
    
    // Print results
    print_summary_table(tests, test_count);
    
    if (detailed_output) {
        for (int i = 0; i < test_count; i++) {
            if (tests[i]) {
                print_detailed_results(tests[i]);
            }
        }
    }
    
    // Cleanup
    for (int i = 0; i < test_count; i++) {
        if (tests[i]) {
            free(tests[i]->events);
            free(tests[i]);
        }
    }
    
    return 0;
}