#include "OriginalDSP.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace mxoriginal {
namespace {
constexpr double Pi = 3.14159265358979323846264338327950288;

float finiteSample(double value)
{
    const double limit = std::numeric_limits<float>::max();
    return static_cast<float>(std::max(-limit, std::min(limit, value)));
}

double noteFrequency(uint32_t note)
{
    return 440.0 * std::exp2((static_cast<double>(note) - 69.0) / 12.0);
}
}

bool validSampleRate(double rate)
{
    return std::isfinite(rate) && rate >= 8000 && rate <= 192000;
}

uint32_t parameterCount(MXOriginalKind kind)
{
    switch (kind) {
        case MXOriginalSine: return 2;
        case MXOriginalGain: case MXOriginalPan: return 1;
        case MXOriginalDelay: case MXOriginalEQ: case MXOriginalCompressor: return 3;
        default: return 0;
    }
}

bool parameterSpec(MXOriginalKind kind, uint32_t index, double rate, ParameterSpec& spec)
{
    if (index >= parameterCount(kind) || !validSampleRate(rate)) return false;
    switch (kind) {
        case MXOriginalSine:
            spec = index == 0 ? ParameterSpec{"Frequency", 1, static_cast<float>(std::min(20000.0, rate / 2)), 440, Unit::Hertz}
                              : ParameterSpec{"Amplitude", 0, 1, 0.25f, Unit::Gain};
            break;
        case MXOriginalGain: spec = {"Gain", 0, 4, 1, Unit::Gain}; break;
        case MXOriginalPan: spec = {"Stereo pan", -1, 1, 0, Unit::Pan}; break;
        case MXOriginalDelay:
            spec = index == 0 ? ParameterSpec{"Delay frames", 1, MaximumDelay, 240, Unit::Frames}
                 : index == 1 ? ParameterSpec{"Wet mix", 0, 1, 0.25f, Unit::Generic}
                              : ParameterSpec{"Feedback", 0, 0.95f, 0.25f, Unit::Gain};
            break;
        case MXOriginalEQ:
            spec = index == 0 ? ParameterSpec{"Low-pass coefficient", 0, 1, 0.25f, Unit::Generic}
                 : index == 1 ? ParameterSpec{"Low band gain", 0, 2, 1, Unit::Gain}
                              : ParameterSpec{"High band gain", 0, 2, 1, Unit::Gain};
            break;
        case MXOriginalCompressor:
            spec = index == 0 ? ParameterSpec{"Threshold", 0.05f, 1, 0.5f, Unit::Generic}
                 : index == 1 ? ParameterSpec{"Ratio", 1, 20, 4, Unit::Ratio}
                              : ParameterSpec{"Makeup gain", 0, 4, 1, Unit::Gain};
            break;
        default: return false;
    }
    return true;
}

Engine::Engine(MXOriginalKind kind) : m_kind(kind)
{
    for (uint32_t index = 0; index < parameterCount(kind); ++index) {
        ParameterSpec spec{};
        parameterSpec(kind, index, m_rate, spec);
        m_parameters[index] = spec.initial;
    }
    updatePan();
}

Status Engine::initialize(double rate, uint32_t maximumFrames)
{
    if (!parameterCount(m_kind) || !validSampleRate(rate) || !maximumFrames || maximumFrames > MaximumFrames)
        return Status::Argument;
    if (m_initialized)
        return rate == m_rate && maximumFrames == m_maximumFrames ? Status::Ok : Status::Initialized;
    if (m_kind == MXOriginalSine && m_parameters[0] > rate / 2) return Status::Argument;
    m_rate = rate;
    m_maximumFrames = maximumFrames;
    clearHistory();
    m_initialized = true;
    return Status::Ok;
}

void Engine::clearHistory()
{
    m_eventCount = 0;
    m_delay.fill(0);
    m_delayPosition = 0;
    m_low[0] = m_low[1] = 0;
    m_phase = m_velocity = 0;
    m_gate = false;
}

void Engine::uninitialize()
{
    clearHistory();
    m_initialized = false;
}

Status Engine::reset()
{
    if (!m_initialized) return Status::Uninitialized;
    clearHistory();
    return Status::Ok;
}

Status Engine::validateParameter(uint32_t index, float value) const
{
    ParameterSpec spec{};
    // Inactive instances can be prepared for a new rate; initialize validates
    // the resulting oscillator frequency against that selected rate.
    if (!parameterSpec(m_kind, index, m_initialized ? m_rate : 192000, spec) || !std::isfinite(value)
        || value < spec.minimum || value > spec.maximum) return Status::Argument;
    if (m_kind == MXOriginalDelay && index == 0 && std::floor(value) != value) return Status::Argument;
    return Status::Ok;
}

void Engine::updatePan()
{
    if (m_kind != MXOriginalPan) return;
    const double angle = (double(m_parameters[0]) + 1) * Pi / 4;
    m_panLeft = std::cos(angle);
    m_panRight = std::sin(angle);
}

Status Engine::setParameter(uint32_t index, float value)
{
    const Status status = validateParameter(index, value);
    if (status != Status::Ok) return status;
    m_parameters[index] = value;
    updatePan();
    return Status::Ok;
}

Status Engine::validateScheduledParameter(uint32_t index, float value, uint32_t offset) const
{
    if (!m_initialized) return Status::Uninitialized;
    if (offset >= m_maximumFrames) return Status::Argument;
    return validateParameter(index, value);
}

void Engine::insert(Event event)
{
    uint32_t position = m_eventCount++;
    while (position && m_events[position - 1].offset > event.offset) {
        m_events[position] = m_events[position - 1];
        --position;
    }
    m_events[position] = event;
}

Status Engine::scheduleParameter(uint32_t index, float value, uint32_t offset)
{
    const Status status = validateScheduledParameter(index, value, offset);
    if (status != Status::Ok) return status;
    if (!availableEvents()) return Status::QueueFull;
    insert({offset, index, 0, 0, 0, value, false});
    return Status::Ok;
}

Status Engine::midi(uint32_t status, uint32_t data1, uint32_t data2, uint32_t offset)
{
    if (!m_initialized) return Status::Uninitialized;
    if (m_kind != MXOriginalSine || status > 255 || data1 > 127 || data2 > 127
        || offset >= m_maximumFrames || ((status & 0xf0) != 0x90 && (status & 0xf0) != 0x80))
        return Status::Argument;
    if ((status & 0xf0) == 0x90 && data2 && noteFrequency(data1) > m_rate / 2)
        return Status::Argument;
    if (!availableEvents()) return Status::QueueFull;
    insert({offset, 0, status, data1, data2, 0, true});
    return Status::Ok;
}

void Engine::apply(const Event& event)
{
    if (!event.midi) {
        m_parameters[event.index] = event.value;
        updatePan();
    } else if ((event.status & 0xf0) == 0x90 && event.data2) {
        m_note = event.data1;
        m_channel = event.status & 0xf;
        m_parameters[0] = static_cast<float>(noteFrequency(m_note));
        m_velocity = double(event.data2) / 127;
        m_phase = 0;
        m_gate = true;
    } else if (m_note == event.data1 && m_channel == (event.status & 0xf)) {
        m_gate = false;
    }
}

Status Engine::process(const float* input, float* output, uint32_t frames)
{
    if (!m_initialized) return Status::Uninitialized;
    if (frames > m_maximumFrames) return Status::TooManyFrames;
    if (!frames) return Status::Ok;
    if (!output || (m_kind != MXOriginalSine && !input)
        || (m_eventCount && m_events[m_eventCount - 1].offset >= frames)) return Status::Argument;
    const size_t samples = size_t(frames) * 2;
    const size_t bytes = samples * sizeof(float);
    if (m_kind != MXOriginalSine) {
        const uintptr_t source = reinterpret_cast<uintptr_t>(input);
        const uintptr_t destination = reinterpret_cast<uintptr_t>(output);
        if (source > UINTPTR_MAX - bytes || destination > UINTPTR_MAX - bytes
            || (source != destination && source < destination + bytes && destination < source + bytes))
            return Status::Argument;
        for (size_t i = 0; i < samples; ++i)
            if (!std::isfinite(input[i])) return Status::Argument;
    }

    uint32_t event = 0;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        while (event < m_eventCount && m_events[event].offset == frame) apply(m_events[event++]);
        const size_t position = size_t(frame) * 2;
        const double left = input && m_kind != MXOriginalSine ? input[position] : 0;
        const double right = input && m_kind != MXOriginalSine ? input[position + 1] : 0;
        double rendered[2] = {0, 0};
        switch (m_kind) {
            case MXOriginalSine:
                if (m_gate) {
                    rendered[0] = rendered[1] = std::sin(2 * Pi * m_phase) * m_parameters[1] * m_velocity;
                    m_phase += double(m_parameters[0]) / m_rate;
                    m_phase -= std::floor(m_phase);
                }
                break;
            case MXOriginalGain:
                rendered[0] = left * m_parameters[0]; rendered[1] = right * m_parameters[0];
                break;
            case MXOriginalPan:
                rendered[0] = left * m_panLeft; rendered[1] = right * m_panRight;
                break;
            case MXOriginalDelay: {
                const uint32_t delay = static_cast<uint32_t>(m_parameters[0]);
                const uint32_t read = (m_delayPosition + MaximumDelay - delay) % MaximumDelay;
                const double delayed[2] = {m_delay[read * 2], m_delay[read * 2 + 1]};
                const double dry[2] = {left, right};
                for (unsigned channel = 0; channel < 2; ++channel) {
                    rendered[channel] = dry[channel] * (1 - m_parameters[1]) + delayed[channel] * m_parameters[1];
                    m_delay[m_delayPosition * 2 + channel] = finiteSample(dry[channel] + delayed[channel] * m_parameters[2]);
                }
                m_delayPosition = (m_delayPosition + 1) % MaximumDelay;
                break;
            }
            case MXOriginalEQ: {
                const double dry[2] = {left, right};
                for (unsigned channel = 0; channel < 2; ++channel) {
                    m_low[channel] += m_parameters[0] * (dry[channel] - m_low[channel]);
                    rendered[channel] = m_low[channel] * m_parameters[1]
                        + (dry[channel] - m_low[channel]) * m_parameters[2];
                }
                break;
            }
            case MXOriginalCompressor: {
                const double peak = std::max(std::fabs(left), std::fabs(right));
                const double gain = peak > m_parameters[0]
                    ? (m_parameters[0] + (peak - m_parameters[0]) / m_parameters[1]) / peak : 1;
                rendered[0] = left * gain * m_parameters[2]; rendered[1] = right * gain * m_parameters[2];
                break;
            }
            default: break;
        }
        output[position] = finiteSample(rendered[0]);
        output[position + 1] = finiteSample(rendered[1]);
    }
    m_eventCount = 0;
    return Status::Ok;
}
} // namespace mxoriginal
