// tracker-polix: where Polix gets its transport and tempo from (plan §5.3.1, D10).
// Today the tracker sequencer (SequencerTransport.cpp, the only Polix file that includes
// mtSequencer.h). If the sequencer is ever removed, a StandaloneTransport replaces it and
// nothing else in Polix changes.
#pragma once

namespace polix
{

class Transport
{
  public:
    virtual ~Transport() = default;
    virtual bool playing() const = 0;
    virtual float tempo() const = 0;        // BPM (quarter notes)
    virtual bool internalClock() const = 0; // false: follow incoming MIDI clock
    // Play button on the Polix screen: start (pattern, or song with Shift) / stop.
    virtual void togglePlay(bool song) = 0;
};

Transport& sequencerTransport();

} // namespace polix
