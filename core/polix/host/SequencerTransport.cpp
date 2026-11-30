// The ONLY Polix file that includes mtSequencer.h (plan §5.3.1 rule 1).
#include "mtSequencer.h"
#include "polix_transport.h"

namespace polix
{

namespace
{

class SequencerTransport final : public Transport
{
  public:
    bool playing() const override { return sequencer.getSeqState() != Sequencer::SEQ_STATE_STOP; }
    float tempo() const override { return sequencer.getCurrentTempo(); }
    bool internalClock() const override { return sequencer.isSetInternalClock(); }
    void togglePlay(bool song) override
    {
        if (sequencer.getSeqState() == Sequencer::SEQ_STATE_STOP)
        {
            if (song)
                sequencer.playSong();
            else
                sequencer.playPattern();
        }
        else
        {
            sequencer.stop();
        }
    }
};

SequencerTransport s_transport;

} // namespace

Transport& sequencerTransport()
{
    return s_transport;
}

} // namespace polix
