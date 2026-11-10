#include "lumipaint.h"
#include "keybed_capture.h"

#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

using namespace lumipaint;

namespace
{

std::vector<unsigned char> fromHex (const std::string &text)
{
    std::vector<unsigned char> bytes;
    std::istringstream stream (text);
    std::string token;

    while (stream >> token)
        bytes.push_back ((unsigned char) std::stoi (token, nullptr, 16));

    return bytes;
}

/*
    Captured from a pair of chained Piano Ms on firmware 1.3.9 - the packets the keyboards
    send unprompted, as they appeared in a MIDI monitor.
*/
const char *kTopologyAndNames =
    "F0 00 21 10 77 7A 00 00 00 00 10 10 40 20 00 66 25 61 63 6C 69 1A 2C 1A 23 2B 22 1A 65 "
    "24 1A 5D 1F 73 52 70 14 6C 0C 16 2D 30 55 2D 0C 15 6C 53 15 29 28 07 10 1D 06 3A 06 31 "
    "2E 33 2E 39 00 06 24 06 31 2E 33 2E 39 00 07 3A 15 4C 55 4D 49 20 4B 65 79 73 20 42 6C "
    "6F 63 6B 20 34 4A 49 34 00 07 24 01 00 50 F7";

/* The same chain seen from the other keyboard, which names neither of them. */
const char *kTopologyOnly =
    "F0 00 21 10 77 64 00 00 00 00 10 10 40 20 00 66 25 61 29 58 19 2C 5A 60 2A 5B 18 2A 58 "
    "27 2B 52 10 73 52 70 31 76 34 0D 16 4D 51 15 11 4D 32 12 4D 6E 2F 17 10 1D 06 24 06 31 "
    "2E 33 2E 39 00 06 3A 01 00 07 24 01 00 07 3A 01 00 18 F7";

/* An acknowledgement, which carries nothing about any unit and must change nothing. */
const char *kPacketAck = "F0 00 21 10 77 7A 00 00 00 00 20 60 0D 1A F7";

}

int main()
{
    LumiPaint plugin;

    bool ok = true;

    const auto first = fromHex (kTopologyAndNames);
    plugin.link.readDeviceSysex (first.data(), first.size());

    const std::string one = plugin.link.unitLabel (0);
    const std::string two = plugin.link.unitLabel (1);

    std::printf ("after the keyboards announce themselves: block 1 \"%s\", block 2 \"%s\"\n",
                 one.c_str(), two.c_str());

    /* 4JI4 is the tail of the one that gave a name; T0OV the tail of the other's serial,
       since it gave none. */
    if (! ((one == "4JI4" && two == "T0OV") || (one == "T0OV" && two == "4JI4")))
        ok = false;

    const auto second = fromHex (kTopologyOnly);
    plugin.link.readDeviceSysex (second.data(), second.size());

    std::printf ("after the other keyboard's packet:      block 1 \"%s\", block 2 \"%s\"\n",
                 plugin.link.unitLabel (0).c_str(), plugin.link.unitLabel (1).c_str());

    const auto ack = fromHex (kPacketAck);
    const std::string beforeAck = plugin.link.unitLabel (0);
    plugin.link.readDeviceSysex (ack.data(), ack.size());

    std::printf ("an acknowledgement leaves them alone:   %s\n",
                 plugin.link.unitLabel (0) == beforeAck ? "yes" : "no");

    if (plugin.link.unitLabel (0) != beforeAck)
        ok = false;

    /* Nothing that is not one of these packets may be read as one. */
    const unsigned char rubbish[] = { 0xf0, 0x00, 0x21, 0x10, 0x77, 0x7a, 0xff, 0xff, 0xf7 };
    plugin.link.readDeviceSysex (rubbish, sizeof (rubbish));

    const unsigned char notRoli[] = { 0xf0, 0x7e, 0x00, 0x06, 0x01, 0xf7 };
    plugin.link.readDeviceSysex (notRoli, sizeof (notRoli));

    std::printf ("rubbish and another maker's sysex:      %s\n",
                 plugin.link.unitLabel (0) == beforeAck ? "ignored" : "CHANGED SOMETHING");

    if (plugin.link.unitLabel (0) != beforeAck)
        ok = false;

    return ok ? 0 : 1;
}

/*
    The editor and the keybed capture are a window and a screen away from anything this
    tests, so they are stubbed rather than built: what is under test is the reading of a
    keyboard's own announcements.
*/
namespace lumipaint
{
    const clap_plugin_gui_t s_gui = {};
    void guiShutdown (const clap_plugin *) {}
    bool guiCreate (LumiPaint *) { return false; }
    void guiDestroy (LumiPaint *) {}

    KeybedCapture::KeybedCapture() {}
    void KeybedCapture::discardPixels() {}
    bool KeybedCapture::refresh (LumiLink &, int) { return false; }
    bool KeybedCapture::refindWindow() { return false; }
}
