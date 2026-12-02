#ifndef MACLINX_ORIGINAL_DSP_H
#define MACLINX_ORIGINAL_DSP_H

#include <stdint.h>

typedef enum MXOriginalKind {
    MXOriginalSine, MXOriginalGain, MXOriginalPan, MXOriginalDelay,
    MXOriginalEQ, MXOriginalCompressor, MXOriginalCount
} MXOriginalKind;

#ifdef __cplusplus
#include <array>

namespace mxoriginal {

constexpr uint32_t MaximumFrames = 4096;
constexpr uint32_t MaximumDelay = 4096;
constexpr uint32_t MaximumEvents = 128;

enum class Status { Ok, Argument, Uninitialized, Initialized, TooManyFrames, QueueFull };
enum class Unit { Generic, Hertz, Gain, Pan, Frames, Ratio };
struct ParameterSpec {
    const char* name;
    float minimum, maximum, initial;
    Unit unit;
};

uint32_t parameterCount(MXOriginalKind kind);
bool parameterSpec(MXOriginalKind kind, uint32_t index, double rate, ParameterSpec& spec);
bool validSampleRate(double rate);

// One externally serialized original DSP instance. Initialization/control may
// run off the audio thread. Processing uses fixed storage, no locks/allocations.
class Engine {
public:
    explicit Engine(MXOriginalKind kind = MXOriginalSine);
    Status initialize(double rate, uint32_t maximumFrames);
    void uninitialize();
    Status reset();
    Status setParameter(uint32_t index, float value);
    Status scheduleParameter(uint32_t index, float value, uint32_t offset);
    Status validateScheduledParameter(uint32_t index, float value, uint32_t offset) const;
    Status midi(uint32_t status, uint32_t data1, uint32_t data2, uint32_t offset);
    Status process(const float* input, float* output, uint32_t frames);

    MXOriginalKind kind() const { return m_kind; }
    bool initialized() const { return m_initialized; }
    double sampleRate() const { return m_rate; }
    uint32_t maximumFrames() const { return m_maximumFrames; }
    uint32_t availableEvents() const { return MaximumEvents - m_eventCount; }
    float parameter(uint32_t index) const { return index < m_parameters.size() ? m_parameters[index] : 0; }

private:
    struct Event {
        uint32_t offset, index, status, data1, data2;
        float value;
        bool midi;
    };
    Status validateParameter(uint32_t index, float value) const;
    void insert(Event event);
    void apply(const Event& event);
    void clearHistory();
    void updatePan();

    MXOriginalKind m_kind;
    bool m_initialized = false;
    double m_rate = 48000;
    uint32_t m_maximumFrames = 1024;
    std::array<float, 3> m_parameters{};
    std::array<Event, MaximumEvents> m_events{};
    uint32_t m_eventCount = 0;
    std::array<float, MaximumDelay * 2> m_delay{};
    uint32_t m_delayPosition = 0;
    double m_low[2]{};
    double m_phase = 0, m_velocity = 0;
    double m_panLeft = 1, m_panRight = 1;
    uint32_t m_note = 0, m_channel = 0;
    bool m_gate = false;
};

} // namespace mxoriginal
#endif
#endif
