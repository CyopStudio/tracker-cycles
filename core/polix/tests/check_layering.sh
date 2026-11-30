#!/bin/sh
# tracker-polix layering rule (TRACKER_POLIX_PLAN.md §5.3.1): the sequencer must stay removable.
#  * engine/, io/, edit/ and store/ include no tracker headers.
#  * in host/, only SequencerTransport.cpp includes mtSequencer.h.
# Run from core/polix (make check).
bad=""
for f in $(grep -rlE '#include *"(mtSequencer|mtStructs|mtConfig|mtMidi|Platform)\.h"' engine io edit store); do
    bad="$bad $f"
done
for f in $(grep -rlE '#include *"mtSequencer\.h"' host); do
    [ "$f" = "host/SequencerTransport.cpp" ] || bad="$bad $f"
done
if [ -n "$bad" ]; then
    echo "polix layering violated by:$bad"
    exit 1
fi
echo "polix layering OK"
