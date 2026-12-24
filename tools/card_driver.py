#!/usr/bin/env python3
"""psyqo's memory card driver without its busy-wait (docs/performance.md).   tools/card_driver.py memory-card.cpp OUT

The card needs about 16 ms of rest between sectors. psyqo spins the CPU through it, which costs a frame or more per sector.
Here an asynchronous transfer is handed to cardLater() (main.cpp) instead, which starts it after the same rest. The bus is
free meanwhile, so the pads are read. What is sent to the card, and in what order, doesn't change.
Compiled into the game, it takes the place of the library's own object.
"""
import sys

EDITS = [
    ("    busyLoop(c_interTransactionDelay);\n", "    if (m_blocking) busyLoop(c_interTransactionDelay);\n"),
    ("    startTransfer(action, port, sector, readBuf, writeBuf);\n}\n\nvoid psyqo::MemoryCard::onAsyncAttemptDone",
     """    m_port = port, m_sector = sector;
    m_readBuffer = reinterpret_cast<uint8_t *>(readBuf);
    m_writeBuffer = reinterpret_cast<const uint8_t *>(writeBuf);
    const bool owned = SIO0Bus::owned();
    if (owned) SIO0Bus::release();
    cardLater([this, owned]() {
        if (owned) SIO0Bus::acquire();
        startTransfer(m_retryAction, m_port, m_sector, m_readBuffer, m_writeBuffer);
    });
}

void psyqo::MemoryCard::onAsyncAttemptDone"""),
    # the rest counts from here, in the interrupt, so that it overlaps the frame's own work
    ("    SIO::Ctrl = 0;  // deselect\n    CPU::IMask.clear(CPU::IRQ::Controller);\n", "    SIO::Ctrl = 0;  // deselect\n    g_cardSince = COUNTERS[1].value;\n    CPU::IMask.clear(CPU::IRQ::Controller);\n"),
    ('#include "psyqo/kernel.hh"\n', '#include "psyqo/kernel.hh"\n#include "psyqo/sio0-bus.hh"\n#include "common/hardware/counters.h"\n\n'
     'void cardLater(eastl::function<void()> &&start);\nextern volatile uint16_t g_cardSince;\n'),
]
text = open(sys.argv[1]).read()
for old, new in EDITS:
    if text.count(old) != 1:
        sys.exit(f"{sys.argv[1]} changed: expected once: {old!r}")
    text = text.replace(old, new)
open(sys.argv[2], "w").write(text)
