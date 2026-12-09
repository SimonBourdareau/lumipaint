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
    /*
        The order the hardware showed: the keyboard whose name ends T0OV is the left of the
        pair, and 4JI4 the right. Pinned rather than accepted either way round, since the
        two being swapped is exactly the fault this checks for.
    */
    if (! (one == "T0OV" && two == "4JI4"))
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

    /*
        The send range: what the keyboard can show, and never nothing.
    */
    {
        LumiLink &link = plugin.link;

        link.setClusterWidth (1);
        link.setWindowBase (60);

        const int low = link.sendRangeLow();
        const int high = link.sendRangeHigh();

        std::printf ("one keyboard from note 60 sends notes %d to %d\n", low, high);

        if (low != 60 || high != 83)
            ok = false;

        link.setClusterWidth (2);

        std::printf ("two keyboards send notes %d to %d\n",
                     link.sendRangeLow(), link.sendRangeHigh());

        if (link.sendRangeHigh() - link.sendRangeLow() + 1 != 48)
            ok = false;

        /*
            Two keyboards that are not next to each other in notes: each shows its own two
            octaves and the gap between them belongs to neither.
        */
        link.setClusterWidth (2);
        link.setBlockRange (0, 36);
        link.setBlockRange (1, 96);

        const bool lowKey = link.sendsNote (40);
        const bool gapKey = link.sendsNote (70);
        const bool highKey = link.sendsNote (100);

        std::printf ("keyboards at 36 and 96: note 40 %s, note 70 %s, note 100 %s\n",
                     lowKey ? "sent" : "skipped", gapKey ? "sent" : "skipped",
                     highKey ? "sent" : "skipped");

        if (! lowKey || gapKey || ! highKey)
            ok = false;

        /*
            A 49-key ROLI Piano.

            The window used to be twenty-four keys per block whatever was plugged in,
            which on a Piano starting at C2 covered its bottom two octaves and skipped
            every key above them. The keyboard reports its own key count now, so the
            top of the keybed has to be sent, and a chained pair has to span ninety-eight
            keys rather than forty-eight.
        */
        {
            LumiPaint piano;

            piano.link.setBlockKeys (49);
            piano.link.setClusterWidth (1);
            piano.link.setWindowBase (36);

            std::printf ("one ROLI Piano from note 36 sends notes %d to %d\n",
                         piano.link.sendRangeLow(), piano.link.sendRangeHigh());

            if (piano.link.sendRangeLow() != 36 || piano.link.sendRangeHigh() != 84)
                ok = false;

            const bool topKey = piano.link.sendsNote (84);
            const bool pastTop = piano.link.sendsNote (85);

            std::printf ("its top key %s, the key past it %s\n",
                         topKey ? "sent" : "skipped", pastTop ? "sent" : "skipped");

            if (! topKey || pastTop)
                ok = false;

            /* Two of them from C2 reach past the top of MIDI, so the window is the
               rest of the range rather than ninety-eight keys. */
            piano.link.setClusterWidth (2);

            std::printf ("two ROLI Pianos from note 36 send notes %d to %d\n",
                         piano.link.sendRangeLow(), piano.link.sendRangeHigh());

            if (piano.link.sendRangeLow() != 36 || piano.link.sendRangeHigh() != 127
                || ! piano.link.sendsNote (120))
                ok = false;
        }

        /*
            A keyboard reporting after the window was already built on the old
            assumption. Arriving in that order is the ordinary case - the width and the
            base are sent before the key count on the first pass - so the count has to
            widen a window that has already been computed, not only feed the next one.
        */
        {
            LumiPaint late;

            late.link.setClusterWidth (1);
            late.link.setWindowBase (36);
            late.link.setBlockKeys (49);

            std::printf ("key count arriving last still reaches note %d\n",
                         late.link.sendRangeHigh());

            if (late.link.sendRangeHigh() != 84 || ! late.link.sendsNote (84))
                ok = false;
        }

        /* And a keyboard that has said nothing yet gets everything. */
        LumiPaint fresh;

        fresh.link.setClusterWidth (1);

        std::printf ("before a keyboard reports, it sends %d to %d\n",
                     fresh.link.sendRangeLow(), fresh.link.sendRangeHigh());

        if (fresh.link.sendRangeLow() != 0 || fresh.link.sendRangeHigh() != 127)
            ok = false;
    }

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
