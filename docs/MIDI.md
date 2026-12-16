# sequencer8 MIDI contract

Program Change messages select or invoke modes:

- `0..7`: select sample lane 1..8
- `8`: play the loaded sequence
- `9`: stop playback and recording
- `10`: record incoming note triggers into the sequence
- `11`: toggle sequence looping
- `12`: delete the sequence

Control Change messages expose continuous and toggle controls:

- `CC20`: select lane
- `CC21`: sequence playhead
- `CC22`: playback
- `CC23`: recording
- `CC24`: looping
- `CC25`: delete the selected sample at values `64..127`
- `CC26`: selected-sample trim start
- `CC27`: selected-sample trim end
- `CC28`: assign MIDI note `0..127` to the selected lane

