#include "PluginProcessor.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

float parameterValue(juce::AudioProcessorValueTreeState& state, const char* id)
{
    return state.getRawParameterValue(id)->load();
}

bool parameterEnabled(juce::AudioProcessorValueTreeState& state, const char* id)
{
    return parameterValue(state, id) >= 0.5f;
}

bool parameterChanged(float left, float right)
{
    return std::abs(left - right) > std::numeric_limits<float>::epsilon();
}

} // namespace

Sequencer8AudioProcessor::Sequencer8AudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Stereo output", juce::AudioChannelSet::stereo(), true)),
      state_(*this, nullptr, "sequencer8", createParameterLayout())
{
    const auto port = juce::SystemStats::getEnvironmentVariable("GROOVEBOX_SEQUENCER8_OSC_PORT", "17802").getIntValue();
    if (oscReceiver_.connect(port))
        oscReceiver_.addListener(this);
}

Sequencer8AudioProcessor::~Sequencer8AudioProcessor()
{
    oscReceiver_.removeListener(this);
    oscReceiver_.disconnect();
}

juce::AudioProcessorValueTreeState::ParameterLayout Sequencer8AudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"lane", 1}, "Lane", 1, 8, 1));
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"note", 1}, "Assigned note", 0, 127, 36));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"tempo", 1}, "Tempo", 20.0f, 300.0f, 120.0f));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"play", 1}, "Play", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"record", 1}, "Record", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"loop", 1}, "Loop", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"mute", 1}, "Mute lane", false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"playhead", 1}, "Playhead", 0.0f, 1.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"sampleTrimStart", 1}, "Sample trim start", 0.0f, 1.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"sampleTrimEnd", 1}, "Sample trim end", 0.0f, 1.0f, 1.0f));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"clearSample", 1}, "Delete sample", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"clearSequence", 1}, "Delete sequence", false));
    return layout;
}

void Sequencer8AudioProcessor::prepareToPlay(double sampleRate, int)
{
    engine_.prepare(sampleRate);
}

bool Sequencer8AudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Sequencer8AudioProcessor::applyParameterChanges()
{
    const auto lane = juce::jlimit(0, 7, static_cast<int>(parameterValue(state_, "lane")) - 1);
    if (lane != appliedLane_) {
        appliedLane_ = lane;
        engine_.selectLane(static_cast<std::size_t>(lane));
    }
    const auto laneIndex = static_cast<std::size_t>(lane);
    const auto trimStart = parameterValue(state_, "sampleTrimStart");
    const auto trimEnd = parameterValue(state_, "sampleTrimEnd");
    if (parameterChanged(trimStart, appliedTrimStart_) || parameterChanged(trimEnd, appliedTrimEnd_)) {
        engine_.setSampleTrim(laneIndex, trimStart, trimEnd);
        appliedTrimStart_ = trimStart;
        appliedTrimEnd_ = trimEnd;
    }
    const auto note = static_cast<int>(parameterValue(state_, "note"));
    if (note != appliedNote_) {
        engine_.assignNote(laneIndex, note);
        appliedNote_ = note;
    }
    const auto tempo = parameterValue(state_, "tempo");
    if (parameterChanged(tempo, appliedTempo_)) {
        engine_.setTempo(tempo);
        appliedTempo_ = tempo;
    }
    const auto playhead = parameterValue(state_, "playhead");
    if (parameterChanged(playhead, appliedPlayhead_)) {
        engine_.seek(playhead);
        appliedPlayhead_ = playhead;
    }

    const auto playing = parameterEnabled(state_, "play");
    const auto recording = parameterEnabled(state_, "record");
    const auto looping = parameterEnabled(state_, "loop");
    const auto muted = parameterEnabled(state_, "mute");
    if (playing != appliedPlaying_) engine_.setPlaying(playing);
    if (recording != appliedRecording_) engine_.setRecording(recording);
    if (looping != appliedLooping_) engine_.setLooping(looping);
    if (muted != appliedMuted_) engine_.setMuted(laneIndex, muted);
    appliedPlaying_ = playing;
    appliedRecording_ = recording;
    appliedLooping_ = looping;
    appliedMuted_ = muted;

    const auto clearSample = parameterEnabled(state_, "clearSample");
    if (clearSample && !clearSampleWasDown_)
        engine_.clearSample(laneIndex);
    clearSampleWasDown_ = clearSample;
    const auto clearSequence = parameterEnabled(state_, "clearSequence");
    if (clearSequence && !clearSequenceWasDown_)
        engine_.clearSequence();
    clearSequenceWasDown_ = clearSequence;
}

void Sequencer8AudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    // OSC file operations can take milliseconds. The JACK callback must never
    // wait behind them: keep the last safe block silent and try again next cycle.
    const juce::ScopedTryLock lock(engineLock_);
    if (!lock.isLocked()) {
        buffer.clear();
        return;
    }
    applyParameterChanges();

    std::vector<sequencer8::InputEvent> input;
    input.reserve(static_cast<std::size_t>(midi.getNumEvents()));
    std::vector<std::pair<juce::MidiMessage, int>> passthrough;
    for (const auto metadata : midi) {
        const auto message = metadata.getMessage();
        if (message.isNoteOn()) {
            input.push_back({static_cast<std::size_t>(metadata.samplePosition),
                             static_cast<std::uint8_t>(message.getNoteNumber()),
                             static_cast<std::uint8_t>(message.getVelocity())});
            passthrough.emplace_back(message, metadata.samplePosition);
        } else if (message.isNoteOff()) {
            passthrough.emplace_back(message, metadata.samplePosition);
        } else if (message.isProgramChange())
            engine_.handleProgramChange(message.getProgramChangeNumber());
        else if (message.isController())
            engine_.handleControlChange(message.getControllerNumber(), message.getControllerValue());
    }
    for (const auto& message : pendingMidi_) {
        if (message.isNoteOn())
            input.push_back({0, static_cast<std::uint8_t>(message.getNoteNumber()),
                             static_cast<std::uint8_t>(message.getVelocity())});
        passthrough.emplace_back(message, 0);
    }
    pendingMidi_.clear();
    std::sort(input.begin(), input.end(), [](const auto& left, const auto& right) {
        return left.sampleOffset < right.sampleOffset;
    });

    std::vector<sequencer8::OutputEvent> output;
    engine_.process({std::span(buffer.getWritePointer(0), static_cast<std::size_t>(buffer.getNumSamples())),
                     std::span(buffer.getWritePointer(1), static_cast<std::size_t>(buffer.getNumSamples()))},
                    input, output);
    midi.clear();
    for (const auto& event : output) {
        midi.addEvent(juce::MidiMessage::noteOn(1, event.note, event.velocity), static_cast<int>(event.sampleOffset));
        midi.addEvent(juce::MidiMessage::noteOff(1, event.note),
                      std::min(static_cast<int>(event.sampleOffset + 1), buffer.getNumSamples() - 1));
    }
    for (const auto& [message, samplePosition] : passthrough)
        midi.addEvent(message, juce::jlimit(0, buffer.getNumSamples() - 1, samplePosition));
}

void Sequencer8AudioProcessor::oscMessageReceived(const juce::OSCMessage& message)
{
    const auto address = message.getAddressPattern().toString();
    const auto intAt = [&message](int index, int fallback = 0) {
        return index < message.size() && message[index].isInt32() ? static_cast<int>(message[index].getInt32()) : fallback;
    };
    const auto floatAt = [&message](int index, float fallback = 0.0f) {
        if (index >= message.size()) return fallback;
        if (message[index].isFloat32()) return message[index].getFloat32();
        if (message[index].isInt32()) return static_cast<float>(message[index].getInt32());
        return fallback;
    };
    const auto stringAt = [&message](int index) {
        return index < message.size() && message[index].isString() ? message[index].getString() : juce::String{};
    };

    if (address == "/sequencer8/sample-load") {
        juce::String error;
        loadSample(static_cast<std::size_t>(juce::jlimit(0, 7, intAt(0))), juce::File(stringAt(1)), error);
        return;
    }
    if (address == "/sequencer8/sequence-load") {
        juce::String error;
        loadMidiFile(juce::File(stringAt(0)), error);
        return;
    }
    if (address == "/sequencer8/sequence-save") {
        juce::String error;
        saveMidiFile(juce::File(stringAt(0)), error);
        return;
    }

    if (address == "/sequencer8/midi") {
        const auto size = juce::jlimit(1, 3, intAt(0, 3));
        const std::array<juce::uint8, 3> bytes{
            static_cast<juce::uint8>(juce::jlimit(0, 255, intAt(1))),
            static_cast<juce::uint8>(juce::jlimit(0, 255, intAt(2))),
            static_cast<juce::uint8>(juce::jlimit(0, 255, intAt(3))),
        };
        const juce::ScopedLock lock(engineLock_);
        pendingMidi_.emplace_back(bytes.data(), size, 0.0);
        return;
    }

    const juce::ScopedLock lock(engineLock_);
    const auto lane = static_cast<std::size_t>(juce::jlimit(0, 7, intAt(0)));
    if (address == "/sequencer8/lane") engine_.selectLane(lane);
    else if (address == "/sequencer8/play") engine_.setPlaying(intAt(0) != 0);
    else if (address == "/sequencer8/record") engine_.setRecording(intAt(0) != 0);
    else if (address == "/sequencer8/loop") engine_.setLooping(intAt(0) != 0);
    else if (address == "/sequencer8/tempo") engine_.setTempo(floatAt(0, 120.0f));
    else if (address == "/sequencer8/metronome") engine_.setMetronome(intAt(0) != 0);
    else if (address == "/sequencer8/time-signature") engine_.setTimeSignature(intAt(0, 4), intAt(1, 4));
    else if (address == "/sequencer8/seek") engine_.seek(floatAt(0));
    else if (address == "/sequencer8/sequence-trim") engine_.setSequenceTrim(floatAt(0), floatAt(1, 1.0f));
    else if (address == "/sequencer8/sample-trim") engine_.setSampleTrim(lane, floatAt(1), floatAt(2, 1.0f));
    else if (address == "/sequencer8/sample-note") engine_.assignNote(lane, intAt(1, 36));
    else if (address == "/sequencer8/sample-mute") engine_.setMuted(lane, intAt(1) != 0);
    else if (address == "/sequencer8/sample-clear") engine_.clearSample(lane);
    else if (address == "/sequencer8/sequence-clear") engine_.clearSequence();
    else if (address == "/sequencer8/note-on") pendingMidi_.push_back(juce::MidiMessage::noteOn(1, intAt(0, 60), static_cast<juce::uint8>(juce::jlimit(1, 127, intAt(1, 100)))));
    else if (address == "/sequencer8/note-off") pendingMidi_.push_back(juce::MidiMessage::noteOff(1, intAt(0, 60)));
}

juce::AudioProcessorEditor* Sequencer8AudioProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor(*this);
}

void Sequencer8AudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    if (auto xml = state_.copyState().createXml())
        copyXmlToBinary(*xml, destination);
}

void Sequencer8AudioProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(state_.state.getType()))
            state_.replaceState(juce::ValueTree::fromXml(*xml));
    appliedLane_ = -1;
}

bool Sequencer8AudioProcessor::loadSample(std::size_t lane, const juce::File& source, juce::String& error)
{
    // A failed load must silence the previous sample and all its voices.
    {
        const juce::ScopedLock lock(engineLock_);
        engine_.clearSample(lane);
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(source));
    if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0
        || reader->lengthInSamples <= 0 || reader->lengthInSamples > 32 * 1024 * 1024
        || reader->lengthInSamples * engine_.sampleRate() / reader->sampleRate > 32 * 1024 * 1024) {
        error = "Unsupported or unreadable sample: " + source.getFullPathName();
        return false;
    }
    const auto sourceSamples = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> sourceAudio(2, sourceSamples);
    if (!reader->read(&sourceAudio, 0, sourceSamples, 0, true, reader->numChannels > 1)) {
        error = "Could not decode " + source.getFullPathName();
        return false;
    }
    if (reader->numChannels == 1)
        sourceAudio.copyFrom(1, 0, sourceAudio, 0, 0, sourceSamples);
    const auto destinationSamples = static_cast<int>(std::ceil(sourceSamples * engine_.sampleRate() / reader->sampleRate));
    std::vector<float> left(static_cast<std::size_t>(destinationSamples));
    std::vector<float> right(static_cast<std::size_t>(destinationSamples));
    const auto ratio = reader->sampleRate / engine_.sampleRate();
    juce::LagrangeInterpolator leftInterpolator;
    juce::LagrangeInterpolator rightInterpolator;
    leftInterpolator.process(ratio, sourceAudio.getReadPointer(0), left.data(), destinationSamples);
    rightInterpolator.process(ratio, sourceAudio.getReadPointer(1), right.data(), destinationSamples);
    const juce::ScopedLock lock(engineLock_);
    return engine_.setSample(lane, std::move(left), std::move(right));
}

bool Sequencer8AudioProcessor::loadMidiFile(const juce::File& source, juce::String& error)
{
    auto stream = source.createInputStream();
    juce::MidiFile file;
    if (stream == nullptr || !file.readFrom(*stream)) {
        error = "Could not read Standard MIDI File: " + source.getFullPathName();
        return false;
    }
    if (file.getTimeFormat() <= 0) {
        error = "SMPTE-timed MIDI files are not supported; use PPQ timing.";
        return false;
    }
    std::vector<sequencer8::SequenceEvent> events;
    double finalTick = 1.0;
    for (int track = 0; track < file.getNumTracks(); ++track) {
        const auto* sequence = file.getTrack(track);
        for (int index = 0; index < sequence->getNumEvents(); ++index) {
            const auto& message = sequence->getEventPointer(index)->message;
            finalTick = std::max(finalTick, message.getTimeStamp() * sequencer8::pulsesPerQuarterNote / file.getTimeFormat());
            if (!message.isNoteOn())
                continue;
            events.push_back({static_cast<std::uint32_t>(std::llround(message.getTimeStamp()
                              * sequencer8::pulsesPerQuarterNote / file.getTimeFormat())),
                              static_cast<std::uint8_t>(message.getNoteNumber()),
                              static_cast<std::uint8_t>(message.getVelocity())});
        }
    }
    const juce::ScopedLock lock(engineLock_);
    engine_.setSequence(std::move(events), static_cast<std::uint32_t>(std::ceil(finalTick)));
    return true;
}

bool Sequencer8AudioProcessor::saveMidiFile(const juce::File& destination, juce::String& error) const
{
    std::vector<sequencer8::SequenceEvent> events;
    {
        const juce::ScopedLock lock(engineLock_);
        events = engine_.sequence();
    }
    juce::MidiMessageSequence sequence;
    for (const auto& event : events) {
        auto on = juce::MidiMessage::noteOn(1, event.note, event.velocity);
        on.setTimeStamp(event.tick);
        sequence.addEvent(on);
        auto off = juce::MidiMessage::noteOff(1, event.note);
        off.setTimeStamp(event.tick + 1);
        sequence.addEvent(off);
    }
    sequence.updateMatchedPairs();
    juce::MidiFile file;
    file.setTicksPerQuarterNote(static_cast<int>(sequencer8::pulsesPerQuarterNote));
    file.addTrack(sequence);
    destination.getParentDirectory().createDirectory();
    if (destination.existsAsFile() && !destination.deleteFile()) {
        error = "Could not replace " + destination.getFullPathName();
        return false;
    }
    auto stream = destination.createOutputStream();
    if (stream == nullptr || !file.writeTo(*stream)) {
        error = "Could not write Standard MIDI File: " + destination.getFullPathName();
        return false;
    }
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Sequencer8AudioProcessor();
}
