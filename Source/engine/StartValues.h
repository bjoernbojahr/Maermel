// Märmel – SFZ Sample Player
// Copyright (C) 2026 Björn Bojahr – http://www.bjoernbojahr.de/
// SPDX-License-Identifier: AGPL-3.0-or-later
// Additional terms under section 7 of the license (attribution, name): see NOTICE.md
//
// StartValues.h – Märmel Engine
// Startwerte für die Regler aus einer EXS- oder SFZ-Datei. Sie gelten nur, wenn beim Laden kein Preset (SFZP)
// daneben liegt. Es sind Startwerte zum Weiterdrehen, keine genaue Nachbildung.
// Was die Datei nicht festlegt, steht nicht in der Liste und behält Märmels Standardwert.

#pragma once

#include "SfzTypes.h"
#include "exs/EXSInstrument.h"

#include <string>
#include <vector>

namespace maermel
{

// Startwert für einen Regler: lesbarer Name wie in der SFZP-Datei und tatsächlicher Wert (z. B. dB, nicht Faderweg)
struct StartValue
{
    std::string id;
    float value = 0.0f;
};
using StartValues = std::vector<StartValue>;   // kommt ein Name mehrfach vor, gilt der letzte

StartValues startValuesFromExs (const exs::Settings& settings);

// sounds: Klangwerte aller Regionen, die beim Anschlag klingen (ohne trigger=release)
StartValues startValuesFromSfz (const std::vector<RegionSound>& sounds);

} // namespace maermel
