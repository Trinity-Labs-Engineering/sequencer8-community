#include "SequencerEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace sequencer8 {

SequencerEngine::SequencerEngine()
{
    for (std::size_t lane = 0; lane < laneCount; ++lane)
        lanes_[lane].note = 36 + static_cast<int>(lane);
}

void SequencerEngine::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
}

std::size_t SequencerEngine::checkedLane(std::size_t lane)
{
    if (lane >= laneCount)
        throw std::out_of_range("sequencer8 lane index must be between 0 and 7");
    return lane;
}

double SequencerEngine::clampNormalised(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

bool SequencerEngine::setSample(std::size_t lane, std::vector<float> left, std::vector<float> right)
{
    if (left.empty() || left.size() != right.size())
        return false;
    auto& item = lanes_[checkedLane(lane)];
    item.left = std::move(left);
    item.right = std::move(right);
    item.trimStart = 0;
    item.trimEnd = item.left.size();
    for (auto& voice : item.voices)
        voice = {};
    return true;
}

void SequencerEngine::clearSample(std::size_t lane)
{
    auto& item = lanes_[checkedLane(lane)];
    const auto note = item.note;
    item = {};
    item.note = note;
}

void SequencerEngine::setSampleTrim(std::size_t lane, double normalisedStart, double normalisedEnd)
{
    auto& item = lanes_[checkedLane(lane)];
    const auto start = static_cast<std::size_t>(std::llround(clampNormalised(normalisedStart) * item.left.size()));
    const auto end = static_cast<std::size_t>(std::llround(clampNormalised(normalisedEnd) * item.left.size()));
    item.trimStart = std::min(start, end);
    item.trimEnd = std::max(start, end);
}

void SequencerEngine::assignNote(std::size_t lane, int note)
{
    lanes_[checkedLane(lane)].note = std::clamp(note, 0, 127);
}

void SequencerEngine::setMuted(std::size_t lane, bool muted)
{
    lanes_[checkedLane(lane)].muted = muted;
}

LaneSnapshot SequencerEngine::laneSnapshot(std::size_t lane) const
{
    const auto& item = lanes_[checkedLane(lane)];
    return {item.note, item.muted, std::min(item.left.size(), item.right.size()), item.trimStart, item.trimEnd};
}

void SequencerEngine::setSequence(std::vector<SequenceEvent> events, std::uint32_t lengthTicks)
{
    std::sort(events.begin(), events.end());
    events.erase(std::remove_if(events.begin(), events.end(), [](const auto& event) {
        return event.note > 127 || event.velocity == 0;
    }), events.end());
    events_ = std::move(events);
    sequenceLengthTicks_ = std::max<std::uint32_t>(lengthTicks, 1);
    trimStartTick_ = 0;
    trimEndTick_ = sequenceLengthTicks_;
    seek(0.0);
}

void SequencerEngine::clearSequence()
{
    events_.clear();
    playing_ = recording_ = false;
    seek(0.0);
}

void SequencerEngine::setPlaying(bool enabled)
{
    playing_ = enabled;
    if (playing_ && playheadTick_ >= trimEndTick_)
        playheadTick_ = trimStartTick_;
    resetEventCursor();
}

void SequencerEngine::setRecording(bool enabled)
{
    recording_ = enabled;
    if (enabled && playheadTick_ >= trimEndTick_)
        seek(0.0);
}

void SequencerEngine::setTempo(double bpm)
{
    bpm_ = std::max(1.0, bpm);
}

void SequencerEngine::setTimeSignature(int numerator, int denominator)
{
    signatureNumerator_ = std::clamp(numerator, 1, 255);
    signatureDenominator_ = denominator == 2 || denominator == 4 || denominator == 8 || denominator == 16
        || denominator == 32 || denominator == 64 || denominator == 128
        ? denominator : 4;
    lastBeat_ = -1;
}

void SequencerEngine::seek(double normalisedPosition)
{
    playheadTick_ = trimStartTick_ + clampNormalised(normalisedPosition) * (trimEndTick_ - trimStartTick_);
    resetEventCursor();
    lastBeat_ = -1;
}

void SequencerEngine::setSequenceTrim(double normalisedStart, double normalisedEnd)
{
    const auto start = static_cast<std::uint32_t>(std::llround(clampNormalised(normalisedStart) * sequenceLengthTicks_));
    const auto end = static_cast<std::uint32_t>(std::llround(clampNormalised(normalisedEnd) * sequenceLengthTicks_));
    trimStartTick_ = std::min(start, end);
    trimEndTick_ = std::max(start, end);
    if (trimEndTick_ == trimStartTick_)
        trimEndTick_ = std::min(sequenceLengthTicks_, trimStartTick_ + 1);
    seek(0.0);
}

TransportSnapshot SequencerEngine::transportSnapshot() const
{
    return {playing_, recording_, looping_, bpm_, playheadTick_, trimStartTick_, trimEndTick_};
}

void SequencerEngine::selectLane(std::size_t lane)
{
    selectedLane_ = checkedLane(lane);
}

void SequencerEngine::trigger(std::uint8_t note, std::uint8_t velocity)
{
    for (auto& lane : lanes_) {
        if (lane.note != note || lane.muted || lane.trimEnd <= lane.trimStart)
            continue;
        auto voice = std::find_if(lane.voices.begin(), lane.voices.end(), [](const auto& candidate) {
            return !candidate.active;
        });
        if (voice == lane.voices.end())
            voice = lane.voices.begin();
        *voice = {true, lane.trimStart, static_cast<float>(velocity) / 127.0f};
    }
}

void SequencerEngine::record(std::uint8_t note, std::uint8_t velocity)
{
    if (!recording_)
        return;
    const SequenceEvent event {static_cast<std::uint32_t>(std::llround(playheadTick_)), note, velocity};
    const auto insertion = std::upper_bound(events_.begin(), events_.end(), event);
    const auto insertionIndex = static_cast<std::size_t>(insertion - events_.begin());
    events_.insert(insertion, event);
    if (insertionIndex < nextEvent_)
        ++nextEvent_;
}

void SequencerEngine::renderSample(float& left, float& right)
{
    for (auto& lane : lanes_) {
        for (auto& voice : lane.voices) {
            if (!voice.active)
                continue;
            if (voice.position >= lane.trimEnd || voice.position >= lane.left.size()) {
                voice.active = false;
                continue;
            }
            left += lane.left[voice.position] * voice.gain;
            right += lane.right[voice.position] * voice.gain;
            ++voice.position;
        }
    }
}

void SequencerEngine::renderMetronome(float& left, float& right)
{
    if (!metronome_ || (!playing_ && !recording_))
        return;
    const auto ticksPerBeat = pulsesPerQuarterNote * 4.0 / signatureDenominator_;
    const auto beat = static_cast<long long>(std::floor(playheadTick_ / ticksPerBeat));
    if (beat != lastBeat_) {
        lastBeat_ = beat;
        clickRemaining_ = static_cast<std::size_t>(sampleRate_ * 0.025);
        clickFrequency_ = beat % signatureNumerator_ == 0 ? 1900.0f : 1250.0f;
        clickPhase_ = 0.0f;
    }
    if (clickRemaining_ == 0)
        return;
    const auto total = std::max<std::size_t>(1, static_cast<std::size_t>(sampleRate_ * 0.025));
    const auto envelope = static_cast<float>(clickRemaining_) / total;
    const auto sample = std::sin(clickPhase_) * envelope * 0.22f;
    clickPhase_ += static_cast<float>(2.0 * std::numbers::pi * clickFrequency_ / sampleRate_);
    --clickRemaining_;
    left += sample;
    right += sample;
}

void SequencerEngine::resetEventCursor()
{
    nextEvent_ = static_cast<std::size_t>(std::lower_bound(events_.begin(), events_.end(), playheadTick_,
        [](const SequenceEvent& event, double tick) { return event.tick < tick; }) - events_.begin());
}

void SequencerEngine::advanceTransport()
{
    if (!playing_ && !recording_)
        return;
    playheadTick_ += bpm_ * pulsesPerQuarterNote / (60.0 * sampleRate_);
    if (playheadTick_ < trimEndTick_)
        return;
    if (looping_) {
        playheadTick_ = trimStartTick_;
        resetEventCursor();
    } else {
        playheadTick_ = trimEndTick_;
        playing_ = false;
        recording_ = false;
    }
}

void SequencerEngine::process(StereoOutput output, std::span<const InputEvent> input,
                              std::vector<OutputEvent>& midiOutput)
{
    const auto samples = std::min(output.left.size(), output.right.size());
    std::fill_n(output.left.begin(), samples, 0.0f);
    std::fill_n(output.right.begin(), samples, 0.0f);
    auto inputCursor = input.begin();

    for (std::size_t sample = 0; sample < samples; ++sample) {
        while (inputCursor != input.end() && inputCursor->sampleOffset <= sample) {
            record(inputCursor->note, inputCursor->velocity);
            if (!playing_)
                trigger(inputCursor->note, inputCursor->velocity);
            ++inputCursor;
        }

        if (playing_) {
            while (nextEvent_ < events_.size() && events_[nextEvent_].tick <= playheadTick_) {
                const auto& event = events_[nextEvent_++];
                if (event.tick >= trimStartTick_ && event.tick < trimEndTick_) {
                    trigger(event.note, event.velocity);
                    midiOutput.push_back({sample, event.note, event.velocity});
                }
            }
        }

        renderSample(output.left[sample], output.right[sample]);
        renderMetronome(output.left[sample], output.right[sample]);
        advanceTransport();
    }
}

void SequencerEngine::handleProgramChange(int program)
{
    if (program >= 0 && program < static_cast<int>(laneCount)) {
        selectLane(static_cast<std::size_t>(program));
        return;
    }
    switch (program) {
    case 8: setPlaying(true); break;
    case 9: setPlaying(false); setRecording(false); break;
    case 10: setRecording(true); break;
    case 11: setLooping(!looping_); break;
    case 12: clearSequence(); break;
    default: break;
    }
}

void SequencerEngine::handleControlChange(int controller, int value)
{
    const auto enabled = value >= 64;
    const auto normalised = clampNormalised(static_cast<double>(value) / 127.0);
    switch (controller) {
    case 20: selectLane(std::min<std::size_t>(static_cast<std::size_t>(std::max(value, 0) / 16), 7)); break;
    case 21: seek(normalised); break;
    case 22: setPlaying(enabled); break;
    case 23: setRecording(enabled); break;
    case 24: setLooping(enabled); break;
    case 25: if (enabled) clearSample(selectedLane_); break;
    case 26: setSampleTrim(selectedLane_, normalised,
                           laneSnapshot(selectedLane_).sampleLength == 0 ? 1.0 :
                           static_cast<double>(laneSnapshot(selectedLane_).trimEnd) / laneSnapshot(selectedLane_).sampleLength); break;
    case 27: setSampleTrim(selectedLane_, laneSnapshot(selectedLane_).sampleLength == 0 ? 0.0 :
                           static_cast<double>(laneSnapshot(selectedLane_).trimStart) / laneSnapshot(selectedLane_).sampleLength,
                           normalised); break;
    case 28: assignNote(selectedLane_, value); break;
    default: break;
    }
}

} // namespace sequencer8
