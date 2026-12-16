#pragma once

#include "SequencerEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_osc/juce_osc.h>

class Sequencer8AudioProcessor final
    : public juce::AudioProcessor,
      private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback> {
public:
    Sequencer8AudioProcessor();
    ~Sequencer8AudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool loadSample(std::size_t lane, const juce::File&, juce::String& error);
    bool loadMidiFile(const juce::File&, juce::String& error);
    bool saveMidiFile(const juce::File&, juce::String& error) const;
    sequencer8::SequencerEngine& engine() noexcept { return engine_; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void oscMessageReceived(const juce::OSCMessage&) override;
    void applyParameterChanges();

    sequencer8::SequencerEngine engine_;
    mutable juce::CriticalSection engineLock_;
    juce::AudioProcessorValueTreeState state_;
    juce::OSCReceiver oscReceiver_{"sequencer8 OSC"};
    std::vector<juce::MidiMessage> pendingMidi_;
    int appliedLane_ = -1;
    float appliedPlayhead_ = -1.0f;
    float appliedTrimStart_ = -1.0f;
    float appliedTrimEnd_ = -1.0f;
    float appliedTempo_ = -1.0f;
    int appliedNote_ = -1;
    bool appliedPlaying_ = false;
    bool appliedRecording_ = false;
    bool appliedLooping_ = false;
    bool appliedMuted_ = false;
    bool clearSampleWasDown_ = false;
    bool clearSequenceWasDown_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sequencer8AudioProcessor)
};
