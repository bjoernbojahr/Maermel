// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// MaermelLook.h – Märmel
// Finales Design (nach der abgestimmten Stilprobe, siehe Konzeptpapier „Gestaltung“):
// gebürstetes Grau, dezente Sektionsrahmen, schwarzes „Plastikglas“ mit türkisblauer Punktmatrix,
// schwarze Drehknöpfe mit rotem Zeiger, silberne Fader, Tasten mit hellblauem Leuchten, rote LEDs.
// Alles wird im Code gezeichnet (keine Bilder), damit es in jeder Größe und auf jedem Bildschirm scharf ist.

#pragma once

#include <JuceHeader.h>

namespace maermel::ui
{

// ---------------------------------------------------------------------------
// Farben
namespace colours
{
    const juce::Colour label      { 226, 229, 232 };   // weiße Beschriftung
    const juce::Colour sub        { 150, 158, 166 };   // Zusatzangaben
    const juce::Colour frame      { 104, 122, 138 };   // Sektionsrahmen
    const juce::Colour cyan       {  88, 220, 255 };   // Punktmatrix
    const juce::Colour cyanOff    {  16,  34,  42 };   // ausgeschaltete Punkte
    const juce::Colour red        { 232,  52,  40 };   // Zeiger, Schriftzug
    const juce::Colour ledRed     { 232,  52,  40 };
    const juce::Colour ledRedOff  {  70,  30,  28 };
    const juce::Colour blueTop    {  92, 170, 240 };   // aktive Taste
    const juce::Colour blueBottom {  40, 105, 190 };
    const juce::Colour glowBlue   {  60, 160, 255 };
    const juce::Colour velMarker  { 110, 200, 255 };   // VelA/VelD-Pfeil
}

// ---------------------------------------------------------------------------
// Schrift: schmale serifenlose Schrift, Großbuchstaben, etwas leichter als Mittelgewicht.
// Solange keine eigene Schrift (z. B. Barlow Semi Condensed) eingebunden ist, die Systemschrift.
juce::Font labelFont (float height, bool strong = false);

// Beschriftung zeichnen: x = Mitte (centred) bzw. linker/rechter Rand, y = Oberkante
void drawLabel (juce::Graphics& g, const juce::String& text, float x, float y, float height,
                juce::Justification just = juce::Justification::centred,
                juce::Colour colour = colours::label, bool strong = false);

// Sektionsrahmen mit Titel oben links (Linie hinter dem Titel ausgespart)
void drawFrame (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title);

// Breite einer Beschriftung in labelFont (height), also nicht fett (strong = false); wird einmal gemessen und dann
// gemerkt. Für fette Beschriftungen nicht verwenden, sonst stimmt die Breite nicht.
float labelTextWidth (float height, const juce::String& text);

// Gemerkte Textbreiten verwerfen (bei jeder Größenänderung des Fensters aufrufen)
void clearTextWidthCache();

// Schwarzes „Plastikglas“ (Displays, Wertefelder, Tastengruppen)
// Anzeige-Glas. topEdge: Höhe (Punkte) des dunklen Rands oben innen, unter dem der Glanz beginnt: 1 für die kleinen
// Wertefelder, 2 für die Stimmenwahl, 3 für die Instrument-Anzeige.
void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius, float topEdge = 1.0f);

// Rote LED (an/aus) mit Leuchten
void drawLed (juce::Graphics& g, juce::Point<float> centre, bool on, float radius = 3.2f);

// Weiches Leuchten (Ellipse mit nach außen abnehmender Deckkraft)
void drawGlow (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, float strength);

// Gebürsteter Hintergrund in Bildpunkten (lange waagerechte Schliffspuren); einmal erzeugen und zwischenspeichern.
// blue = true:  leicht blau wie in den Entwürfen und ruhiger (helle Anteile auf 25 %), z. B. für ältere Displays.
//               Standard der Oberfläche (SettingsComponent::kBlueBackgroundDefault).
// blue = false: Grau, helle Anteile der Bürstung auf 55 %.
// Der Vorgabewert false des Parameters ist nur der Funktionsstandard; welche Variante die Oberfläche zeigt, steht in
// den Einstellungen.
juce::Image makeBrushedBackground (int widthPx, int heightPx, bool blue = false);

// ---------------------------------------------------------------------------
// Punktmatrix (eigene 5 × 8-Schrift, DotMatrixFont.h)
//
// Rastergerecht: Ein Punkt bekommt immer ganze Bildpunkte. Auf Retina (Faktor 2) ist der logische
// Punktabstand 1,5 genau 3 Bildpunkte (Punkt 2 + Lücke 1). Auf normalen Bildschirmen passt 1,5 nicht ins
// Raster – dort wird ein Abstand von 2 Bildpunkten gewählt (Punkt 1 + Lücke 1), etwas größer, aber scharf.
struct DotText
{
    static constexpr float kPitch = 1.5f;   // logischer Punktabstand (Konzept: einheitlich 1,5)

    // Fenstergröße aus der Märmel-Einstellung (1 = 100 %), ohne Bildschirm- und Host-Faktor. Wird vom Fenster bei
    // jeder Größenänderung gesetzt; die Einstellung gilt für alle Märmel-Fenster gemeinsam.
    static inline float userScale = 1.0f;

    // Zeichnet Text; just = links/Mitte/rechts bezogen auf x. maxWidth > 0: zu lange Texte werden mit „...“
    // gekürzt. Rückgabe: true, wenn gekürzt wurde.
    // owner: die Komponente, in deren paint gezeichnet wird. Bei Fenstergrößen mit Bruchteil (125 %, 150 %) liegt
    // ihr Ursprung oft zwischen zwei Bildpunkten (z. B. x 397 · 1,25 = 496,25). Die Punkte werden deshalb am
    // Bildpunktraster des ganzen Fensters ausgerichtet, nicht an dem der Komponente – sonst verteilt sich jeder
    // Punkt auf zwei Pixel und wirkt unscharf. Ohne owner: Ausrichtung nur innerhalb der Komponente.
    static bool draw (juce::Graphics& g, const juce::String& text, float x, float topY, juce::Justification just,
                      float maxWidth = 0.0f, juce::Colour colour = colours::cyan,
                      const juce::Component* owner = nullptr);

    // Höhe einer Zeile (8 Punkte) in logischen Punkten für den aktuellen Bildschirm
    static float lineHeight (juce::Graphics& g);
};

// ---------------------------------------------------------------------------
// Look and Feel: Drehknöpfe, Fader, Tasten, kleine Schalter
//
// Eigenschaften an den Reglern (getProperties()):
//   "bipolar"  → Mittelmarkierung hell
//   "compact"  → waagerechter Fader nur mit Skalenstrichen oben, kleinere Kappe (LFO-Routing)
//   "baseInBackground" → der feste Teil des Reglers steckt schon im Hintergrundbild (siehe drawSliderBase)
//
// Zweiteilung der Regler: Jeder Regler besteht aus einem festen Teil (Skala, Schlitz, Knopfkörper) und einem beweglichen
// (roter Zeiger bzw. silberne Kappe). Der feste Teil ändert sich nie; das Fenster zeichnet ihn deshalb einmal in sein
// Hintergrundbild. Bewegt sich ein Regler, malt JUCE zuerst den passenden Ausschnitt des Hintergrunds – damit ist der
// alte Zeiger weg – und danach nur noch den beweglichen Teil. Das spart vor allem bei den Drehknöpfen viel Zeichenarbeit.
// Regler ohne "baseInBackground" (z. B. im Einstellungsdialog) werden wie früher vollständig gezeichnet.
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;

    // Nur den festen Teil eines Reglers zeichnen, in dessen eigenen Koordinaten (für das Hintergrundbild)
    void drawSliderBase (juce::Graphics&, juce::Slider&);

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    // Abstand zwischen sichtbarer Taste und Komponentenrand (Platz für das Leuchten)
    static constexpr float kButtonGlowMargin = 3.0f;

    // Eine Taste zeichnen (auch für eigene Komponenten)
    static void drawKey (juce::Graphics& g, juce::Rectangle<float> key, bool active, bool highlighted);

private:
    void drawRotaryBase (juce::Graphics&, int x, int y, int width, int height, float startAngle, float endAngle);
    void drawLinearBase (juce::Graphics&, int x, int y, int width, int height, juce::Slider&);
};

} // namespace maermel::ui
