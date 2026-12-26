/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOPlayModel.h"

#include <algorithm>
#include <set>

#include <wx/intl.h>
#include <wx/regex.h>

#include "combinations/model/GOCombinationDefinition.h"
#include "model/GOCoupler.h"
#include "model/GOEnclosure.h"
#include "model/GOManual.h"
#include "model/GOOrganModel.h"
#include "model/GORank.h"
#include "model/GOSoundingPipe.h"
#include "model/GOStop.h"
#include "model/GOSwitch.h"
#include "model/GOTremulant.h"
#include "model/GOWindchest.h"

static constexpr unsigned MAX_SWITCH_DEPTH = 8;
static constexpr unsigned MAX_NOTES_IN_HEADLINE = 6;
static constexpr unsigned NOTES_IN_OCTAVE = 12;

static const wxString WX_PRIME = wxString::FromUTF8("\u2032");

// 8, 8', 2 2/3', 2.2/3', III, II-IV with an optional number of ranks mark
static const wxString WX_PITCH_PATTERN = wxString::FromUTF8(
  "([0-9]+([ .]+[0-9]+/[0-9]+)?|[0-9]+/[0-9]+)[ ]?['`\u00b4\u2019\u2032]"
  "|1|2|4|8|16|32|64"
  "|[IVX]+([-][IVX]+)?"
  "|[0-9]+([-][0-9]+)?[ ]?(f|fach|r|rk|rks|rgs|sterk|st)[.]?");

static const char *const NOTE_NAMES[NOTES_IN_OCTAVE] = {
  "C",
  "C\u266f",
  "D",
  "D\u266f",
  "E",
  "F",
  "F\u266f",
  "G",
  "G\u266f",
  "A",
  "A\u266f",
  "B"};

static const char *const REED_NAME_PARTS[]
  = {"anche",   "basson",    "bassoon",  "bombard",   "chalumeau", "clairon",
     "clarin",  "clarion",   "cor angl", "cornopean", "cromorn",   "douzaine",
     "dulcian", "dulzian",   "fagot",    "hautbois",  "humaine",   "humana",
     "klarine", "krummhorn", "musette",  "oboe",      "ophicl",    "posaun",
     "ranket",  "regal",     "schalmei", "sordun",    "tromb",     "tromp",
     "trump",   "tuba"};

static bool is_playable_manual(GOOrganModel &organModel, int manualIndex) {
  return manualIndex >= (int)organModel.GetFirstManualIndex()
    && manualIndex < (int)organModel.GetODFManualCount();
}

/*
 * Names
 */

void GOPlayModel::splitStopName(
  const wxString &fullName, wxString &outName, wxString &outPitch) {
  static const wxRegEx leadingPitch(
    wxT("^(") + WX_PITCH_PATTERN + wxT(")[ ]+(.*[^ ])$"));
  static const wxRegEx trailingPitch(
    wxT("^(.*?[^ ])[ ]+(") + WX_PITCH_PATTERN + wxT(")$"));
  static const wxRegEx apostrophes(
    wxString::FromUTF8("[ ]?['`\u00b4\u2019\u2032]$"));
  static const wxRegEx softHyphen(wxT("([^ ])- ([[:lower:]])"));
  static const wxRegEx spaces(wxT("[[:space:]]+"));
  // The last group of a pattern
  const size_t lastGroupI = leadingPitch.GetMatchCount() - 1;

  outName = fullName;
  spaces.ReplaceAll(&outName, wxT(" "));
  outName.Trim(true).Trim(false);
  // Organ definition files break long names for their narrow drawstops
  softHyphen.ReplaceAll(&outName, wxT("\\1\\2"));
  outPitch = wxEmptyString;

  const wxString cleanName = outName;

  if (trailingPitch.Matches(cleanName)) {
    outName = trailingPitch.GetMatch(cleanName, 1);
    outPitch = trailingPitch.GetMatch(cleanName, 2);
  } else if (leadingPitch.Matches(cleanName)) {
    outName = leadingPitch.GetMatch(cleanName, lastGroupI);
    outPitch = leadingPitch.GetMatch(cleanName, 1);
  }
  if (apostrophes.Matches(outPitch))
    apostrophes.ReplaceAll(&outPitch, WX_PRIME);
  else if (!outPitch.IsEmpty() && outPitch.IsNumber())
    outPitch += WX_PRIME;
}

bool GOPlayModel::isReedName(const wxString &name) {
  const wxString lowerName = name.Lower();

  return std::any_of(
    std::begin(REED_NAME_PARTS),
    std::end(REED_NAME_PARTS),
    [&lowerName](const char *part) { return lowerName.Contains(part); });
}

wxString GOPlayModel::getNoteName(unsigned midiNote) {
  return wxString::FromUTF8(NOTE_NAMES[midiNote % NOTES_IN_OCTAVE]);
}

/*
 * Building the divisions
 */

GOPlayModel::GOPlayModel(GOOrganModel &organModel) : r_OrganModel(organModel) {
  AddDivisions();
  AddControls();
  AddSwells();

  // Show the couplers and the tremulants before the noises
  for (Division &division : m_divisions)
    std::stable_partition(
      division.m_links.begin(), division.m_links.end(), [](const Control &c) {
        return c.m_kind == Control::Kind::LINK;
      });

  // The last division is for the controls that belong to no manual
  const Division &global = m_divisions.back();

  if (
    global.m_stops.empty() && global.m_links.empty()
    && global.mp_swells.empty())
    m_divisions.pop_back();
}

GOPlayModel::Control::Kind GOPlayModel::getKind(
  const GODrawstop &drawstop, unsigned depth) {
  const GOStop *const pStop = dynamic_cast<const GOStop *>(&drawstop);
  Control::Kind kind = Control::Kind::OTHER;

  if (pStop)
    kind = pStop->IsForEffects() ? Control::Kind::OTHER : Control::Kind::STOP;
  else if (!dynamic_cast<const GOSwitch *>(&drawstop))
    // a coupler, a divisional coupler or a tremulant
    kind = Control::Kind::LINK;
  else if (depth < MAX_SWITCH_DEPTH)
    // The kinds are ordered by their significance
    for (const GODrawstop *pControlled : drawstop.GetControlledDrawstops())
      kind = std::min(kind, getKind(*pControlled, depth + 1));
  return kind;
}

const GOCoupler *GOPlayModel::findCoupler(const GODrawstop &drawstop) {
  const GOCoupler *pCoupler = dynamic_cast<const GOCoupler *>(&drawstop);

  if (!pCoupler) {
    unsigned nLinks = 0;

    // The switch may also control the noise of the drawstop. Ignore it
    for (const GODrawstop *pControlled : drawstop.GetControlledDrawstops())
      if (getKind(*pControlled) == Control::Kind::LINK) {
        nLinks++;
        pCoupler = dynamic_cast<const GOCoupler *>(pControlled);
      }
    if (nLinks != 1)
      pCoupler = nullptr;
  }
  return pCoupler;
}

wxString GOPlayModel::GetLinkName(const GODrawstop &drawstop) const {
  const GOCoupler *const pCoupler = findCoupler(drawstop);
  const wxString &ownName = drawstop.GetName();
  wxString name = ownName;

  if (pCoupler && !pCoupler->IsUnisonOff()) {
    const int keyshift = pCoupler->GetDestinationKeyshift();

    if (pCoupler->IsIntermanual()) {
      const wxString &destName
        = r_OrganModel.GetManual(pCoupler->GetDestinationManual())->GetName();

      if (!ownName.Contains(destName))
        name = wxString::Format(wxT("+ %s (%s)"), destName, ownName);
    } else if (keyshift == -(int)NOTES_IN_OCTAVE)
      name = wxString::Format(_("Octave lower (%s)"), ownName);
    else if (keyshift == (int)NOTES_IN_OCTAVE)
      name = wxString::Format(_("Octave higher (%s)"), ownName);
  }
  return name;
}

void GOPlayModel::AddDivisions() {
  for (unsigned nManuals = r_OrganModel.GetODFManualCount(),
                manualI = r_OrganModel.GetFirstManualIndex();
       manualI < nManuals;
       manualI++) {
    GOManual *const pManual = r_OrganModel.GetManual(manualI);

    m_divisions.push_back({pManual, pManual->GetName(), {}, {}, {}});
  }
  m_divisions.push_back({nullptr, _("Whole organ"), {}, {}, {}});
}

void GOPlayModel::AddControl(GODrawstop &drawstop, Division &ioDivision) const {
  const Control::Kind kind = getKind(drawstop);
  std::vector<Control> &controls
    = kind == Control::Kind::STOP ? ioDivision.m_stops : ioDivision.m_links;
  const bool isPresent = std::any_of(
    controls.begin(), controls.end(), [&drawstop](const Control &control) {
      return control.p_drawstop == &drawstop;
    });

  if (!isPresent) {
    Control control{&drawstop, kind, drawstop.GetName(), wxEmptyString, false};

    if (kind == Control::Kind::STOP) {
      splitStopName(drawstop.GetName(), control.m_name, control.m_pitch);
      control.m_IsReed = isReedName(control.m_name);
    } else if (kind == Control::Kind::LINK)
      control.m_name = GetLinkName(drawstop);
    controls.push_back(control);
  }
}

void GOPlayModel::AddControls() {
  const unsigned firstManualI = r_OrganModel.GetFirstManualIndex();
  const unsigned nOdfTremulants = r_OrganModel.GetODFTremulantCount();
  std::set<const GODrawstop *> mpTremulants;

  for (const auto &element : r_OrganModel.GetGeneralTemplate().GetElements()) {
    GODrawstop *const pDrawstop = dynamic_cast<GODrawstop *>(element.control);
    const GOCoupler *const pCoupler = dynamic_cast<GOCoupler *>(pDrawstop);
    const bool isTremulant
      = element.type == GOCombinationDefinition::COMBINATION_TREMULANT;
    // The internal objects have their own panels
    const bool isInternal = (pCoupler && pCoupler->IsVirtual())
      || (isTremulant && element.index > nOdfTremulants);

    if (
      pDrawstop && !isInternal && element.control->IsControlledByUser()
      && (element.store_unconditional || pDrawstop->IsDisplayed())) {
      Division *pDivision = &m_divisions.back();

      if (is_playable_manual(r_OrganModel, element.manual))
        pDivision = &m_divisions[element.manual - firstManualI];
      else if (isTremulant)
        // Look for the first manual that the tremulant belongs to
        for (Division &division : m_divisions)
          if (!pDivision->p_manual && division.p_manual)
            for (unsigned n = division.p_manual->GetTremulantCount(), i = 0;
                 i < n;
                 i++)
              if (division.p_manual->GetTremulant(i) == pDrawstop)
                pDivision = &division;
      AddControl(*pDrawstop, *pDivision);
    }
  }
}

void GOPlayModel::AddSwells() {
  const unsigned nDivisions = m_divisions.size();
  const unsigned nWindchests = r_OrganModel.GetWindchestCount();
  // The number of the pipes for each windchest of each division
  std::vector<std::vector<unsigned>> nPipes(
    nDivisions, std::vector<unsigned>(nWindchests));

  for (unsigned divisionI = 0; divisionI < nDivisions; divisionI++) {
    GOManual *const pManual = m_divisions[divisionI].p_manual;
    const unsigned nStops = pManual ? pManual->GetStopCount() : 0;

    for (unsigned stopI = 0; stopI < nStops; stopI++) {
      GOStop &stop = *pManual->GetStop(stopI);
      const unsigned nRanks = stop.IsForEffects() ? 0 : stop.GetRankCount();

      for (unsigned rankI = 0; rankI < nRanks; rankI++) {
        const GORank &rank = *stop.GetRank(rankI);

        for (unsigned nRankPipes = rank.GetPipeCount(), pipeI = 0;
             pipeI < nRankPipes;
             pipeI++) {
          const GOSoundingPipe *const pPipe
            = dynamic_cast<const GOSoundingPipe *>(rank.GetPipe(pipeI));

          if (pPipe)
            nPipes[divisionI][pPipe->GetWindchestN() - 1]++;
        }
      }
    }
  }

  for (unsigned nEnclosures = r_OrganModel.GetODFEnclosureCount(),
                enclosureI = 0;
       enclosureI < nEnclosures;
       enclosureI++) {
    GOEnclosure *const pEnclosure
      = r_OrganModel.GetEnclosureElement(enclosureI);
    unsigned bestDivisionI = nDivisions - 1;
    unsigned nBestPipes = 0;

    for (unsigned divisionI = 0; divisionI < nDivisions; divisionI++) {
      unsigned nEnclosurePipes = 0;

      for (unsigned windchestI = 0; windchestI < nWindchests; windchestI++) {
        const std::vector<GOEnclosure *> &mpEnclosures
          = r_OrganModel.GetWindchest(windchestI)->GetEnclosures();

        if (
          std::find(mpEnclosures.begin(), mpEnclosures.end(), pEnclosure)
          != mpEnclosures.end())
          nEnclosurePipes += nPipes[divisionI][windchestI];
      }
      if (nEnclosurePipes > nBestPipes) {
        nBestPipes = nEnclosurePipes;
        bestDivisionI = divisionI;
      }
    }
    if (
      nBestPipes || pEnclosure->IsDisplayed(false)
      || pEnclosure->IsDisplayed(true))
      m_divisions[bestDivisionI].mp_swells.push_back(pEnclosure);
  }
}

/*
 * The current state
 */

unsigned GOPlayModel::countEngagedStops(const Division &division) {
  return std::count_if(
    division.m_stops.begin(),
    division.m_stops.end(),
    [](const Control &control) { return control.p_drawstop->IsEngaged(); });
}

static bool is_to_clear(const GOPlayModel::Control &control) {
  return control.m_kind != GOPlayModel::Control::Kind::OTHER
    && control.p_drawstop->IsEngaged();
}

bool GOPlayModel::canBeCleared(const Division &division) {
  return std::any_of(
           division.m_stops.begin(), division.m_stops.end(), is_to_clear)
    || std::any_of(
           division.m_links.begin(), division.m_links.end(), is_to_clear);
}

void GOPlayModel::clearDivision(const Division &division) {
  for (const auto &controls : {division.m_stops, division.m_links})
    for (const Control &control : controls)
      if (is_to_clear(control))
        control.p_drawstop->SetButtonState(false);
}

static unsigned count_engaged_model_stops(GOManual &manual) {
  unsigned nEngaged = 0;

  for (unsigned n = manual.GetStopCount(), i = 0; i < n; i++) {
    const GOStop &stop = *manual.GetStop(i);

    if (stop.IsEngaged() && !stop.IsForEffects())
      nEngaged++;
  }
  return nEngaged;
}

unsigned GOPlayModel::CountSoundingStops(
  GOManual &manual, unsigned &outNCoupled) const {
  bool isUnisonOff = false;
  bool isCoupledToItself = false;
  std::set<unsigned> coupledManuals;

  for (unsigned nCouplers = manual.GetCouplerCount(), couplerI = 0;
       couplerI < nCouplers;
       couplerI++) {
    const GOCoupler &coupler = *manual.GetCoupler(couplerI);

    if (coupler.IsEngaged()) {
      if (coupler.IsUnisonOff())
        isUnisonOff = true;
      else if (coupler.IsIntermanual())
        coupledManuals.insert(coupler.GetDestinationManual());
      else
        isCoupledToItself = true;
    }
  }

  outNCoupled = 0;
  for (unsigned manualI : coupledManuals)
    outNCoupled += count_engaged_model_stops(*r_OrganModel.GetManual(manualI));
  return isUnisonOff && !isCoupledToItself ? 0
                                           : count_engaged_model_stops(manual);
}

static const GOPlayModel::Control *find_stop_to_suggest(
  const GOPlayModel::Division &division) {
  const GOPlayModel::Control *pBest = nullptr;
  unsigned bestScore = 0;

  // A flue stop at the normal pitch of the manual is the safest first sound
  for (const auto &control : division.m_stops) {
    const unsigned pitchScore = control.m_pitch.StartsWith(wxT("8")) ? 4
      : control.m_pitch.StartsWith(wxT("16"))                        ? 2
                                                                     : 0;
    const unsigned score = 1 + pitchScore + (control.m_IsReed ? 0 : 1);

    if (score > bestScore) {
      bestScore = score;
      pBest = &control;
    }
  }
  return pBest;
}

static wxString get_playing_headline(GOManual &manual) {
  const unsigned firstNote = manual.GetFirstAccessibleKeyMIDINoteNumber();
  const unsigned nKeys = manual.GetNumberOfAccessibleKeys();
  std::vector<wxString> names;
  unsigned nNotes = 0;

  for (unsigned keyI = 0; keyI < nKeys; keyI++) {
    const unsigned midiNote = firstNote + keyI;

    if (manual.IsKeyDown(midiNote)) {
      const wxString name = GOPlayModel::getNoteName(midiNote);

      nNotes++;
      if (std::find(names.begin(), names.end(), name) == names.end())
        names.push_back(name);
    }
  }

  wxString headline;

  if (names.size() > MAX_NOTES_IN_HEADLINE)
    headline = wxString::Format(_("Playing %u keys"), nNotes);
  else if (!names.empty()) {
    wxString allNames;

    for (const wxString &name : names)
      allNames += (allNames.IsEmpty() ? wxT("") : wxT(", ")) + name;
    headline = wxString::Format(_("Playing %s"), allNames);
  }
  return headline;
}

GOPlayModel::Status GOPlayModel::GetStatus(
  const Division &division, bool isSoundOn, int gain) const {
  GOManual &manual = *division.p_manual;
  unsigned nCoupled = 0;
  const unsigned nOwn = CountSoundingStops(manual, nCoupled);
  const Control *const pSuggestion = find_stop_to_suggest(division);
  Status status;

  if (!isSoundOn) {
    status.m_headline = _("Sound is off");
    status.m_detail = _("GrandOrgue is not connected to a sound output.");
    status.m_fix = Status::Fix::OPEN_AUDIO_SETTINGS;
    status.m_FixLabel = _("Choose a sound output");
  } else if (gain <= SILENT_GAIN_DB) {
    status.m_headline = _("Volume is at zero");
    status.m_detail = _("The organ is playing, but you will not hear it.");
    status.m_fix = Status::Fix::TURN_VOLUME_UP;
    status.m_FixLabel = _("Turn volume up");
  } else if (!nOwn && !nCoupled) {
    status.m_headline = _("No stops are on");
    status.m_detail = wxString::Format(
      _("%s is silent until you turn a stop on."), division.m_name);
    if (pSuggestion && !pSuggestion->p_drawstop->IsEngaged()) {
      status.m_fix = Status::Fix::TURN_ON_STOP;
      status.m_FixLabel = wxString::Format(
        _("Turn on %s"),
        (pSuggestion->m_name + wxT(" ") + pSuggestion->m_pitch).Trim());
      status.p_FixDrawstop = pSuggestion->p_drawstop;
    }
  } else {
    status.m_IsAudible = true;
    status.m_headline = get_playing_headline(manual);
    if (status.m_headline.IsEmpty())
      status.m_headline = _("Ready to play");
    status.m_detail = wxString::Format(
      wxPLURAL("%u stop sounds on %s", "%u stops sound on %s", nOwn + nCoupled),
      nOwn + nCoupled,
      division.m_name);
    if (nCoupled)
      status.m_detail
        += wxString::Format(_(", %u of them through couplers"), nCoupled);
    status.m_detail += wxT(".");
  }
  return status;
}
