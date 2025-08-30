#import <Foundation/Foundation.h>
#import <stdio.h>
#import <math.h>
#include "timing_analysis.h"

void calculate_music_timing(double sample_rate, uint32_t buffer_size, 
                           MusicTiming *music, TimingAnalysis *analysis) {
    analysis->sample_rate = sample_rate;
    analysis->buffer_size = buffer_size;
    analysis->bpm = music->bpm;
    analysis->beats_per_bar = music->beats_per_bar;
    analysis->beat_value = music->beat_value;
    
    // Calculate samples per beat
    double beats_per_second = music->bpm / 60.0;
    analysis->expected_samples_per_beat = sample_rate / beats_per_second;
    
    // Calculate expected interval in microseconds
    analysis->expected_interval_us = (buffer_size * 1000000.0) / sample_rate;
    
    // Calculate expected callbacks for 5 seconds
    analysis->expected_callbacks = (uint64_t)(5.0 * sample_rate / buffer_size);
    
    // Calculate ticks per beat at 960 PPQ
    analysis->ppq_resolution = 960;
    analysis->expected_ticks_per_beat = 960.0;
}

void calculate_ppq_timing(double bpm, int ppq, double sample_rate, 
                         double *us_per_tick, double *samples_per_tick) {
    double seconds_per_beat = 60.0 / bpm;
    double seconds_per_tick = seconds_per_beat / ppq;
    
    *us_per_tick = seconds_per_tick * 1000000.0;
    *samples_per_tick = seconds_per_tick * sample_rate;
}

void analyze_timing(TimingAnalysis *analysis) {
    // Calculate callback accuracy
    if (analysis->expected_callbacks > 0) {
        analysis->callback_accuracy_percent = 
            ((double)analysis->actual_callbacks / analysis->expected_callbacks) * 100.0;
    } else {
        analysis->callback_accuracy_percent = 0;
    }
    
    // Calculate timing precision (how close to expected interval)
    analysis->timing_precision_us = 
        fabs(analysis->average_interval_us - analysis->expected_interval_us);
    
    // Calculate jitter coefficient (coefficient of variation)
    if (analysis->average_jitter_us > 0) {
        analysis->jitter_coefficient = 
            analysis->std_dev_jitter_us / analysis->average_jitter_us;
    } else {
        analysis->jitter_coefficient = 0;
    }
    
    // Calculate PPQ timing for current BPM
    calculate_ppq_timing(analysis->bpm, analysis->ppq_resolution, 
                        analysis->sample_rate,
                        &analysis->us_per_tick, 
                        &analysis->samples_per_tick);
    
    // Determine if PPQ is achievable
    // PPQ is achievable if we have at least 2 samples per tick
    analysis->ppq_achievable = (analysis->samples_per_tick >= 2.0);
}

TimingGrade grade_timing_quality(double average_jitter_us, double max_jitter_us) {
    if (max_jitter_us < 10.0) {
        return TIMING_GRADE_EXCELLENT;
    } else if (max_jitter_us < 50.0) {
        return TIMING_GRADE_GOOD;
    } else if (max_jitter_us < 100.0) {
        return TIMING_GRADE_ACCEPTABLE;
    } else if (max_jitter_us < 500.0) {
        return TIMING_GRADE_POOR;
    } else {
        return TIMING_GRADE_UNACCEPTABLE;
    }
}

const char* timing_grade_string(TimingGrade grade) {
    switch (grade) {
        case TIMING_GRADE_EXCELLENT:
            return "EXCELLENT (<10μs)";
        case TIMING_GRADE_GOOD:
            return "GOOD (<50μs)";
        case TIMING_GRADE_ACCEPTABLE:
            return "ACCEPTABLE (<100μs)";
        case TIMING_GRADE_POOR:
            return "POOR (<500μs)";
        case TIMING_GRADE_UNACCEPTABLE:
            return "UNACCEPTABLE (>=500μs)";
        default:
            return "UNKNOWN";
    }
}

void format_analysis_report(TimingAnalysis *analysis, char *buffer, size_t buffer_size) {
    TimingGrade grade = grade_timing_quality(analysis->average_jitter_us, 
                                            analysis->max_jitter_us);
    
    snprintf(buffer, buffer_size,
        "\n========================================\n"
        "         TIMING ANALYSIS REPORT         \n"
        "========================================\n"
        "Configuration:\n"
        "  Sample Rate:        %.0f Hz\n"
        "  Buffer Size:        %u samples\n"
        "  BPM:               %.1f\n"
        "  Time Signature:     %d/%d\n"
        "  Expected Interval:  %.2f μs\n"
        "\n"
        "Callback Performance:\n"
        "  Expected Callbacks: %llu\n"
        "  Actual Callbacks:   %llu\n"
        "  Missed Callbacks:   %llu\n"
        "  Accuracy:          %.2f%%\n"
        "\n"
        "Timing Statistics:\n"
        "  Average Interval:   %.2f μs\n"
        "  Min Interval:       %.2f μs\n"
        "  Max Interval:       %.2f μs\n"
        "  Timing Precision:   %.2f μs\n"
        "\n"
        "Jitter Analysis:\n"
        "  Average Jitter:     %.2f μs\n"
        "  Max Jitter:         %.2f μs\n"
        "  Std Dev:           %.2f μs\n"
        "  Coefficient:        %.4f\n"
        "  Quality Grade:      %s\n"
        "\n"
        "PPQ Analysis (960 PPQ @ %.1f BPM):\n"
        "  Microseconds/Tick:  %.2f μs\n"
        "  Samples/Tick:       %.2f\n"
        "  Achievable:         %s\n"
        "========================================\n",
        analysis->sample_rate,
        analysis->buffer_size,
        analysis->bpm,
        analysis->beats_per_bar,
        analysis->beat_value,
        analysis->expected_interval_us,
        analysis->expected_callbacks,
        analysis->actual_callbacks,
        analysis->missed_callbacks,
        analysis->callback_accuracy_percent,
        analysis->average_interval_us,
        analysis->min_interval_us,
        analysis->max_interval_us,
        analysis->timing_precision_us,
        analysis->average_jitter_us,
        analysis->max_jitter_us,
        analysis->std_dev_jitter_us,
        analysis->jitter_coefficient,
        timing_grade_string(grade),
        analysis->bpm,
        analysis->us_per_tick,
        analysis->samples_per_tick,
        analysis->ppq_achievable ? "YES" : "NO"
    );
}

void compare_analyses(TimingAnalysis *a, TimingAnalysis *b, char *buffer, size_t buffer_size) {
    double jitter_improvement = ((a->average_jitter_us - b->average_jitter_us) / 
                                a->average_jitter_us) * 100.0;
    double precision_improvement = ((a->timing_precision_us - b->timing_precision_us) / 
                                   a->timing_precision_us) * 100.0;
    
    snprintf(buffer, buffer_size,
        "\n========================================\n"
        "         COMPARISON REPORT              \n"
        "========================================\n"
        "Configuration A vs B:\n"
        "  Sample Rate:     %.0f Hz vs %.0f Hz\n"
        "  Buffer Size:     %u vs %u samples\n"
        "  BPM:            %.1f vs %.1f\n"
        "\n"
        "Performance Comparison:\n"
        "  Callbacks:       %llu vs %llu\n"
        "  Missed:          %llu vs %llu\n"
        "  Avg Jitter:      %.2f vs %.2f μs (%.1f%% %s)\n"
        "  Max Jitter:      %.2f vs %.2f μs\n"
        "  Precision:       %.2f vs %.2f μs (%.1f%% %s)\n"
        "\n"
        "Quality Grades:\n"
        "  A: %s\n"
        "  B: %s\n"
        "========================================\n",
        a->sample_rate, b->sample_rate,
        a->buffer_size, b->buffer_size,
        a->bpm, b->bpm,
        a->actual_callbacks, b->actual_callbacks,
        a->missed_callbacks, b->missed_callbacks,
        a->average_jitter_us, b->average_jitter_us,
        fabs(jitter_improvement), jitter_improvement > 0 ? "better" : "worse",
        a->max_jitter_us, b->max_jitter_us,
        a->timing_precision_us, b->timing_precision_us,
        fabs(precision_improvement), precision_improvement > 0 ? "better" : "worse",
        timing_grade_string(grade_timing_quality(a->average_jitter_us, a->max_jitter_us)),
        timing_grade_string(grade_timing_quality(b->average_jitter_us, b->max_jitter_us))
    );
}