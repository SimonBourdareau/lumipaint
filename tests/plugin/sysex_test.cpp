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

    /*
        The packet this plugin builds for a program event, against the one ROLI's own
        builder produces for the same three values - worked out from their sources and
        written here as bytes, since their builder needs JUCE to run.
    */
    {
        std::vector<unsigned char> sent;
        plugin.link.setPacketSink ([&sent] (const unsigned char *data, size_t size)
        {
            sent.assign (data, data + size);
        });

        plugin.link.sendProgramEvent (58, 0x4C51, 7, 0);
        plugin.link.setPacketSink (nullptr);

        std::printf ("program event packet:");

        for (unsigned char b : sent)
            std::printf (" %02X", b);

        std::printf ("\n");

        /* Framing, then the index with bit 6 clear, then 7-bit values low bits first:
           message type 3, and three 32-bit values. */
        const std::vector<unsigned char> expected {
            0xf0, 0x00, 0x21, 0x10, 0x77, 0x3a,
            0x03, 0x51, 0x18, 0x01, 0x00, 0x70, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x56, 0xf7
        };

        bool same = sent.size() == expected.size();

        for (size_t i = 0; same && i < sent.size(); ++i)
            if (sent[i] != expected[i])
                same = false;

        std::printf ("matches what ROLI's own builder would send:  %s\n", same ? "yes" : "no");

        if (! same)
            ok = false;
    }

    /* A keyboard's reply, as it would arrive: a program event the other way. */
    {
        auto build = [] (int first, int second, int third)
        {
            std::vector<unsigned char> packet { 0xf0, 0x00, 0x21, 0x10, 0x77, 0x7a };
            unsigned char current = 0;
            int used = 0;

            auto write = [&] (uint32_t value, int count)
            {
                while (count > 0)
                {
                    const int room = 7 - used;
                    const int take = count < room ? count : room;

                    current = (unsigned char) (current | ((value & ((1u << take) - 1u)) << used));
                    value >>= take;
                    used += take;
                    count -= take;

                    if (used == 7)
                    {
                        packet.push_back (current);
                        current = 0;
                        used = 0;
                    }
                }
            };

            write (0, 32);
            write (0x28, 7);
            write ((uint32_t) first, 32);
            write ((uint32_t) second, 32);
            write ((uint32_t) third, 32);

            if (used != 0)
                packet.push_back (current);

            unsigned char checksum = (unsigned char) (packet.size() - 6);

            for (size_t i = 6; i < packet.size(); ++i)
                checksum = (unsigned char) (checksum + (checksum * 2 + packet[i]));

            packet.push_back ((unsigned char) (checksum & 0x7f));
            packet.push_back (0xf7);

            return packet;
        };

        const int before = plugin.link.programRepliesSeen();
        const auto reply = build (0x4C52, 7, 1);
        plugin.link.readDeviceSysex (reply.data(), reply.size());

        std::printf ("a keyboard's reply counted: %s, from position %d\n",
                     plugin.link.programRepliesSeen() == before + 1 ? "yes" : "no",
                     plugin.link.lastProgramReply() & 15);

        if (plugin.link.programRepliesSeen() != before + 1 || (plugin.link.lastProgramReply() & 15) != 1)
            ok = false;
    }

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

        /* And a keyboard that has said nothing yet gets everything. */
        LumiPaint fresh;

        fresh.link.setClusterWidth (1);

        std::printf ("before a keyboard reports, it sends %d to %d\n",
                     fresh.link.sendRangeLow(), fresh.link.sendRangeHigh());

        if (fresh.link.sendRangeLow() != 0 || fresh.link.sendRangeHigh() != 127)
            ok = false;
    }

    /*
        A packed run: four keys in one message, and the packet decoded the way the device
        program reads it.
    */
    {
        LumiPaint packed;

        packed.link.setClusterWidth (1);
        packed.link.setWindowBase (60);
        packed.link.setBlockRange (0, 60);
        packed.link.packedColours.store (1, std::memory_order_relaxed);

        /* The unit that shows note 60, as the topology reported it. */
        const auto topology = fromHex (kTopologyAndNames);
        packed.link.readDeviceSysex (topology.data(), topology.size());

        std::vector<unsigned char> sent;
        packed.link.setPacketSink ([&sent] (const unsigned char *data, size_t size)
        {
            sent.assign (data, data + size);
        });

        packed.link.setColour (60, 0xff0000);
        packed.link.setColour (61, 0x00ff00);
        packed.link.setColour (62, 0x0000ff);
        packed.link.setColour (63, 0xffffff);

        const int took = packed.link.sendColourRun (60, 4);
        packed.link.setPacketSink (nullptr);

        std::printf ("four keys in %zu bytes, one message, covering %d keys\n", sent.size(), took);

        if (took != 4 || sent.size() > 32 || sent.empty())
            ok = false;

        /* Read it back the way the device does. */
        size_t atByte = 6;
        int atBit = 0;

        auto read = [&] (int wanted)
        {
            uint32_t value = 0;
            int shift = 0;

            while (wanted > 0 && atByte < sent.size())
            {
                const uint32_t current = (uint32_t) (sent[atByte] >> atBit);
                const int available = 7 - atBit;

                if (available > wanted)
                {
                    value |= (current & ((1u << wanted) - 1u)) << shift;
                    atBit += wanted;
                    break;
                }

                value |= current << shift;
                wanted -= available;
                shift += available;
                atBit = 0;
                ++atByte;
            }

            return (int) value;
        };

        const int type = read (7);
        const int header = read (32);
        const int second = read (32);
        const int third = read (32);

        const int base = (header >> 8) & 0xff;
        const int count = header & 0xff;
        const int tag = (header >> 16) & 0xffff;

        /* What the device program will make of the two payload values. */
        const int first = (second >> 12) & 0xfff;
        const int secondKey = second & 0xfff;
        const int thirdKey = (third >> 12) & 0xfff;
        const int fourthKey = third & 0xfff;

        std::printf ("decoded: message type %d, tag %04X, from key %d, %d keys\n",
                     type, tag, base, count);
        std::printf ("         colours %03X %03X %03X %03X\n",
                     first, secondKey, thirdKey, fourthKey);

        /*
            Red was asked for, so the first key's red nibble is the largest of its three.
            Not that the others are nought: what reaches a key is composited, and the
            resting colour of the keyboard shows through.
        */
        const int r = (first >> 8) & 0xf;
        const int g = (first >> 4) & 0xf;
        const int b = first & 0xf;
        const bool redIsRed = r > g && r > b;

        if (type != 3 || tag != 0x4C54 || base != 60 || count != 4 || ! redIsRed)
            ok = false;
    }

    /*
        The case that silenced the keyboard: packed switched on before anything is known
        about which unit shows what. Nothing may be lost - the old route has to carry it.
    */
    {
        LumiPaint blind;

        blind.link.packedColours.store (1, std::memory_order_relaxed);

        std::vector<unsigned char> sent;
        blind.link.setPacketSink ([&sent] (const unsigned char *data, size_t size)
        {
            sent.assign (data, data + size);
        });

        const int took = blind.link.sendColourRun (60, 4);
        blind.link.setPacketSink (nullptr);

        std::printf ("with no keyboard known, a packed run takes %d keys and sends %zu bytes\n",
                     took, sent.size());

        if (took != 0 || ! sent.empty())
            ok = false;

        /* And with one keyboard announced, it addresses that one whatever the ranges say. */
        LumiPaint single;
        const auto topology = fromHex (kTopologyAndNames);

        single.link.readDeviceSysex (topology.data(), topology.size());
        single.link.packedColours.store (1, std::memory_order_relaxed);

        std::printf ("with one keyboard announced, it addresses unit %d\n",
                     single.link.unitShowing (60));

        if (single.link.unitShowing (60) < 0)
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
