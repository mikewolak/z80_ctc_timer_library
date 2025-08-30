#import <Foundation/Foundation.h>
#import <mach/mach.h>
#import <mach/mach_time.h>
#import <mach/thread_policy.h>
#import <pthread.h>
#import <math.h>
#include "os_timer.h"

struct OSTimer {
    OSTimerConfig config;
    
    // Timing tracking
    uint64_t start_time_us;
    uint64_t last_tick_time_us;
    uint64_t tick_count;
    
    // Statistics
    uint64_t missed_ticks;
    double *interval_history;
    double *jitter_history;
    size_t history_size;
    size_t history_capacity;
    
    // Expected timing
    double expected_interval_us;
    
    // Thread control
    pthread_t timer_thread;
    volatile bool should_stop;
    bool is_running;
    
    // Thread safety
    pthread_mutex_t stats_mutex;
    
    // CPU usage tracking
    uint64_t busy_wait_cycles;
    double cpu_start_time;
    double cpu_end_time;
};

static mach_timebase_info_data_t timebase_info;

static inline uint64_t get_host_time_us(void) {
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    uint64_t time = mach_absolute_time();
    uint64_t nanos = time * timebase_info.numer / timebase_info.denom;
    return nanos / 1000;
}

static inline uint64_t us_to_mach_time(uint64_t microseconds) {
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    uint64_t nanos = microseconds * 1000;
    return nanos * timebase_info.denom / timebase_info.numer;
}

int configure_realtime_thread(double period_us) {
    thread_time_constraint_policy_data_t policy;
    kern_return_t kr;
    
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    uint64_t period_mach = us_to_mach_time(period_us);
    
    policy.period = (uint32_t)period_mach;
    policy.computation = (uint32_t)(period_mach * 0.75);
    policy.constraint = (uint32_t)(period_mach * 0.85);
    policy.preemptible = FALSE;
    
    kr = thread_policy_set(pthread_mach_thread_np(pthread_self()),
                          THREAD_TIME_CONSTRAINT_POLICY,
                          (thread_policy_t)&policy,
                          THREAD_TIME_CONSTRAINT_POLICY_COUNT);
    
    return (kr == KERN_SUCCESS) ? 0 : -1;
}

static void* timer_thread_busy_wait(void *arg) {
    OSTimer *timer = (OSTimer *)arg;
    
    // Configure real-time thread
    configure_realtime_thread(timer->expected_interval_us);
    
    uint64_t interval_ns = (uint64_t)(timer->expected_interval_us * 1000.0);
    uint64_t next_tick_ns = get_host_time_us() * 1000 + interval_ns;
    timer->last_tick_time_us = get_host_time_us();
    timer->cpu_start_time = (double)timer->last_tick_time_us / 1000000.0;
    
    while (!timer->should_stop) {
        // Busy wait until next tick
        uint64_t spin_count = 0;
        while (get_host_time_us() * 1000 < next_tick_ns) {
            spin_count++;
            #ifdef __x86_64__
            __asm__ volatile("pause" ::: "memory");
            #elif defined(__arm64__)
            __asm__ volatile("yield" ::: "memory");
            #endif
        }
        timer->busy_wait_cycles += spin_count;
        
        uint64_t current_time_us = get_host_time_us();
        
        OSTimerCallbackInfo info = {0};
        info.timestamp_us = current_time_us;
        info.tick_number = timer->tick_count;
        
        if (timer->tick_count > 0) {
            info.actual_interval_us = current_time_us - timer->last_tick_time_us;
            info.jitter_us = info.actual_interval_us - timer->expected_interval_us;
            
            // Store statistics
            pthread_mutex_lock(&timer->stats_mutex);
            if (timer->history_size < timer->history_capacity) {
                timer->interval_history[timer->history_size] = info.actual_interval_us;
                timer->jitter_history[timer->history_size] = fabs(info.jitter_us);
                timer->history_size++;
            }
            
            // Check for missed ticks
            if (info.actual_interval_us > timer->expected_interval_us * 1.5) {
                timer->missed_ticks++;
            }
            pthread_mutex_unlock(&timer->stats_mutex);
        }
        
        timer->last_tick_time_us = current_time_us;
        timer->tick_count++;
        
        // Call user callback
        if (timer->config.callback) {
            timer->config.callback(&info, timer->config.user_data);
        }
        
        // Calculate next tick time
        next_tick_ns += interval_ns;
        
        // DISABLED: If we've fallen behind, reset to avoid trying to catch up
        // This was causing 1/4 timing issues by constantly resetting the schedule
        // if (next_tick_ns < current_time_us * 1000) {
        //     next_tick_ns = current_time_us * 1000 + interval_ns;
        // }
    }
    
    timer->cpu_end_time = (double)get_host_time_us() / 1000000.0;
    
    return NULL;
}

static void* timer_thread_mach_wait(void *arg) {
    OSTimer *timer = (OSTimer *)arg;
    
    // Configure real-time thread
    configure_realtime_thread(timer->expected_interval_us);
    
    uint64_t interval_ns = (uint64_t)(timer->expected_interval_us * 1000.0);
    uint64_t next_wake_time = mach_absolute_time() + us_to_mach_time((interval_ns + 999) / 1000);
    timer->last_tick_time_us = get_host_time_us();
    timer->cpu_start_time = (double)timer->last_tick_time_us / 1000000.0;
    
    while (!timer->should_stop) {
        // Sleep until next tick
        mach_wait_until(next_wake_time);
        
        uint64_t current_time_us = get_host_time_us();
        
        OSTimerCallbackInfo info = {0};
        info.timestamp_us = current_time_us;
        info.tick_number = timer->tick_count;
        
        if (timer->tick_count > 0) {
            info.actual_interval_us = current_time_us - timer->last_tick_time_us;
            info.jitter_us = info.actual_interval_us - timer->expected_interval_us;
            
            // Store statistics
            pthread_mutex_lock(&timer->stats_mutex);
            if (timer->history_size < timer->history_capacity) {
                timer->interval_history[timer->history_size] = info.actual_interval_us;
                timer->jitter_history[timer->history_size] = fabs(info.jitter_us);
                timer->history_size++;
            }
            
            // Check for missed ticks
            if (info.actual_interval_us > timer->expected_interval_us * 1.5) {
                timer->missed_ticks++;
            }
            pthread_mutex_unlock(&timer->stats_mutex);
        }
        
        timer->last_tick_time_us = current_time_us;
        timer->tick_count++;
        
        // Call user callback
        if (timer->config.callback) {
            timer->config.callback(&info, timer->config.user_data);
        }
        
        // Calculate next wake time
        next_wake_time += us_to_mach_time((interval_ns + 999) / 1000);
        
        // If we've fallen behind, reset to avoid trying to catch up
        uint64_t now = mach_absolute_time();
        if (next_wake_time < now) {
            next_wake_time = now + us_to_mach_time((interval_ns + 999) / 1000);
        }
    }
    
    timer->cpu_end_time = (double)get_host_time_us() / 1000000.0;
    
    return NULL;
}

OSTimer* os_timer_create(OSTimerConfig *config) {
    OSTimer *timer = calloc(1, sizeof(OSTimer));
    if (!timer) return NULL;
    
    timer->config = *config;
    timer->expected_interval_us = 1.0 / config->frequency_mhz; // MHz to microseconds (4MHz = 0.25μs interval)
    
    // Allocate history buffers (for 10 seconds of data)
    timer->history_capacity = (size_t)(10.0 * config->frequency_mhz * 1000000.0);
    // Cap at reasonable size
    if (timer->history_capacity > 100000) {
        timer->history_capacity = 100000;
    }
    
    timer->interval_history = calloc(timer->history_capacity, sizeof(double));
    timer->jitter_history = calloc(timer->history_capacity, sizeof(double));
    
    pthread_mutex_init(&timer->stats_mutex, NULL);
    
    // Initialize timebase
    if (timebase_info.denom == 0) {
        mach_timebase_info(&timebase_info);
    }
    
    return timer;
}

int os_timer_start(OSTimer *timer) {
    if (!timer || timer->is_running) return -1;
    
    timer->start_time_us = get_host_time_us();
    timer->last_tick_time_us = timer->start_time_us;
    timer->tick_count = 0;
    timer->missed_ticks = 0;
    timer->history_size = 0;
    timer->should_stop = false;
    timer->busy_wait_cycles = 0;
    
    // Create timer thread
    int ret;
    if (timer->config.use_busy_wait) {
        ret = pthread_create(&timer->timer_thread, NULL, timer_thread_busy_wait, timer);
    } else {
        ret = pthread_create(&timer->timer_thread, NULL, timer_thread_mach_wait, timer);
    }
    
    if (ret != 0) {
        return -1;
    }
    
    timer->is_running = true;
    return 0;
}

int os_timer_stop(OSTimer *timer) {
    if (!timer || !timer->is_running) return -1;
    
    timer->should_stop = true;
    
    // Wait for timer thread to finish
    pthread_join(timer->timer_thread, NULL);
    timer->is_running = false;
    
    return 0;
}

bool os_timer_is_running(OSTimer *timer) {
    return timer ? timer->is_running : false;
}

// Legacy function: Start timer and run for specified duration (blocking)
int os_timer_run(OSTimer *timer, double duration_seconds) {
    if (os_timer_start(timer) != 0) {
        return -1;
    }
    
    // Wait for specified duration
    usleep((useconds_t)(duration_seconds * 1000000));
    
    // Stop the timer
    return os_timer_stop(timer);
}

void os_timer_get_stats(OSTimer *timer, OSTimerStats *stats) {
    if (!timer || !stats) return;
    
    pthread_mutex_lock(&timer->stats_mutex);
    
    stats->total_ticks = timer->tick_count;
    stats->missed_ticks = timer->missed_ticks;
    
    if (timer->history_size > 0) {
        double sum_interval = 0;
        double sum_jitter = 0;
        stats->min_interval_us = timer->interval_history[0];
        stats->max_interval_us = timer->interval_history[0];
        stats->max_jitter_us = timer->jitter_history[0];
        
        for (size_t i = 0; i < timer->history_size; i++) {
            sum_interval += timer->interval_history[i];
            sum_jitter += timer->jitter_history[i];
            
            if (timer->interval_history[i] < stats->min_interval_us) {
                stats->min_interval_us = timer->interval_history[i];
            }
            if (timer->interval_history[i] > stats->max_interval_us) {
                stats->max_interval_us = timer->interval_history[i];
            }
            if (timer->jitter_history[i] > stats->max_jitter_us) {
                stats->max_jitter_us = timer->jitter_history[i];
            }
        }
        
        stats->average_interval_us = sum_interval / timer->history_size;
        stats->average_jitter_us = sum_jitter / timer->history_size;
        
        // Calculate standard deviation of jitter
        double sum_sq_diff = 0;
        for (size_t i = 0; i < timer->history_size; i++) {
            double diff = timer->jitter_history[i] - stats->average_jitter_us;
            sum_sq_diff += diff * diff;
        }
        stats->std_dev_jitter_us = sqrt(sum_sq_diff / timer->history_size);
    } else {
        stats->average_interval_us = 0;
        stats->min_interval_us = 0;
        stats->max_interval_us = 0;
        stats->average_jitter_us = 0;
        stats->max_jitter_us = 0;
        stats->std_dev_jitter_us = 0;
    }
    
    // Calculate CPU usage for busy-wait mode
    if (timer->config.use_busy_wait && timer->cpu_end_time > timer->cpu_start_time) {
        // Busy wait uses 100% of one core
        stats->cpu_usage_percent = 100.0;
    } else {
        // mach_wait_until uses very little CPU
        stats->cpu_usage_percent = (timer->tick_count * 0.001) / 
                                  ((timer->cpu_end_time - timer->cpu_start_time) * 10.0);
    }
    
    pthread_mutex_unlock(&timer->stats_mutex);
}

void os_timer_destroy(OSTimer *timer) {
    if (!timer) return;
    
    if (timer->is_running) {
        os_timer_stop(timer);
        pthread_join(timer->timer_thread, NULL);
    }
    
    pthread_mutex_destroy(&timer->stats_mutex);
    
    free(timer->interval_history);
    free(timer->jitter_history);
    free(timer);
}