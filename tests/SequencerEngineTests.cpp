#include "SequencerEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void mappedNotesTriggerIndependentSamples()
{
    sequencer8::SequencerEngine engine;
    require(engine.laneSnapshot(0).note == 36 && engine.laneSnapshot(7).note == 43,
            "the eight lanes default to consecutive General MIDI drum notes");
    std::vector<float> silence(1), other(1);
    std::vector<sequencer8::OutputEvent> midi;
    const std::vector<sequencer8::InputEvent> hit {{0, 36, 127}};
    engine.process({silence, other}, hit, midi);
    require(silence[0] == 0 && other[0] == 0 && !engine.transportSnapshot().recording,
            "empty lanes are silent and unarmed");
    engine.setSample(0, {1, 1, 1}, {1, 1, 1});
    engine.process({silence, other}, hit, midi);
    engine.clearSample(0);
    engine.process({silence, other}, hit, midi);
    require(silence[0] == 0 && other[0] == 0, "clearing a lane releases its voices");
    engine.setSample(0, {1.0f, 0.5f}, {0.25f, 0.125f});
    engine.setSample(1, {-1.0f}, {-0.5f});
    engine.assignNote(1, 40);
    std::vector<float> left(2), right(2);
    std::vector<sequencer8::OutputEvent> outputMidi;
    const std::vector<sequencer8::InputEvent> input {{0, 36, 127}, {1, 40, 127}};
    engine.process({left, right}, input, outputMidi);
    require(left[0] == 1.0f && right[0] == 0.25f, "default lane note plays its stereo sample");
    require(left[1] == -0.5f && right[1] == -0.375f, "assigned note triggers the requested lane while voices overlap");
}

void sequencePlaybackEmitsMidiAndLoops()
{
    sequencer8::SequencerEngine engine;
    engine.prepare(960.0); // At 60 BPM each audio sample advances exactly one tick.
    engine.setTempo(60.0);
    engine.setSample(0, {1.0f}, {1.0f});
    engine.setSequence({{0, 36, 127}, {2, 36, 64}}, 4);
    engine.setLooping(true);
    engine.setPlaying(true);
    std::vector<float> left(6), right(6);
    std::vector<sequencer8::OutputEvent> midi;
    engine.process({left, right}, {}, midi);
    require(midi.size() == 3, "looped sequence starts emitting events again on the next pass");
    require(midi[0].sampleOffset == 0 && midi[1].sampleOffset == 2 && midi[2].sampleOffset == 4,
            "event offsets follow the sequence clock");
    require(engine.transportSnapshot().playing, "loop transport remains active");
}

void recordsInputAndSupportsMidiControls()
{
    sequencer8::SequencerEngine engine;
    engine.prepare(960.0);
    engine.setTempo(60.0);
    engine.setRecording(true);
    std::vector<float> left(4), right(4);
    std::vector<sequencer8::OutputEvent> midi;
    const std::vector<sequencer8::InputEvent> input {{2, 42, 90}};
    engine.process({left, right}, input, midi);
    require(engine.sequence().size() == 1 && engine.sequence()[0].tick == 2,
            "live MIDI creates tick-accurate sequence events");
    engine.handleProgramChange(5);
    engine.handleControlChange(28, 60);
    require(engine.selectedLane() == 5 && engine.laneSnapshot(5).note == 60,
            "PC selects a lane and CC assigns its note");
}

void liveRecordingDoesNotDoubleTrigger()
{
    sequencer8::SequencerEngine engine;
    engine.prepare(960.0);
    engine.setTempo(60.0);
    engine.setSample(0, {1.0f}, {1.0f});
    engine.setSequence({}, 4);
    engine.setRecording(true);
    engine.setPlaying(true);
    std::vector<float> left(1), right(1);
    std::vector<sequencer8::OutputEvent> midi;
    const std::vector<sequencer8::InputEvent> input {{0, 36, 127}};
    engine.process({left, right}, input, midi);
    require(left[0] == 1.0f && midi.size() == 1, "live sequence recording triggers and emits the note exactly once");
}

void trimsSamplesAndSequences()
{
    sequencer8::SequencerEngine engine;
    engine.setSample(0, {1, 2, 3, 4}, {1, 2, 3, 4});
    engine.setSampleTrim(0, 0.25, 0.75);
    const auto lane = engine.laneSnapshot(0);
    require(lane.trimStart == 1 && lane.trimEnd == 3, "sample trim uses normalised bounds");
    engine.setSequence({{0, 36, 100}, {100, 36, 100}}, 200);
    engine.setSequenceTrim(0.25, 0.75);
    const auto transport = engine.transportSnapshot();
    require(transport.trimStartTick == 50 && transport.trimEndTick == 150,
            "sequence trim uses normalised bounds");
}

void metronomeProducesAnAccentedTransportClick()
{
    sequencer8::SequencerEngine engine;
    engine.prepare(48000.0);
    engine.setTempo(120.0);
    engine.setTimeSignature(6, 8);
    engine.setMetronome(true);
    engine.setPlaying(true);
    std::vector<float> left(256), right(256);
    std::vector<sequencer8::OutputEvent> midi;
    engine.process({left, right}, {}, midi);
    require(std::any_of(left.begin(), left.end(), [](float sample) { return std::abs(sample) > 0.001f; }),
            "enabled metronome renders an audible click while transport is active");
}

void tempoIsNotRestrictedToTheOldDesktopRange()
{
    sequencer8::SequencerEngine engine;
    engine.setTempo(375.0);
    require(engine.transportSnapshot().bpm == 375.0, "tempo accepts values above the old 300 BPM cap");
    engine.setTempo(10.0);
    require(engine.transportSnapshot().bpm == 10.0, "tempo accepts values below the old 20 BPM floor");
}

} // namespace

int main()
{
    mappedNotesTriggerIndependentSamples();
    sequencePlaybackEmitsMidiAndLoops();
    recordsInputAndSupportsMidiControls();
    liveRecordingDoesNotDoubleTrigger();
    trimsSamplesAndSequences();
    metronomeProducesAnAccentedTransportClick();
    tempoIsNotRestrictedToTheOldDesktopRange();
    std::cout << "sequencer8 tests passed\n";
}
