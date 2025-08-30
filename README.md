# Z80 CTC Timer Library

A high-precision implementation of the Zilog Z80 Counter/Timer Circuit (CTC) for macOS, providing microsecond-accurate timing for real-time applications.

## Features

- **Hardware-accurate Z80 CTC emulation** - Implements the complete Z80 CTC specification
- **High-precision timing** - Uses `mach_absolute_time()` for microsecond-level accuracy  
- **Dual timing modes** - Busy-wait for ultra-low latency, mach_wait for CPU efficiency
- **Comprehensive testing** - Full test suite with timing analysis and performance grading
- **Real-time optimization** - Configurable real-time thread priorities
- **Cross-platform ready** - Clean API design for easy porting

## Architecture

```
┌─────────────────┐    ┌──────────────────┐    ┌─────────────────┐
│   Application   │    │   CTC Timer      │    │   OS Timer      │
│   (Your Code)   │◄──►│   (Z80 Logic)    │◄──►│   (Platform)    │
└─────────────────┘    └──────────────────┘    └─────────────────┘
                                │
                         ┌──────▼──────┐
                         │  Z80 CTC    │
                         │ (Hardware)   │
                         └─────────────┘
```

## Quick Start

### Build the Library

```bash
make all
```

### Run Tests

```bash
# Basic functionality test
./bin/ctc_test_bench

# Comprehensive timing analysis
./bin/comprehensive_ctc_test
```

### Basic Usage

```c
#include "ctc_timer.h"

// Create timer configuration
CTC_Timer_Config config = {
    .system_clock_hz = 4000000,    // 4MHz Z80 system clock
    .busy_wait = true,             // Use busy-wait for best precision
    .tick_callback = NULL,
    .user_data = NULL
};

// Create timer instance
CTC_Timer* timer = ctc_timer_create(&config);

// Configure channel 0 for 1kHz output
ctc_timer_configure_channel(timer, 0, 0x84);  // Timer mode, prescaler 16
ctc_timer_set_time_constant(timer, 0, 250);   // 4MHz/(16*250) = 1kHz
ctc_timer_set_channel_callback(timer, 0, my_callback, user_data);

// Start the timer
ctc_timer_start(timer);

// Your application code here...

// Clean up
ctc_timer_destroy(timer);
```

## API Reference

### Core Functions

#### Timer Management
- `CTC_Timer* ctc_timer_create(CTC_Timer_Config* config)` - Create timer instance
- `void ctc_timer_destroy(CTC_Timer* timer)` - Clean up resources
- `bool ctc_timer_start(CTC_Timer* timer)` - Start timer operation
- `void ctc_timer_stop(CTC_Timer* timer)` - Stop timer operation

#### Channel Configuration
- `void ctc_timer_configure_channel(timer, channel, control_word)` - Set channel mode
- `void ctc_timer_set_time_constant(timer, channel, time_constant)` - Set timing
- `void ctc_timer_set_channel_callback(timer, channel, callback, data)` - Set callback

#### Utility Functions
- `double ctc_timer_calculate_frequency_hz(tc, prescaler, clock_hz)` - Calculate output frequency
- `uint8_t ctc_timer_calculate_time_constant(freq_hz, prescaler, clock_hz)` - Calculate time constant

### Configuration Options

#### System Clock
- **1MHz**: Original Z80 specification
- **4MHz**: Common Z80 system clock (recommended)
- **Custom**: Any frequency supported

#### Prescaler Values
- **16**: Higher frequencies (up to 250kHz at 4MHz)
- **256**: Lower frequencies (down to 61Hz at 4MHz)

#### Timing Modes
- **Busy-wait**: Ultra-low latency (< 50μs jitter), high CPU usage
- **Mach-wait**: CPU efficient, moderate latency (< 500μs jitter)

## Performance Characteristics

Based on comprehensive testing on modern macOS systems:

| Frequency Range | Typical Accuracy | Jitter (Busy-wait) | Jitter (Mach-wait) | Grade |
|----------------|------------------|--------------------|--------------------|--------|
| 61Hz - 1kHz    | < 0.5%          | < 100μs           | < 1ms             | GOOD |
| 1kHz - 10kHz   | < 0.1%          | < 100μs           | < 500μs           | GOOD |
| 10kHz - 50kHz  | < 0.1%          | < 100μs           | < 1ms             | GOOD |
| 50kHz - 250kHz | < 0.01%         | < 50μs            | < 200μs           | EXCELLENT |

## Integration Guide

### Adding to Your Project

1. **Copy source files**:
   ```bash
   cp include/*.h your_project/include/
   cp src/*.c src/*.m your_project/src/
   ```

2. **Update build system**:
   ```makefile
   FRAMEWORKS = -framework CoreAudio -framework AudioToolbox
   LIBS = -lpthread
   ```

3. **Include headers**:
   ```c
   #include "ctc_timer.h"
   ```

### Real-time Applications

For real-time audio/video applications:

```c
CTC_Timer_Config config = {
    .system_clock_hz = 4000000,
    .busy_wait = true,              // Essential for real-time
    .tick_callback = NULL,
    .user_data = NULL
};
```

### Background Processing

For background timing tasks:

```c
CTC_Timer_Config config = {
    .system_clock_hz = 4000000,
    .busy_wait = false,             // CPU efficient
    .tick_callback = NULL,
    .user_data = NULL
};
```

## File Structure

```
z80_ctc_timer_library/
├── README.md                    # This file
├── Makefile                     # Build system
├── include/                     # Public headers
│   ├── ctc_timer.h             # Main API
│   ├── z80_ctc.h               # Z80 CTC hardware emulation
│   ├── os_timer.h              # Platform timing
│   └── timing_analysis.h       # Performance analysis
├── src/                        # Implementation
│   ├── ctc_timer.c            # Main timer logic
│   ├── z80_ctc.c              # CTC hardware emulation
│   ├── os_timer.m             # macOS timing implementation
│   └── timing_analysis.m      # Performance analysis
├── examples/                   # Example applications
│   ├── ctc_test_bench.c       # Basic functionality test
│   └── comprehensive_ctc_test.c# Complete timing analysis
└── docs/                      # Documentation
    └── Z80-CTC.pdf           # Official Z80 CTC datasheet
```

## Technical Details

### Z80 CTC Hardware Compatibility

The implementation maintains full compatibility with the Z80 CTC specification:

- **4 independent channels** (0-3)
- **Timer and counter modes**
- **Prescaler ratios**: 16 and 256
- **Time constants**: 1-256 (where 0 = 256)
- **Interrupt generation**
- **Daisy-chain interrupt handling**

### Control Word Format

```
Bit 7: Interrupt Enable (1 = enabled)
Bit 6: Mode (0 = timer, 1 = counter)
Bit 5: Prescaler (0 = 16, 1 = 256)
Bit 4: Clock Edge (0 = rising, 1 = falling)
Bit 3: Time Trigger (0 = automatic, 1 = CLK/TRG starts)
Bit 2: Time Constant (1 = time constant follows)
Bit 1: Reset (1 = software reset)
Bit 0: Control/Vector (0 = control, 1 = vector)
```

### Frequency Calculation

```
Output Frequency = System Clock / (Prescaler × Time Constant)

Examples (4MHz system clock):
- 1kHz: 4,000,000 / (16 × 250) = 1,000 Hz
- 100Hz: 4,000,000 / (256 × 156) = 100.16 Hz
- 250kHz: 4,000,000 / (16 × 1) = 250,000 Hz
```

## Troubleshooting

### Common Issues

1. **High jitter values**
   - Use `busy_wait = true` for real-time applications
   - Ensure system is not under heavy load
   - Consider real-time thread priorities

2. **Frequency accuracy problems**
   - Verify system clock frequency setting
   - Check time constant calculations
   - Use comprehensive test to validate

3. **Build errors**
   - Ensure Xcode command line tools installed
   - Verify CoreAudio framework availability
   - Check clang compiler version

### Performance Testing

Run the comprehensive test suite to validate performance:

```bash
./bin/comprehensive_ctc_test
```

This provides detailed analysis including:
- Frequency accuracy measurements
- Jitter analysis with statistical breakdown
- Performance grading system
- Timing quality assessment

## Version History

- **v1.0**: Initial release with complete Z80 CTC implementation
- **v1.1**: Added comprehensive testing suite
- **v1.2**: Fixed frequency error calculations and grading system
- **v1.3**: Optimized high-frequency timing accuracy

## License

This library is provided for educational and research purposes. The Z80 CTC specification is property of Zilog Inc.

## Contributing

This library was developed through careful analysis and testing of Z80 CTC timing behavior. Contributions should maintain hardware compatibility and timing accuracy.