#pragma once
// Mesures (pas un test de CI) : temps de calcul du son par bloc, et charge du processeur fenêtre ouverte.
//   lhtest --perf-test [--perf-seconds 4]
#include <iostream>
#if ! JUCE_WINDOWS
 #include <sys/resource.h>
#endif
#if JUCE_MAC
 #include <CoreGraphics/CoreGraphics.h>
 #include <dlfcn.h>
#endif
#include "MixTest.h"
#include "../Source/PluginEditor.h"

namespace perftest
{
inline double cpuSeconds()
{
   #if ! JUCE_WINDOWS
    rusage u {};
    getrusage (RUSAGE_SELF, &u);
    return (double) (u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double) (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1.0e-6;
   #else
    return 0.0;
   #endif
}

// Notre fenêtre telle que macOS l'affiche vraiment (LH_SCREEN_SNAPSHOT=fichier.png) : vérifie le moteur de rendu
inline void screenShot (const juce::String& suffix)
{
   #if JUCE_MAC
    const auto path = juce::SystemStats::getEnvironmentVariable ("LH_SCREEN_SNAPSHOT", {});
    if (path.isEmpty()) return;
    using Fn = CGImageRef (*) (CGRect, uint32_t, uint32_t, uint32_t);
    auto* create = (Fn) dlsym (RTLD_DEFAULT, "CGWindowListCreateImage");
    auto* list = CGWindowListCopyWindowInfo (kCGWindowListOptionAll, kCGNullWindowID);
    uint32_t window = 0;
    for (CFIndex i = 0; list != nullptr && i < CFArrayGetCount (list); ++i)
    {
        auto d = (CFDictionaryRef) CFArrayGetValueAtIndex (list, i);
        int pid = 0, num = 0;
        CFNumberGetValue ((CFNumberRef) CFDictionaryGetValue (d, kCGWindowOwnerPID), kCFNumberIntType, &pid);
        CFNumberGetValue ((CFNumberRef) CFDictionaryGetValue (d, kCGWindowNumber), kCFNumberIntType, &num);
        CGRect b;
        CGRectMakeWithDictionaryRepresentation ((CFDictionaryRef) CFDictionaryGetValue (d, kCGWindowBounds), &b);
        if (pid == (int) getpid() && b.size.width > 800) window = (uint32_t) num;
    }
    if (list != nullptr) CFRelease (list);
    auto img = create != nullptr && window != 0 ? create (CGRectNull, 8, window, 1 | 8) : nullptr;
    if (img == nullptr) { std::cout << "pas de capture" << std::endl; return; }
    juce::Image out (juce::Image::ARGB, (int) CGImageGetWidth (img), (int) CGImageGetHeight (img), true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData bd (out, juce::Image::BitmapData::readWrite);
        auto* space = CGColorSpaceCreateDeviceRGB();
        auto ctx = CGBitmapContextCreate (bd.data, (size_t) bd.width, (size_t) bd.height, 8, (size_t) bd.lineStride, space,
                                          (uint32_t) kCGImageAlphaPremultipliedFirst | (uint32_t) kCGBitmapByteOrder32Little);
        CGContextDrawImage (ctx, CGRectMake (0, 0, bd.width, bd.height), img);
        CGContextRelease (ctx);
        CGColorSpaceRelease (space);
    }
    CGImageRelease (img);
    juce::File f (path.upToLastOccurrenceOf (".png", false, true) + suffix + ".png");
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (out, os);
   #else
    juce::ignoreUnused (suffix);
   #endif
}

// Le thread audio de FL : un bloc de 512 toutes les 11,6 ms
struct AudioThread : juce::Thread
{
    AudioThread (LocalHeartProcessor& pr, int bl) : juce::Thread ("son"), p (pr), block (bl) { startThread (Priority::highest); }
    ~AudioThread() override { stopThread (2000); }
    void run() override
    {
        juce::AudioBuffer<float> b (2, block);
        juce::MidiBuffer m;
        double next = juce::Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            const double a = juce::Time::getMillisecondCounterHiRes();
            p.processBlock (b, m);
            const double d = juce::Time::getMillisecondCounterHiRes() - a;
            total = total.load() + d;
            worst = juce::jmax (worst.load(), d);
            ++blocks;
            next += block * 1000.0 / 48000.0;
            if (const double w = next - juce::Time::getMillisecondCounterHiRes(); w > 0.5) juce::Thread::sleep ((int) w);
        }
    }
    void reset() { total = 0.0; worst = 0.0; blocks = 0; }
    LocalHeartProcessor& p;
    int block;
    std::atomic<double> total { 0.0 }, worst { 0.0 };
    std::atomic<int> blocks { 0 };
};

inline int run (double secs, const std::function<void()>& pumpOnce)
{
    auto r = std::make_unique<mixtest::Rig>();
    r->head.playing = false;
    auto& p = r->lh;
    auto& s = p.getSession();
    // Un morceau : 12 pistes, 8 patterns, 64 clips, 2000 notes
    std::vector<juce::String> pats { lh::defaultPattern };
    for (int i = 1; i < 8; ++i) pats.push_back (s.addPattern());
    juce::Random rnd (3);
    for (int t = 0; t < 12; ++t)
    {
        p.openTrack ("Piste " + juce::String (t + 1));
        for (auto& pt : pats)
        {
            s.setCurrentPattern (pt);
            for (int k = 0; k < 20; ++k) r->note (48 + rnd.nextInt (36), k * 0.75, 0.5);
        }
    }
    for (int i = 0; i < 64; ++i)
    {
        lh::Clip c;
        c.id = s.newId(); c.pat = pats[(size_t) (i % 8)]; c.lane = i % 8; c.start = (i / 8) * 16.0; c.len = 16.0;
        p.setClip (c);
    }
    s.setSongMode (true);
    auto pump = [&] (double ms) { const auto t0 = juce::Time::getMillisecondCounterHiRes(); while (juce::Time::getMillisecondCounterHiRes() - t0 < ms) pumpOnce(); };
    auto edp = std::unique_ptr<juce::AudioProcessorEditor> (p.createEditorIfNeeded());
    auto* ed = dynamic_cast<LocalHeartEditor*> (edp.get());
    ed->setSize (1500, 900);
    ed->addToDesktop (0);
    ed->setVisible (true);
    ed->showWindow ("mixer");
    pump (1500);
    AudioThread au (p, 512);
    auto measure = [&] (const juce::String& what)
    {
        pump (400);
        au.reset();
        const double c0 = cpuSeconds(), t0 = juce::Time::getMillisecondCounterHiRes();
        pump (secs * 1000.0);
        const double dt = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001, dc = cpuSeconds() - c0;
        std::cout << what.paddedRight (' ', 40) << " processeur " << juce::String (dc / dt * 100.0, 1).paddedLeft (' ', 6) << " %   son : "
                  << juce::String (au.total.load() / juce::jmax (1, au.blocks.load()) * 1000.0, 0) << " us / bloc (pire "
                  << juce::String (au.worst.load() * 1000.0, 0) << ")" << std::endl;
    };
    measure ("fenetre ouverte, a l'arret");
    p.play();
    measure ("fenetre ouverte, lecture (12 pistes)");
    screenShot ("-lecture");
    ed->showWindow ("piano");
    measure ("piano roll devant, lecture");
    screenShot ("-piano");
    p.stop();
    ed->setVisible (false);
    ed->removeFromDesktop();
    p.editorBeingDeleted (edp.get());
    edp.reset();
    measure ("fenetre fermee, a l'arret");
    p.play();
    measure ("fenetre fermee, lecture");
    p.stop();
    return 0;
}
}
