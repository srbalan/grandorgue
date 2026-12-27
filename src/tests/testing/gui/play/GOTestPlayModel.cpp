/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#include "GOTestPlayModel.h"

#include <filesystem>
#include <format>

#include "combinations/GOSetter.h"
#include "config/GOConfig.h"
#include "config/GOConfigFileReader.h"
#include "config/GOConfigReader.h"
#include "config/GOConfigReaderDB.h"
#include "gui/play/GOPlayModel.h"
#include "model/GODrawstop.h"
#include "model/GOEnclosure.h"
#include "model/GOManual.h"

#include "GOOrganController.h"
#include "GOTestScope.h"

static constexpr int NORMAL_GAIN = -15;
static constexpr unsigned MIDDLE_C = 60;

using Control = GOPlayModel::Control;
using Status = GOPlayModel::Status;

const std::string GOTestPlayModel::TEST_NAME = "GOTestPlayModel";

bool GOTestPlayModel::setUp() {
  const bool isOk = GOCommonControllerTest::setUp();

  if (isOk)
    LoadTestOrgan();
  return isOk;
}

bool GOTestPlayModel::tearDown() {
  // The objects unregister themselves in their destructors
  controller->SetFrozen(false);
  return GOCommonControllerTest::tearDown();
}

void GOTestPlayModel::run() {
  GO_RUN_TEST(TestSplitStopName())
  GO_RUN_TEST(TestReedNames())
  GO_RUN_TEST(TestDivisions())
  GO_RUN_TEST(TestSilentStatus())
  GO_RUN_TEST(TestPlayingStatus())
  GO_RUN_TEST(TestClearDivision())
  GO_RUN_TEST(TestPressedKeys())
}

void GOTestPlayModel::LoadTestOrgan() {
  // See the comment in GOTestDivisionalSetter.cpp about loading without a GUI
  const std::filesystem::path fixturePath
    = std::filesystem::path(GOTEST_FIXTURES_DIR) / "PlayScreen.organ";
  GOConfig &config = controller->GetConfig();
  GOConfigFileReader odfIniFile;

  odfIniFile.Read(fixturePath.string());

  GOConfigReaderDB ini(config.ODFCheck());

  ini.ReadData(odfIniFile, ODFSetting, false);

  GOConfigReader cfg(ini, config.ODFCheck(), config.ODFHw1Check());

  controller->SetCombinationController(controller->GetSetter());
  controller->GOOrganModel::Load(cfg);
  controller->LoadCmbButtons(cfg);
  controller->GetSetter()->Load(cfg);
  controller->SetFrozen(true);
}

void GOTestPlayModel::TestSplitStopName() {
  struct Case {
    const char *m_FullName;
    const char *m_name;
    const char *m_pitch;
  };

  for (const Case &testCase : std::initializer_list<Case>{
         {"Montre 8'", "Montre", "8\u2032"},
         {"Montre 8", "Montre", "8\u2032"},
         {"8' Montre", "Montre", "8\u2032"},
         {"Fl\u00fbte harm.  4 '", "Fl\u00fbte harm.", "4\u2032"},
         {"Quinte 2 2/3'", "Quinte", "2 2/3\u2032"},
         {"Plein jeu III", "Plein jeu", "III"},
         {"Mixtur IV-VI", "Mixtur", "IV-VI"},
         {"Mixtur 4f.", "Mixtur", "4f."},
         {"Contre- basse 16'", "Contrebasse", "16\u2032"},
         {"Tremblant", "Tremblant", ""},
         {"8'", "8'", ""},
         {"Bourdon", "Bourdon", ""},
         {"", "", ""}}) {
    wxString name;
    wxString pitch;

    GOPlayModel::splitStopName(
      wxString::FromUTF8(testCase.m_FullName), name, pitch);
    GOAssert(
      name == wxString::FromUTF8(testCase.m_name)
        && pitch == wxString::FromUTF8(testCase.m_pitch),
      std::format(
        "'{}' is split to '{}' and '{}'",
        testCase.m_FullName,
        name.utf8_string(),
        pitch.utf8_string()));
  }
}

void GOTestPlayModel::TestReedNames() {
  for (const char *name : {"Trompette", "Hautbois", "Vox humana", "POSAUNE"})
    GOAssert(
      GOPlayModel::isReedName(name), std::format("{} should be a reed", name));
  for (const char *name : {"Montre", "Bourdon", "Nachthorn", "Gamba", ""})
    GOAssert(
      !GOPlayModel::isReedName(name),
      std::format("{} should not be a reed", name));
}

void GOTestPlayModel::TestDivisions() {
  const GOPlayModel model(*controller);
  const auto &divisions = model.GetDivisions();

  GOAssert(
    divisions.size() == 3,
    std::format(
      "There should be a division per manual, but there are {}",
      divisions.size()));

  const GOPlayModel::Division &pedal = divisions[0];
  const GOPlayModel::Division &first = divisions[1];
  const GOPlayModel::Division &second = divisions[2];

  GOAssert(
    pedal.m_name == wxT("Pedal") && pedal.m_stops.empty()
      && pedal.m_links.empty() && pedal.mp_swells.empty(),
    "The pedal should have no controls");

  GOAssert(
    first.m_stops.size() == 1 && first.m_stops[0].m_name == wxT("Montre")
      && !first.m_stops[0].m_IsReed,
    "The first manual should have the switch of the Montre only: neither the "
    "read-only stops nor the noises");
  GOAssert(
    first.m_links.size() == 2 && first.m_links[0].m_kind == Control::Kind::LINK
      && first.m_links[0].m_name == wxT("+ Second Manual (II/I)"),
    "The switch of the coupler should tell which manual it adds");
  GOAssert(
    first.m_links[1].m_kind == Control::Kind::OTHER
      && first.m_links[1].m_name == wxT("Motor Noise"),
    "The noise should go after the couplers");
  GOAssert(
    first.mp_swells.empty(), "The first manual should have no swell pedal");

  GOAssert(
    second.m_stops.size() == 2 && second.m_stops[0].m_IsReed
      && !second.m_stops[1].m_IsReed,
    "The second manual should have two stops, the first one is a reed");

  std::string linkNames;

  for (const Control &control : second.m_links)
    linkNames += control.m_name.utf8_string() + ";";
  GOAssert(
    linkNames == "Tremblant;",
    std::format(
      "The second manual should have only the tremulant without the not "
      "displayed switch, but it has {}",
      linkNames));
  GOAssert(
    second.mp_swells.size() == 1
      && second.mp_swells[0]->GetName() == wxT("Recit"),
    "The swell pedal should belong to the manual whose pipes it affects");
}

void GOTestPlayModel::TestSilentStatus() {
  const GOPlayModel model(*controller);
  const auto &divisions = model.GetDivisions();

  GOAssert(
    model.GetStatus(divisions[1], false, NORMAL_GAIN).m_fix
      == Status::Fix::OPEN_AUDIO_SETTINGS,
    "Without sound the audio settings should be suggested first");
  GOAssert(
    model.GetStatus(divisions[1], true, GOPlayModel::SILENT_GAIN_DB).m_fix
      == Status::Fix::TURN_VOLUME_UP,
    "Turning the volume up should be suggested");

  Status status = model.GetStatus(divisions[1], true, NORMAL_GAIN);

  GOAssert(
    status.m_fix == Status::Fix::TURN_ON_STOP
      && status.p_FixDrawstop == divisions[1].m_stops[0].p_drawstop
      && !status.m_IsAudible,
    "Turning on the Montre should be suggested");

  // The pedal has nothing to turn on
  status = model.GetStatus(divisions[0], true, NORMAL_GAIN);
  GOAssert(
    status.m_fix == Status::Fix::NONE && !status.m_IsAudible,
    "Nothing should be suggested for a manual without stops");
}

void GOTestPlayModel::TestPlayingStatus() {
  const GOPlayModel model(*controller);
  const GOPlayModel::Division &first = model.GetDivisions()[1];
  const GOPlayModel::Division &second = model.GetDivisions()[2];
  GODrawstop &montre = *first.m_stops[0].p_drawstop;
  GODrawstop &coupler = *first.m_links[0].p_drawstop;
  GODrawstop &trompette = *second.m_stops[0].p_drawstop;

  montre.SetButtonState(true);

  Status status = model.GetStatus(first, true, NORMAL_GAIN);

  GOAssert(
    status.m_IsAudible && status.m_fix == Status::Fix::NONE
      && status.m_headline == wxT("Ready to play")
      && status.m_detail == wxT("1 stop sounds on First Manual."),
    std::format(
      "Wrong status with one stop: {} {}",
      status.m_headline.utf8_string(),
      status.m_detail.utf8_string()));

  trompette.SetButtonState(true);
  coupler.SetButtonState(true);
  status = model.GetStatus(first, true, NORMAL_GAIN);
  GOAssert(
    status.m_detail
      == wxT("2 stops sound on First Manual, 1 of them through couplers."),
    std::format(
      "Wrong status with a coupler: {}", status.m_detail.utf8_string()));

  first.p_manual->SetMidiNoteState(MIDDLE_C, 0x7f);
  first.p_manual->SetMidiNoteState(MIDDLE_C + 4, 0x7f);
  first.p_manual->SetMidiNoteState(MIDDLE_C + 12, 0x7f);
  status = model.GetStatus(first, true, NORMAL_GAIN);
  GOAssert(
    status.m_headline == wxT("Playing C, E"),
    std::format("Wrong playing status: {}", status.m_headline.utf8_string()));

  first.p_manual->SetMidiNoteState(MIDDLE_C, 0);
  first.p_manual->SetMidiNoteState(MIDDLE_C + 4, 0);
  first.p_manual->SetMidiNoteState(MIDDLE_C + 12, 0);
}

void GOTestPlayModel::TestClearDivision() {
  const GOPlayModel model(*controller);
  const GOPlayModel::Division &first = model.GetDivisions()[1];
  const GOPlayModel::Division &second = model.GetDivisions()[2];
  GODrawstop &noise = *first.m_links[1].p_drawstop;

  first.m_stops[0].p_drawstop->SetButtonState(true);
  first.m_links[0].p_drawstop->SetButtonState(true);
  second.m_stops[0].p_drawstop->SetButtonState(true);
  noise.SetButtonState(true);
  GOAssert(
    GOPlayModel::countEngagedStops(first) == 1
      && GOPlayModel::canBeCleared(first),
    "The first manual should have an engaged stop");

  GOPlayModel::clearDivision(first);
  GOAssert(
    GOPlayModel::countEngagedStops(first) == 0
      && !first.m_links[0].p_drawstop->IsEngaged()
      && !GOPlayModel::canBeCleared(first),
    "The stop and the coupler should be switched off");
  GOAssert(noise.IsEngaged(), "The noise should stay on");
  GOAssert(
    GOPlayModel::countEngagedStops(second) == 1,
    "The other manual should stay untouched");

  noise.SetButtonState(false);
  GOPlayModel::clearDivision(second);
}

void GOTestPlayModel::TestPressedKeys() {
  const GOPlayModel model(*controller);
  GOManual &manual = *model.GetDivisions()[2].p_manual;
  const unsigned keyI = MIDDLE_C - manual.GetFirstAccessibleKeyMIDINoteNumber();

  // The input 0 is the manual itself and the input 1 is the coupler II/I
  manual.SetKeyState(keyI, 0x7f, 1);
  GOAssert(
    manual.IsKeyDown(MIDDLE_C) && !manual.IsAnyKeyPressed(),
    "The key should be down because of the coupler only");
  manual.SetKeyState(keyI, 0, 1);

  manual.SetMidiNoteState(MIDDLE_C, 0x7f);
  GOAssert(
    manual.IsKeyDown(MIDDLE_C) && manual.IsAnyKeyPressed(),
    "The key should be pressed");
  manual.SetMidiNoteState(MIDDLE_C, 0);
  GOAssert(!manual.IsAnyKeyPressed(), "The key should be released");
}
