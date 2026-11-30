// C wrapper around ymfm's YMF262 (OPL3).  The only C++ file of abc-sdl.
#include "opl.h"

#include "ymfm_opl.h"

#include <new>

namespace {

class NullInterface : public ymfm::ymfm_interface {
};

int16_t clamp16(int32_t v)
{
    return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

} // namespace

struct Opl {
    NullInterface intf;
    ymfm::ymf262 chip;
    Opl() : chip(intf) {}
};

extern "C" {

Opl *opl_create(void)
{
    Opl *o = new (std::nothrow) Opl();
    if (o)
        opl_reset(o);
    return o;
}

void opl_destroy(Opl *o)
{
    delete o;
}

void opl_reset(Opl *o)
{
    o->chip.reset();
    // OPL3 mode (NEW = 1) so the stereo output bits of 0xC0-0xC8 work.
    opl_write(o, 1, 0x05, 0x01);
}

void opl_write(Opl *o, int bank, uint8_t reg, uint8_t value)
{
    if (bank)
        o->chip.write_address_hi(reg);
    else
        o->chip.write_address(reg);
    o->chip.write_data(value);
}

void opl_generate(Opl *o, int16_t *out, int frames)
{
    ymfm::ymf262::output_data data;
    for (int i = 0; i < frames; i++) {
        o->chip.generate(&data, 1);
        // Outputs A and B are the left and right channels.
        out[2 * i] = clamp16(data.data[0]);
        out[2 * i + 1] = clamp16(data.data[1]);
    }
}

} // extern "C"
