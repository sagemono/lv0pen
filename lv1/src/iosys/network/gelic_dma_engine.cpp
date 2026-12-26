#include "gelic.h"

gelic_dma_engine::~gelic_dma_engine()
{
    stop();
}

gelic_dma_engine::gelic_dma_engine()
    : m_halted(false)
{
    gelic_reg(0xE04) = 0;
    gelic_reg(0x10) |= 0x01800000;
}
