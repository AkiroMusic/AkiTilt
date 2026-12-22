// GUI-level tests: instantiate the real editor, drive its layout and rasterise
// it. The DSP and processor suites compile the editor but never construct it,
// so layout regressions (the v2.0.x symptom: child controls kept their nominal
// font/inner spacing while the window was scaled) could not fail CI. These
// cases open the editor at the default, minimum and maximum sizes the resizer
// and host allow, verify every control lands inside its card, check that the
// scale transform covers the whole tree, and prove interaction still maps onto
// the painted controls at a non-unit scale.

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#if JUCE_MSVC
 #pragma warning (push)
 #pragma warning (disable : 4996) // std::getenv is fine for a test-only dump switch
#endif

#include <juce_gui_basics/juce_gui_basics.h>

int runGuiTests();

namespace
{
using aki::ui::AkiTiltAudioProcessorEditor;
using aki::ui::DesignSpaceCanvas;

int failures = 0;

void expect (bool condition, const char* description)
{
    std::printf ("%s %s\n", condition ? "[PASS]" : "[FAIL]", description);
    if (! condition)
        ++failures;
}

// Every control the editor places in design space, with the card it belongs
// to. The cards are painted by the editor's background at fixed design
// coordinates; a control that lands outside its card is a layout bug the eye
// would read as "the UI is broken".
struct CardRegion
{
    const char* name;
    float x, y, w, h;
};

const CardRegion headerCard   { "header card",   18.0f,  14.0f, 744.0f,  58.0f };
const CardRegion rightCard    { "right card",   518.0f,  82.0f, 244.0f, 300.0f };
const CardRegion bottomCard   { "bottom card",   18.0f, 394.0f, 744.0f,  96.0f };
const CardRegion padPanel     { "pad panel",     18.0f,  82.0f, 490.0f, 300.0f };

const char* const controlIDs[] = {
    "xyPad", "presetBar", "limiter", "power", "autoFormant", "lockX", "lockY",
    "fftSize", "inMeter", "outMeter", "status",
    "formantShift.slider", "pitchShift.slider", "bands.slider", "tilt.slider",
    "dryWet.slider", "width.slider", "airAmount.slider", "airTone.slider",
    "outputGain.slider"
};

bool insideCard (juce::Rectangle<int> bounds, const CardRegion& card)
{
    // One design pixel of slack: the layout rounds to whole pixels and the
    // card border is a hairline.
    const juce::Rectangle<float> expanded (card.x - 1.0f, card.y - 1.0f,
                                           card.w + 2.0f, card.h + 2.0f);
    return expanded.contains (bounds.toFloat());
}

// Recursive lookup: knob readouts/sliders are nested one level below the
// composite, so findChildWithID on the canvas alone is not enough.
juce::Component* findByID (juce::Component& root, const juce::String& id)
{
    if (auto* direct = root.findChildWithID (id))
        return direct;
    for (int i = 0; i < root.getNumChildComponents(); ++i)
        if (auto* found = findByID (*root.getChildComponent (i), id))
            return found;
    return nullptr;
}

// Design-space bounds of a control. Controls may be nested (a knob's slider
// lives inside the knob composite), so the bounds have to be mapped through
// getLocalArea() rather than read from getBounds(), which is parent-relative.
juce::Rectangle<float> designBoundsOf (juce::Component& control, juce::Component& canvas)
{
    return canvas.getLocalArea (&control, control.getLocalBounds()).toFloat();
}

// Rasterise the whole editor offscreen and count how much of the canvas the
// Rasterise the whole editor offscreen and measure that real content was
// drawn. A tree that fails to paint (a transform that eats the content, a
// zero-size child set) comes out as a flat fill; a working panel has both many
// distinct shades and strong local contrast (text, card borders, knob arcs).
struct RasterStats
{
    bool painted = false;
    int distinctShades = 0;
    float edgeRatio = 0.0f;   // share of sampled pixels differing from their right neighbour
};

RasterStats rasterise (juce::Component& editor, int width, int height)
{
    RasterStats stats;
    if (width <= 0 || height <= 0)
        return stats;

    juce::Image image (juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g (image);
        editor.paintEntireComponent (g, true);
    }

    if (! image.isValid())
        return stats;
    stats.painted = true;

    juce::SortedSet<int> shades;
    int samples = 0, edges = 0;
    const int stepX = juce::jmax (1, width / 96);
    const int stepY = juce::jmax (1, height / 96);
    for (int y = 2; y < height - 2; y += stepY)
    {
        for (int x = 2; x < width - 2 - stepX; x += stepX)
        {
            const auto a = image.getPixelAt (x, y);
            const auto b = image.getPixelAt (x + stepX, y);
            // 5-bit quantisation so anti-aliasing jitter does not count.
            shades.add (((int) (a.getRed()   & 0xf8) << 16)
                      | ((int) (a.getGreen() & 0xf8) << 8)
                      |  (int) (a.getBlue()  & 0xf8));
            const int dr = std::abs ((int) a.getRed()   - (int) b.getRed());
            const int dg = std::abs ((int) a.getGreen() - (int) b.getGreen());
            const int db = std::abs ((int) a.getBlue()  - (int) b.getBlue());
            if (dr + dg + db > 24)
                ++edges;
            ++samples;
        }
    }
    stats.distinctShades = shades.size();
    stats.edgeRatio = samples > 0 ? (float) edges / (float) samples : 0.0f;
    return stats;
}

// Opens the editor at one of the three sizes the resizer allows and returns the
// failures for that size.
int checkLayoutAtSize (int width, int height, const char* sizeName)
{
    AkiTiltAudioProcessor processor;
    processor.prepareToPlay (48000.0, 480);

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    if (editor == nullptr)
    {
        std::printf ("[FAIL] editor was created for %s\n", sizeName);
        return 1;
    }

    int local = 0;
    auto fail = [&local] (const juce::String& message)
    {
        std::printf ("[FAIL] %s\n", message.toRawUTF8());
        ++local;
    };

    editor->setSize (width, height);
    expect (editor->getWidth() == width && editor->getHeight() == height,
            (juce::String ("editor accepts the ") + sizeName + " size").toRawUTF8());

    auto* canvas = dynamic_cast<DesignSpaceCanvas*> (editor->getChildComponent (0));
    if (canvas == nullptr)
    {
        fail ("editor's first child is the design-space canvas");
        return local + 1;
    }

    // The editor's own children are the canvas plus (when the editor is on the
    // desktop) JUCE's resizer corner. Anything else means a control escaped the
    // canvas and would no longer follow the window scale.
    int strayChildren = 0;
    for (int i = 0; i < editor->getNumChildComponents(); ++i)
    {
        auto* child = editor->getChildComponent (i);
        const bool juceOwned = dynamic_cast<juce::ResizableCornerComponent*> (child) != nullptr
                            || dynamic_cast<juce::TooltipWindow*> (child) != nullptr;
        if (child != canvas && ! juceOwned)
        {
            std::printf ("      (stray editor child: '%s')\n", child->getComponentID().toRawUTF8());
            ++strayChildren;
        }
    }
    if (strayChildren != 0)
        fail ("the canvas is the editor's only content child (single scale transform)");

    // The canvas carries the design-space transform and must cover the whole
    // window once that transform is applied — if it is smaller, painting is
    // clipped and the panel loses its right/bottom edge at scales below 1.
    const juce::Rectangle<float> canvasInWindow =
        canvas->getBounds().toFloat().transformedBy (canvas->getTransform());
    const juce::Rectangle<float> windowBounds (editor->getLocalBounds().toFloat());
    if (! canvasInWindow.contains (windowBounds.getIntersection (canvasInWindow)))
        fail ("canvas covers the window through its transform");
    if (canvasInWindow.getWidth() < (float) width - 1.5f
        || canvasInWindow.getHeight() < (float) height - 1.5f)
        fail (juce::String ("canvas covers the ") + sizeName + " window (transformed size "
              + juce::String (canvasInWindow.getWidth(), 1) + "x"
              + juce::String (canvasInWindow.getHeight(), 1) + ")");

    const float expectedScale = (float) width / DesignSpaceCanvas::designWidth;
    const float actualScale = canvas->scale();
    if (std::abs (actualScale - expectedScale) > 1.0e-4f)
        fail (juce::String ("canvas scale is ")
              + juce::String (expectedScale, 4) + " (got " + juce::String (actualScale, 4) + ")");

    const auto transform = canvas->getTransform();
    if (std::abs (transform.mat00 - expectedScale) > 1.0e-4f
        || std::abs (transform.mat11 - expectedScale) > 1.0e-4f
        || std::abs (transform.mat01) > 1.0e-6f
        || std::abs (transform.mat10) > 1.0e-6f)
        fail ("canvas transform is a pure uniform scale");

    // The editor itself must keep the identity transform: AudioProcessorEditor
    // asserts the editor's transform stays the host's, so scaling has to live
    // on the canvas.
    if (! editor->getTransform().isIdentity())
        fail ("editor keeps the identity transform (host scaling stays untouched)");

    // Children stay in design space: whatever the window size, the layout
    // numbers must not change.
    if (canvas->getChildComponent (0) == nullptr)
        fail ("canvas has children");

    struct Expectation
    {
        const char* id;
        const CardRegion& card;
    };
    const Expectation expectations[] = {
        { "xyPad",              padPanel   },
        { "presetBar",          headerCard },
        { "power",              headerCard },
        { "limiter",            rightCard  },
        { "fftSize",            rightCard  },
        { "inMeter",            rightCard  },
        { "outMeter",           rightCard  },
        { "status",             rightCard  },
        { "width.slider",       rightCard  },
        { "airAmount.slider",   rightCard  },
        { "airTone.slider",     rightCard  },
        { "outputGain.slider",  rightCard  },
        { "formantShift.slider", bottomCard },
        { "pitchShift.slider",   bottomCard },
        { "bands.slider",        bottomCard },
        { "tilt.slider",         bottomCard },
        { "dryWet.slider",       bottomCard },
    };

    int missing = 0, outside = 0;
    for (const auto& e : expectations)
    {
        auto* child = findByID (*canvas, e.id);
        if (child == nullptr)
        {
            fail (juce::String ("control '") + e.id + "' exists in the canvas");
            ++missing;
            continue;
        }
        const auto designBounds = designBoundsOf (*child, *canvas);
        if (! insideCard (designBounds.toNearestInt(), e.card))
        {
            fail (juce::String ("control '") + e.id + "' stays inside the " + e.card.name
                  + " at " + sizeName);
            ++outside;
        }
    }
    if (missing == 0 && outside == 0)
        std::printf ("[PASS] all %d controls sit inside their cards at %s\n",
                     (int) (sizeof (expectations) / sizeof (expectations[0])), sizeName);

    // Design-space layout must be identical at every window size — that is the
    // whole point of the canvas.
    if (auto* pad = findByID (*canvas, "xyPad"))
    {
        const auto padDesign = designBoundsOf (*pad, *canvas);
        if (std::abs (padDesign.getWidth() - 490.0f) > 1.0f
            || std::abs (padDesign.getHeight() - 300.0f) > 1.0f)
            fail (juce::String ("the XY pad keeps its 490x300 design footprint at ") + sizeName);
    }

    // Every child's effective scale must match the canvas scale, so glyphs and
    // strokes grow with the layout instead of staying at nominal size.
    int scaleMismatches = 0;
    for (int i = 0; i < canvas->getNumChildComponents(); ++i)
    {
        auto* child = canvas->getChildComponent (i);
        const float childScale =
            juce::Component::getApproximateScaleFactorForComponent (child);
        if (std::abs (childScale - actualScale) > 1.0e-3f)
        {
            fail (juce::String ("child '") + child->getComponentID()
                  + "' inherits the canvas scale at " + sizeName);
            ++scaleMismatches;
        }
    }
    if (scaleMismatches == 0)
        std::printf ("[PASS] all %d children inherit scale %.3f at %s\n",
                     canvas->getNumChildComponents(), actualScale, sizeName);

    // A rasterised frame must show real content, not a blank panel.
    const auto stats = rasterise (*editor, width, height);

    // Opt-in visual dump for eyeballing the layout at every scale:
    //   AKITILT_GUI_DUMP_DIR=<dir> AkiTiltTests
    const auto* dumpDir = std::getenv ("AKITILT_GUI_DUMP_DIR");
    if (dumpDir != nullptr)
    {
        juce::Image shot (juce::Image::ARGB, width, height, true);
        {
            juce::Graphics g (shot);
            editor->paintEntireComponent (g, true);
        }
        const juce::File out (juce::File (juce::String (dumpDir))
                                  .getChildFile (juce::String ("ui-") + juce::String (width)
                                                 + "x" + juce::String (height) + ".png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat png;
        if (stream.openedOk())
            png.writeImageToStream (shot, stream);
        std::printf ("      (wrote %s)\n", out.getFullPathName().toRawUTF8());
    }    if (! stats.painted)
        fail (juce::String ("editor rasterises at ") + sizeName);
    else if (stats.distinctShades < 12 || stats.edgeRatio < 0.01f)
        fail (juce::String ("rasterised UI has visible structure at ") + sizeName
              + " (shades " + juce::String (stats.distinctShades)
              + ", edge ratio " + juce::String (stats.edgeRatio, 4) + ")");
    else
        std::printf ("[PASS] rasterised UI shows real content at %s (shades %d, edge ratio %.4f)\n",
                     sizeName, stats.distinctShades, stats.edgeRatio);

    editor.reset();
    return local;
}
} // namespace

int runGuiTests()
{
    std::printf ("--- GUI tests ---\n");

    // JUCE needs a message manager and graphics layer for components; the GUI
    // initialiser also sets up the font caches the theme relies on.
    juce::ScopedJuceInitialiser_GUI juceInit;

    failures += checkLayoutAtSize (AkiTiltAudioProcessorEditor::defaultWidth,
                                   AkiTiltAudioProcessorEditor::defaultHeight, "default 780x540");
    failures += checkLayoutAtSize (AkiTiltAudioProcessorEditor::minimumWidth,
                                   AkiTiltAudioProcessorEditor::minimumHeight, "minimum 620x429");
    failures += checkLayoutAtSize (AkiTiltAudioProcessorEditor::maximumWidth,
                                   AkiTiltAudioProcessorEditor::maximumHeight, "maximum 1560x1080");

    {
        // Interaction at a non-unit scale: a click aimed at the knob's painted
        // centre must hit the knob, i.e. the transform is inverted for mouse
        // hit-testing. This is what breaks if the scaling is done by moving
        // children instead of transforming the canvas.
        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (48000.0, 480);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        editor->setSize (AkiTiltAudioProcessorEditor::maximumWidth,
                         AkiTiltAudioProcessorEditor::maximumHeight);

        auto* canvas = dynamic_cast<DesignSpaceCanvas*> (editor->getChildComponent (0));
        auto* knob = canvas != nullptr ? findByID (*canvas, "formantShift.slider") : nullptr;
        // A host makes the editor visible when it opens the window; hit-testing
        // only walks visible trees, so the headless test has to do the same.
        editor->setVisible (true);
        if (knob == nullptr)
        {
            expect (false, "formant knob is reachable for the hit-test");
        }
        else
        {
            // The knob's centre in canvas (design) coordinates. getBounds() is
            // parent-relative and the slider is nested inside the MintKnob
            // composite, so the rectangle has to be mapped through the canvas.
            const auto designCentre =
                canvas->getLocalArea (knob, knob->getLocalBounds()).getCentre().toFloat();
            // ...mapped to window coordinates through the canvas transform.
            const auto windowPoint = designCentre.transformedBy (canvas->getTransform());

            auto* hit = editor->getComponentAt (windowPoint.roundToInt());
            if (hit != nullptr && ! (hit == knob || knob->isParentOf (hit)))
                std::printf ("      (hit at knob centre resolved to '%s')\n",
                             hit->getComponentID().toRawUTF8());
            expect (hit != nullptr && (hit == knob || knob->isParentOf (hit)),
                    "a click at the scaled knob position hits the knob (transform inverted)");

            // The same point must also resolve correctly through the reverse
            // mapping: local coordinates of the canvas.
            const auto canvasPoint = canvas->getLocalPoint (editor.get(), windowPoint.roundToInt());
            expect (std::abs ((float) canvasPoint.x - designCentre.x) < 1.5f
                        && std::abs ((float) canvasPoint.y - designCentre.y) < 1.5f,
                    "window-to-canvas mapping recovers the design-space point");
        }
    }
    {
        // Editor initialisation and parameter binding: every control that maps
        // to a parameter must reflect the processor's default state, and
        // moving a control must reach the parameter.
        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (48000.0, 480);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        editor->setSize (AkiTiltAudioProcessorEditor::defaultWidth,
                         AkiTiltAudioProcessorEditor::defaultHeight);

        auto* canvas = dynamic_cast<DesignSpaceCanvas*> (editor->getChildComponent (0));
        expect (canvas != nullptr, "editor constructs its canvas");
        if (canvas != nullptr)
        {
            int reachable = 0;
            for (const char* id : controlIDs)
                if (findByID (*canvas, id) != nullptr)
                    ++reachable;
            const int total = (int) (sizeof (controlIDs) / sizeof (controlIDs[0]));
            std::printf ("      (%d/%d documented controls reachable by id)\n", reachable, total);
            expect (reachable == total, "every documented control is reachable by its id");

            // Preset selector is populated with the 9 factory presets.
            if (auto* selector = dynamic_cast<juce::ComboBox*> (findByID (*canvas, "presetSelector")))
                expect (selector->getNumItems() >= (int) aki::presets::getAll().size(),
                        "preset selector lists every factory preset");
            else
                expect (false, "preset selector exists");

            // Moving the formant knob must write through to the parameter.
            if (auto* slider = dynamic_cast<juce::Slider*> (findByID (*canvas, "formantShift.slider")))
            {
                slider->setValue (600.0, juce::sendNotificationSync);
                const float stored =
                    processor.getParameterTree().getRawParameterValue (aki::params::formantShift)->load();
                expect (std::abs (stored - 600.0f) < 0.5f,
                        "moving the formant knob reaches the parameter");
            }
            else
            {
                expect (false, "formant knob is a Slider");
            }

            // A preset change must reach the parameters and the knob readout.
            if (auto* selector = dynamic_cast<juce::ComboBox*> (findByID (*canvas, "presetSelector")))
            {
                selector->setSelectedId (3, juce::sendNotificationSync); // 3rd entry = "Tape Bloom"
                const float tilt = processor.getParameterTree()
                                       .getRawParameterValue (aki::params::tilt)->load();
                const auto& tapeBloom = aki::presets::getAll()[2];
                expect (std::abs (tilt - tapeBloom.tilt) < 1.0e-2f,
                        "choosing a factory preset applies its parameters");
            }
        }
    }
    {
        // Both A/B slots round-trip: switch to B, move a knob, switch back to A
        // and the original value must return. Exercises the slot save/restore
        // path through the real buttons.
        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (48000.0, 480);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        editor->setSize (AkiTiltAudioProcessorEditor::defaultWidth,
                         AkiTiltAudioProcessorEditor::defaultHeight);

        auto* canvas = dynamic_cast<DesignSpaceCanvas*> (editor->getChildComponent (0));
        auto* slotA = canvas != nullptr ? dynamic_cast<juce::Button*> (findByID (*canvas, "slotA")) : nullptr;
        auto* slotB = canvas != nullptr ? dynamic_cast<juce::Button*> (findByID (*canvas, "slotB")) : nullptr;
        auto* knob  = canvas != nullptr ? dynamic_cast<juce::Slider*> (findByID (*canvas, "tilt.slider")) : nullptr;

        if (slotA == nullptr || slotB == nullptr || knob == nullptr)
        {
            expect (false, "A/B slot buttons and a knob are reachable");
        }
        else
        {
            auto tiltValue = [&processor]
            {
                return processor.getParameterTree().getRawParameterValue (aki::params::tilt)->load();
            };

            knob->setValue (6.0, juce::sendNotificationSync);
            expect (std::abs (tiltValue() - 6.0f) < 0.05f, "slot A holds tilt = 6 dB");

            slotB->setToggleState (true, juce::sendNotificationSync);
            knob->setValue (-6.0, juce::sendNotificationSync);
            expect (std::abs (tiltValue() + 6.0f) < 0.05f, "slot B holds tilt = -6 dB");

            slotA->setToggleState (true, juce::sendNotificationSync);
            expect (std::abs (tiltValue() - 6.0f) < 0.05f, "switching back to A restores tilt = 6 dB");
        }
    }
    {
        // Preset-name round-trip: choosing a factory preset records its name in
        // the state, so an editor built over a restored state opens on that
        // preset instead of always claiming "Init".
        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (48000.0, 480);

        const int tapeBloomIndex = 2; // "Tape Bloom"
        {
            std::unique_ptr<juce::AudioProcessorEditor> first (processor.createEditor());
            first->setSize (AkiTiltAudioProcessorEditor::defaultWidth,
                            AkiTiltAudioProcessorEditor::defaultHeight);
            auto* canvas = dynamic_cast<DesignSpaceCanvas*> (first->getChildComponent (0));
            auto* selector = canvas != nullptr
                                 ? dynamic_cast<juce::ComboBox*> (findByID (*canvas, "presetSelector"))
                                 : nullptr;
            if (selector == nullptr)
            {
                expect (false, "preset selector available for the name round-trip");
            }
            else
            {
                selector->setSelectedId (tapeBloomIndex + 1, juce::sendNotificationSync);
                expect (processor.getParameterTree().state.getProperty ("presetName").toString()
                            == aki::presets::getAll()[(size_t) tapeBloomIndex].name,
                        "choosing a factory preset records its name in the state");
            }
            first.reset(); // destroy the editor so its timer cannot interfere
        }

        // Save the state the way the host does, then open a fresh editor over a
        // processor restored from it.
        juce::MemoryBlock state;
        processor.getStateInformation (state);
        AkiTiltAudioProcessor restored;
        restored.setStateInformation (state.getData(), (int) state.getSize());

        std::unique_ptr<juce::AudioProcessorEditor> second (restored.createEditor());
        second->setSize (AkiTiltAudioProcessorEditor::defaultWidth,
                         AkiTiltAudioProcessorEditor::defaultHeight);
        auto* canvas = dynamic_cast<DesignSpaceCanvas*> (second->getChildComponent (0));
        auto* selector = canvas != nullptr
                             ? dynamic_cast<juce::ComboBox*> (findByID (*canvas, "presetSelector"))
                             : nullptr;
        if (selector == nullptr)
        {
            expect (false, "preset selector available after the state round-trip");
        }
        else
        {
            expect (selector->getSelectedId() == tapeBloomIndex + 1,
                    "the selector opens on the preset the restored state names");
        }
        second.reset();
    }
    {
        // The first-run hint must actually change what the pad paints: a hint
        // that is computed but never drawn is the same as no hint at all.
        AkiTiltAudioProcessor processor;
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        editor->setSize (AkiTiltAudioProcessorEditor::defaultWidth,
                         AkiTiltAudioProcessorEditor::defaultHeight);

        auto* canvas = dynamic_cast<DesignSpaceCanvas*> (editor->getChildComponent (0));
        auto* pad = canvas != nullptr ? dynamic_cast<aki::ui::XYPad*> (findByID (*canvas, "xyPad")) : nullptr;
        if (pad == nullptr)
        {
            expect (false, "XY pad reachable for the hint test");
        }
        else
        {
            auto rasterisePad = [pad]()
            {
                juce::Image image (juce::Image::ARGB, pad->getWidth(), pad->getHeight(), true);
                juce::Graphics g (image);
                pad->paintEntireComponent (g, true);
                return image;
            };

            pad->setNeutralHint (false);
            const auto without = rasterisePad();
            pad->setNeutralHint (true);
            const auto with = rasterisePad();

            if (const auto* hintDir = std::getenv ("AKITILT_GUI_DUMP_DIR"))
            {
                const juce::File out (juce::File (juce::String (hintDir))
                                          .getChildFile ("pad-hint.png"));
                out.deleteFile();
                juce::FileOutputStream stream (out);
                juce::PNGImageFormat png;
                if (stream.openedOk())
                    png.writeImageToStream (with, stream);
            }

            int differing = 0;
            for (int y = 0; y < without.getHeight(); y += 2)
                for (int x = 0; x < without.getWidth(); x += 2)
                    if (without.getPixelAt (x, y) != with.getPixelAt (x, y))
                        ++differing;
            std::printf ("      (hint changes %d sampled pad pixels)\n", differing);
            expect (differing > 40, "the first-run hint is actually painted into the pad");
        }
    }
    {
        // The resizer must announce the documented limits and keep the aspect
        // ratio, so the canvas never receives a stretched (non-uniform) area.
        AkiTiltAudioProcessor processor;
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        expect (editor->isResizable(), "editor is resizable");
        if (auto* constrainer = editor->getConstrainer())
        {
            expect (constrainer->getMinimumWidth() == AkiTiltAudioProcessorEditor::minimumWidth
                        && constrainer->getMinimumHeight() == AkiTiltAudioProcessorEditor::minimumHeight,
                    "resize limits expose the documented minimum");
            expect (constrainer->getMaximumWidth() == AkiTiltAudioProcessorEditor::maximumWidth
                        && constrainer->getMaximumHeight() == AkiTiltAudioProcessorEditor::maximumHeight,
                    "resize limits expose the documented maximum");
            expect (std::abs (constrainer->getFixedAspectRatio()
                              - (double) AkiTiltAudioProcessorEditor::defaultWidth
                                    / (double) AkiTiltAudioProcessorEditor::defaultHeight) < 1.0e-6,
                    "resize limits lock the design aspect ratio");
        }
        else
        {
            expect (false, "editor has a resize constrainer");
        }
    }

    std::printf ("--- GUI tests done ---\n");
    return failures;
}

#if JUCE_MSVC
 #pragma warning (pop)
#endif
