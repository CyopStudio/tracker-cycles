#ifndef MIDIUART_H_
#define MIDIUART_H_

#include "fsl_lpuart.h"

class MidiUart
{
  public:
    struct TxRingBuffer
    {
        volatile int head;
        volatile int tail;
        volatile int activeTransferSize;
        uint8_t* buffer;
    };
    static constexpr int kRxRingBufferSize = 511; // multiply of 3 plus 1
                                                  // (one byte of ring buffer is not used)
    static constexpr int kTxRingBufferSize = 512;
    static constexpr int kLPUART_TxIdle = 0; // matching enum in fsl_lpuart.cpp

    static const bool thruActivated = false;

    void init(LPUART_Type* uartBase);
    void update();

    void write(uint8_t data);
    uint8_t read();
    size_t available();

#ifdef SYNTH_MODULE
    // MIDI thru: the bytes of the input go to the output as they come in, and write() does nothing.
    void setThru(bool on) { thru = on; }
    void forwardReceived(); // after each interrupt of the UART
#endif

    void begin(){};
    bool beginTransmission(int) { return true; };
    void endTransmission(){};

  private:
    void queue(uint8_t data);

#ifdef SYNTH_MODULE
    volatile bool thru = false;
    uint16_t thruTail = 0; // the first byte of the receive buffer that the thru hasn't seen
#endif
    TxRingBuffer writeRingBuffer;
    LPUART_Type* uartBase;
    lpuart_handle_t lpuartHandle;
    lpuart_transfer_t txTransfer;
    lpuart_transfer_t rxTransfer;
};

#endif /* MIDIUART_H_ */
