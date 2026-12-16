#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace sequencer8 {

constexpr std::size_t laneCount = 8;
constexpr std::uint32_t pulsesPerQuarterNote = 960;

struct SequenceEvent {
    std::uint32_t tick = 0;
    std::uint8_t note = 36;
    std::uint8_t velocity = 100;

    auto operator<=>(const SequenceEvent&) const = default;
};

struct InputEvent {
    std::size_t sampleOffset = 0;
    std::uint8_t note = 36;
    std::uint8_t velocity = 100;
};

struct OutputEvent {
    std::size_t sampleOffset = 0;
    std::uint8_t note = 36;
    std::uint8_t velocity = 100;
};

struct StereoOutput {
    std::span<float> left;
    std::span<float> right;
};

struct LaneSnapshot {
    int note = 36;
    bool muted = false;
    std::size_t sampleLength = 0;
    std::size_t trimStart = 0;
    std::size_t trimEnd = 0;
};

struct TransportSnapshot {
    bool playing = false;
    bool recording = false;
    bool looping = false;
    double bpm = 120.0;
    double playheadTick = 0.0;
    std::uint32_t trimStartTick = 0;
    std::uint32_t trimEndTick = pulsesPerQuarterNote * 4;
};

class SequencerEngine {
public:
    SequencerEngine();
    void prepare(double sampleRate);
    [[nodiscard]] double sampleRate() const noexcept { return sampleRate_; }
    void process(StereoOutput, std::span<const InputEvent>, std::vector<OutputEvent>& midiOutput);

    bool setSample(std::size_t lane, std::vector<float> left, std::vector<float> right);
    void clearSample(std::size_t lane);
    void setSampleTrim(std::size_t lane, double normalisedStart, double normalisedEnd);
    void assignNote(std::size_t lane, int note);
    void setMuted(std::size_t lane, bool muted);
    [[nodiscard]] LaneSnapshot laneSnapshot(std::size_t lane) const;

    void setSequence(std::vector<SequenceEvent> events, std::uint32_t lengthTicks);
    [[nodiscard]] const std::vector<SequenceEvent>& sequence() const noexcept { return events_; }
    [[nodiscard]] std::uint32_t sequenceLengthTicks() const noexcept { return sequenceLengthTicks_; }
    void clearSequence();
    void setPlaying(bool enabled);
    void setRecording(bool enabled);
    void setLooping(bool enabled) noexcept { looping_ = enabled; }
    void setTempo(double bpm);
    void setMetronome(bool enabled) noexcept { metronome_ = enabled; }
    void setTimeSignature(int numerator, int denominator);
    void seek(double normalisedPosition);
    void setSequenceTrim(double normalisedStart, double normalisedEnd);
    [[nodiscard]] TransportSnapshot transportSnapshot() const;

    [[nodiscard]] std::size_t selectedLane() const noexcept { return selectedLane_; }
    void selectLane(std::size_t lane);
    void handleProgramChange(int program);
    void handleControlChange(int controller, int value);

private:
    struct Voice {
        bool active = false;
        std::size_t position = 0;
        float gain = 1.0f;
    };
    struct Lane {
        std::vector<float> left;
        std::vector<float> right;
        std::array<Voice, 4> voices;
        int note = 36;
        bool muted = false;
        std::size_t trimStart = 0;
        std::size_t trimEnd = 0;
    };

    static std::size_t checkedLane(std::size_t lane);
    static double clampNormalised(double value);
    void trigger(std::uint8_t note, std::uint8_t velocity);
    void record(std::uint8_t note, std::uint8_t velocity);
    void renderSample(float& left, float& right);
    void renderMetronome(float& left, float& right);
    void resetEventCursor();
    void advanceTransport();

    std::array<Lane, laneCount> lanes_;
    std::vector<SequenceEvent> events_;
    double sampleRate_ = 48000.0;
    double bpm_ = 120.0;
    double playheadTick_ = 0.0;
    std::uint32_t sequenceLengthTicks_ = pulsesPerQuarterNote * 4;
    std::uint32_t trimStartTick_ = 0;
    std::uint32_t trimEndTick_ = pulsesPerQuarterNote * 4;
    std::size_t nextEvent_ = 0;
    std::size_t selectedLane_ = 0;
    bool playing_ = false;
    bool recording_ = false;
    bool looping_ = false;
    bool metronome_ = false;
    int signatureNumerator_ = 4;
    int signatureDenominator_ = 4;
    long long lastBeat_ = -1;
    std::size_t clickRemaining_ = 0;
    float clickPhase_ = 0.0f;
    float clickFrequency_ = 1400.0f;
};

} // namespace sequencer8
