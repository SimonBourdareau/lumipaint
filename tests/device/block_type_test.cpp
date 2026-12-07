#include <juce_core/juce_core.h>
using namespace juce;
#include "littlefoot/roli_LittleFootRunner.h"
#include "littlefoot/roli_LittleFootCompiler.h"
#include <cstdio>

using namespace littlefoot;

static const char* const protos[] = {
#include "protos.inc"
};

static int blockType = 7;

/* What each number is, as the host library numbers them - and what an unexpected one
   should be called, since the point of the test is that those still work. */
static const char* typeName (int type)
{
    switch (type)
    {
        case 0:  return "unknown";
        case 1:  return "Lightpad";
        case 2:  return "Live";
        case 3:  return "Loop";
        case 4:  return "Dev Control";
        case 5:  return "Touch";
        case 6:  return "Seaboard";
        case 7:  return "LUMI Keys";
        case 8:  return "Lightpad Pro";
        case 9:  return "Airwave";
        case 10: return "ROLI Piano 49";
        default: return "something new";
    }
}

static int32 nStub (void*, const int32*) { return 0; }
static int32 nType (void*, const int32*) { return blockType; }
static int32 nConfig (void*, const int32* a) { return a[0] == 33 ? 100 : 0; }

static int32 nBlockId (void*, const int32*) { return 100; }
static int32 nOne (void*, const int32*) { return 1; }
static int32 nClampI (void*, const int32* a) { return a[2] < a[0] ? a[0] : (a[2] > a[1] ? a[1] : a[2]); }
static int redPixels = 0;
static int anyPixels = 0;
static int maxRed = 0;
static int32 nFillPixel (void*, const int32* a)
{
    ++anyPixels;

    const int red = (int) (((uint32) a[0] >> 16) & 255);

    if (red > maxRed) maxRed = red;
    if (red > 200) ++redPixels;

    return 0;
}

static int32 nMakeARGB (void*, const int32* a)
{
    return (int32) (((uint32) a[0] << 24) | ((uint32) (a[1] & 255) << 16)
                      | ((uint32) (a[2] & 255) << 8) | (uint32) (a[3] & 255));
}

using R = Runner<8192, 2048>;
static R* runner;

static void callNoArgs (const char* sig)
{
    auto c = R::FunctionExecutionContext (*runner, sig);
    auto e = c.run ([] { return false; });
    if (e != R::ErrorCode::ok) std::printf ("   !! %s -> %s\n", sig, R::getErrorDescription (e));
}

template <typename... A> static void call (const char* sig, A... args)
{
    auto c = R::FunctionExecutionContext (*runner, sig);
    c.setArguments (args...);
    auto e = c.run ([] { return false; });
    if (e != R::ErrorCode::ok) std::printf ("   !! %s -> %s\n", sig, R::getErrorDescription (e));
}

int main (int argc, char** argv)
{
    Compiler c;
    c.addNativeFunctions (protos);

    if (c.compile (File (argv[1]).loadFileAsString(), 512).failed())
    {
        std::printf ("compile failed\n");
        return 1;
    }

    const int total = (int) c.getCompiledProgram().getTotalSpaceNeeded();

    std::printf ("code %d + heap %d = %d of 7200 (%d spare)\n",
                 (int) c.compiledObjectCode.size(),
                 (int) c.getCompiledProgram().getHeapSizeBytes(), total, 7200 - total);

    if (total > 7200)
    {
        std::printf ("TOO BIG: a keyboard will refuse this program and keep the old one.\n");
        return 1;
    }

    static R rn;
    runner = &rn;

    Array<NativeFunction> fns;

    for (const char* const* p = protos; *p; ++p)
    {
        String n (*p);
        NativeFunction::ImplementationFunction fn = nStub;

        if (n == "getBlockTypeForID/ii") fn = nType;
        else if (n == "getLocalConfig/ii") fn = nConfig;
        else if (n == "getBlockIDForIndex/ii") fn = nBlockId;
        else if (n == "clamp/iiii") fn = nClampI;
        else if (n == "makeARGB/iiiii") fn = nMakeARGB;
        else if (n == "fillPixel/viii") fn = nFillPixel;
        else if (n == "getClusterWidth/i" || n == "getClusterHeight/i"
                  || n == "getNumBlocksInCurrentCluster/i") fn = nOne;

        fns.add (NativeFunction (*p, fn));
    }

    rn.setNativeFunctions (fns.begin(), fns.size(), nullptr);

    for (int i = 0; i < c.compiledObjectCode.size(); ++i)
        rn.setDataByte ((uint32) i, c.compiledObjectCode[i]);

    const int heapStart = c.compiledObjectCode.size();

    for (int type : { 7, 10, 0, 6, 11, 1, 8, 5 })
    {
        blockType = type;

        for (uint32 i = 0; i < 2120; ++i)
            rn.setHeapByte ((uint32) heapStart + i, 0);

        callNoArgs ("initialise/v");

        unsigned before = 0;

        for (uint32 i = 0; i < 2120; ++i)
            before = before * 31u + rn.getHeapByte (i);

        /* Red, full, on every note: poly aftertouch on channel 14 carries the red
           component of the note it names. */
        for (int note = 0; note < 128; ++note)
            call ("handleMIDI/viii", (int32) 0xad, (int32) note, (int32) 127);

        unsigned after = 0;

        for (uint32 i = 0; i < 2120; ++i)
            after = after * 31u + rn.getHeapByte (i);

        std::printf ("block type %2d (%-13s): colour messages %s\n", type,
                     typeName (type),
                     before == after ? "ignored" : "taken");
    }

    /*
        A packed run: four keys in one message. Checked by looking for the colours it
        should have written, since the note table lives in the program's heap.
    */
    {
        blockType = 7;
        callNoArgs ("initialise/v");

        const int base = 60;
        const int count = 4;
        const int colours[4] = { 0xF00, 0x0F0, 0x00F, 0xFFF };

        const int header = (0x4C54 << 16) | (base << 8) | count;
        const int second = (colours[0] << 12) | colours[1];
        const int third = (colours[2] << 12) | colours[3];

        call ("handleMessage/viii", (int32) header, (int32) second, (int32) third);

        int found = 0;

        for (int k = 0; k < count; ++k)
        {
            const uint32 want = 0xff000000u
                              | ((uint32) (((colours[k] >> 8) & 0xf) * 17) << 16)
                              | ((uint32) (((colours[k] >> 4) & 0xf) * 17) << 8)
                              | (uint32) ((colours[k] & 0xf) * 17);

            bool seen = false;

            for (uint32 i = 0; i + 3 < 2120 && ! seen; ++i)
            {
                const uint32 value = (uint32) rn.getHeapByte (i)
                                   | ((uint32) rn.getHeapByte (i + 1) << 8)
                                   | ((uint32) rn.getHeapByte (i + 2) << 16)
                                   | ((uint32) rn.getHeapByte (i + 3) << 24);

                if (value == want)
                    seen = true;
            }

            if (seen)
                ++found;
            else
                std::printf ("   key %d (%06X) not written\n", base + k, want & 0xffffff);
        }

        std::printf ("a packed run of four keys wrote %d of them\n", found);
    }

    return 0;
}
