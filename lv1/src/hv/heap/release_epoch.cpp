#include "ref.h"

release_epoch *g_release_epochs;

release_epoch::release_epoch()
{
    m_state = 0;
    m_entered = m_oldest = 0x7FFFFFFFFFFFFFFFL;
    m_next = g_release_epochs;
    g_release_epochs = this;
}
