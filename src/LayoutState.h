#pragma once

// WO-039: desktop-only window/layout persistence model (layout.xml).
// NEVER include this header from tcs_core / tcs_core_isolation. It holds no
// te::Edit state: layout actions must never touch the session.

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <limits>
#include <vector>

namespace tcs
{
namespace ui
{
    struct LayoutState
    {
        static constexpr int numPanels = 5;
        static constexpr int defaultWidth  = 1280;
        static constexpr int defaultHeight = 840;

        bool hasWindow = false;
        juce::Rectangle<int> windowBounds { 0, 0, defaultWidth, defaultHeight };
        bool maximized = false;

        int workspaceMode = 0;
        int scalePercent = 100;
        bool touchMode = false;

        bool splitUserAdjusted = false;
        std::array<double, 4> splitWeights { 0.30, 0.32, 0.19, 0.19 };

        std::map<juce::String, bool> panelVisible;
        std::array<bool, numPanels> detached {};
        std::array<juce::Rectangle<int>, numPanels> detachedBounds {};

        static const char* panelKey (int index) noexcept
        {
            static const char* const keys[numPanels] = { "arrangement", "pianoRoll", "waveEditor", "mixer", "rack" };
            return (index >= 0 && index < numPanels) ? keys[index] : "unknown";
        }

        static int sanitiseScalePercent (int percent) noexcept
        {
            static constexpr int allowed[] = { 100, 125, 150, 175, 200 };
            int best = 100;
            auto bestDist = std::numeric_limits<long long>::max();
            for (const int a : allowed)
            {
                const auto d = std::abs (static_cast<long long> (a) - static_cast<long long> (percent));
                if (d < bestDist) { bestDist = d; best = a; }
            }
            return best;
        }

        std::unique_ptr<juce::XmlElement> toXml() const
        {
            auto root = std::make_unique<juce::XmlElement> ("LAYOUT");
            root->setAttribute ("version", 1);
            root->setAttribute ("hasWindow", hasWindow);
            root->setAttribute ("x", windowBounds.getX());
            root->setAttribute ("y", windowBounds.getY());
            root->setAttribute ("w", windowBounds.getWidth());
            root->setAttribute ("h", windowBounds.getHeight());
            root->setAttribute ("maximized", maximized);
            root->setAttribute ("workspace", workspaceMode);
            root->setAttribute ("scale", scalePercent);
            root->setAttribute ("touchMode", touchMode);
            root->setAttribute ("splitUser", splitUserAdjusted);
            root->setAttribute ("splitArrangement", splitWeights[0]);
            root->setAttribute ("splitMiddle",      splitWeights[1]);
            root->setAttribute ("splitMixer",       splitWeights[2]);
            root->setAttribute ("splitRack",        splitWeights[3]);

            auto* panels = root->createNewChildElement ("PANELS");
            for (const auto& kv : panelVisible)
                panels->setAttribute (kv.first, kv.second);

            auto* detachedEl = root->createNewChildElement ("DETACHED");
            for (int i = 0; i < numPanels; ++i)
            {
                if (! detached[static_cast<size_t> (i)])
                    continue;
                auto* p = detachedEl->createNewChildElement ("PANEL");
                p->setAttribute ("id", panelKey (i));
                p->setAttribute ("bounds", detachedBounds[static_cast<size_t> (i)].toString());
            }

            return root;
        }

        static bool fromXml (const juce::XmlElement& xml, LayoutState& out)
        {
            if (! xml.hasTagName ("LAYOUT"))
                return false;

            LayoutState s;
            s.hasWindow = xml.getBoolAttribute ("hasWindow", false);
            s.windowBounds = { xml.getIntAttribute ("x", 0), xml.getIntAttribute ("y", 0),
                               xml.getIntAttribute ("w", defaultWidth), xml.getIntAttribute ("h", defaultHeight) };
            s.maximized = xml.getBoolAttribute ("maximized", false);
            s.workspaceMode = juce::jlimit (0, 2, xml.getIntAttribute ("workspace", 0));
            s.scalePercent = sanitiseScalePercent (xml.getIntAttribute ("scale", 100));
            s.touchMode = xml.getBoolAttribute ("touchMode", false);
            s.splitUserAdjusted = xml.getBoolAttribute ("splitUser", false);
            const char* const splitKeys[] = { "splitArrangement", "splitMiddle", "splitMixer", "splitRack" };
            for (size_t i = 0; i < s.splitWeights.size(); ++i)
            {
                const double stored = xml.getDoubleAttribute (splitKeys[i], s.splitWeights[i]);
                if (std::isfinite (stored))
                    s.splitWeights[i] = juce::jlimit (0.05, 0.9, stored);
            }

            if (const auto* panels = xml.getChildByName ("PANELS"))
                for (int i = 0; i < panels->getNumAttributes(); ++i)
                    s.panelVisible[panels->getAttributeName (i)] = panels->getAttributeValue (i).getIntValue() != 0
                                                                   || panels->getAttributeValue (i) == "true";

            if (const auto* detachedEl = xml.getChildByName ("DETACHED"))
            {
                for (const auto* p : detachedEl->getChildWithTagNameIterator ("PANEL"))
                {
                    const auto id = p->getStringAttribute ("id");
                    for (int i = 0; i < numPanels; ++i)
                    {
                        if (id == panelKey (i))
                        {
                            s.detached[static_cast<size_t> (i)] = true;
                            s.detachedBounds[static_cast<size_t> (i)] =
                                juce::Rectangle<int>::fromString (p->getStringAttribute ("bounds"));
                        }
                    }
                }
            }

            out = std::move (s);
            return true;
        }

        bool saveToFile (const juce::File& file) const
        {
            file.getParentDirectory().createDirectory();
            const auto xml = toXml();
            return xml != nullptr && xml->writeTo (file);
        }

        static bool loadFromFile (const juce::File& file, LayoutState& out)
        {
            if (! file.existsAsFile())
                return false;

            const auto xml = juce::XmlDocument::parse (file);
            return xml != nullptr && fromXml (*xml, out);
        }

        /** Clamps a saved window rectangle to the connected displays. A rectangle that is
            (mostly) off-screen - e.g. its monitor was unplugged - falls back to the default
            1280x840 window centred on the primary display. */
        static juce::Rectangle<int> clampWindowBounds (juce::Rectangle<int> saved,
                                                       juce::Rectangle<int> totalUserArea,
                                                       juce::Rectangle<int> primaryUserArea,
                                                       int minimumWidth = 640, int minimumHeight = 400)
        {
            if (totalUserArea.isEmpty())
                return saved.isEmpty() ? juce::Rectangle<int> (0, 0, defaultWidth, defaultHeight) : saved;

            const auto centred = [&]
            {
                const auto area = primaryUserArea.isEmpty() ? totalUserArea : primaryUserArea;
                const int w = std::min (defaultWidth, area.getWidth());
                const int h = std::min (defaultHeight, area.getHeight());
                return juce::Rectangle<int> (w, h).withCentre (area.getCentre());
            };

            if (saved.getWidth() < minimumWidth || saved.getHeight() < minimumHeight)
                return centred();

            const auto overlap = saved.getIntersection (totalUserArea);
            if (overlap.getWidth() < 200 || overlap.getHeight() < 100)
                return centred();

            auto result = saved.withSize (std::min (saved.getWidth(), totalUserArea.getWidth()),
                                          std::min (saved.getHeight(), totalUserArea.getHeight()));
            return result.constrainedWithin (totalUserArea);
        }

        /** WO-043: pure, unit-testable restore clamp for detached windows.

            Enforces at least minWidth x minHeight and caps the size to the target
            display. If the saved title-bar strip (top 32 px) touches no display -
            an unplugged monitor or a DPI change - the window is re-centred inside
            fallbackArea while keeping its clamped size. An empty display list
            (headless smoke / CI) clamps cleanly against fallbackArea. */
        static juce::Rectangle<int> clampWindowBoundsToDisplays (
            juce::Rectangle<int> savedBounds,
            const std::vector<juce::Rectangle<int>>& availableDisplays,
            juce::Rectangle<int> fallbackArea,
            int minWidth = 360,
            int minHeight = 240)
        {
            const auto sanitiseSize = [] (juce::Rectangle<int> r, juce::Rectangle<int> area,
                                          int minW, int minH)
            {
                const int maxW = std::max (minW, area.getWidth());
                const int maxH = std::max (minH, area.getHeight());
                const int w = juce::jlimit (minW, maxW, r.getWidth() > 0 ? r.getWidth() : defaultWidth);
                const int h = juce::jlimit (minH, maxH, r.getHeight() > 0 ? r.getHeight() : defaultHeight);
                return juce::Rectangle<int> (w, h).withCentre (r.getCentre());
            };

            const auto moveInside = [] (juce::Rectangle<int> r, juce::Rectangle<int> area)
            {
                r.setPosition (juce::jlimit (area.getX(), std::max (area.getX(), area.getRight() - r.getWidth()), r.getX()),
                               juce::jlimit (area.getY(), std::max (area.getY(), area.getBottom() - r.getHeight()), r.getY()));
                return r;
            };

            if (availableDisplays.empty())
            {
                const auto area = fallbackArea.isEmpty()
                                      ? juce::Rectangle<int> (0, 0, defaultWidth, defaultHeight)
                                      : fallbackArea;
                return moveInside (sanitiseSize (savedBounds, area, minWidth, minHeight), area);
            }

            // The display showing most of the saved window (first one on a tie).
            juce::Rectangle<int> best = availableDisplays.front();
            juce::int64 bestArea = -1;
            for (const auto& display : availableDisplays)
            {
                const auto overlap = savedBounds.getIntersection (display);
                const auto overlapArea = static_cast<juce::int64> (overlap.getWidth()) * overlap.getHeight();
                if (overlapArea > bestArea)
                {
                    bestArea = overlapArea;
                    best = display;
                }
            }

            const juce::Rectangle<int> titleStrip (savedBounds.getX(), savedBounds.getY(),
                                                  savedBounds.getWidth(),
                                                  std::min (32, std::max (1, savedBounds.getHeight())));
            bool titleVisible = false;
            for (const auto& display : availableDisplays)
                if (! titleStrip.getIntersection (display).isEmpty())
                {
                    titleVisible = true;
                    break;
                }

            auto result = sanitiseSize (savedBounds, best, minWidth, minHeight);

            if (! titleVisible)
            {
                const auto area = fallbackArea.isEmpty() ? best : fallbackArea;
                result.setPosition (area.getCentreX() - result.getWidth() / 2,
                                    area.getCentreY() - result.getHeight() / 2);
            }

            // Clamp into the display the (possibly re-centred) window overlaps most.
            juce::Rectangle<int> target = best;
            juce::int64 targetArea = -1;
            for (const auto& display : availableDisplays)
            {
                const auto overlap = result.getIntersection (display);
                const auto overlapArea = static_cast<juce::int64> (overlap.getWidth()) * overlap.getHeight();
                if (overlapArea > targetArea)
                {
                    targetArea = overlapArea;
                    target = display;
                }
            }
            return moveInside (result, target);
        }

        // Use individual displays, not their enclosing rectangle: the latter can
        // include a large gap where no monitor exists.
        static juce::Rectangle<int> clampToConnectedDisplays (juce::Rectangle<int> saved,
                                                             int minimumWidth = 640, int minimumHeight = 400)
        {
            const auto& displays = juce::Desktop::getInstance().getDisplays();
            auto primary = displays.getPrimaryDisplay() != nullptr
                               ? displays.getPrimaryDisplay()->userBounds.toNearestInt()
                               : juce::Rectangle<int> (0, 0, defaultWidth, defaultHeight);
            auto best = primary;
            juce::int64 bestArea = 0;
            for (const auto& display : displays.displays)
            {
                const auto area = display.userBounds.toNearestInt();
                const auto overlap = saved.getIntersection (area);
                const auto overlapArea = static_cast<juce::int64> (overlap.getWidth()) * overlap.getHeight();
                if (overlapArea > bestArea)
                {
                    best = area;
                    bestArea = overlapArea;
                }
            }
            return clampWindowBounds (saved, best, primary, minimumWidth, minimumHeight);
        }
    };
}
}
