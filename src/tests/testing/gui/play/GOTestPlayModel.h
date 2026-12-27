/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOTESTPLAYMODEL_H
#define GOTESTPLAYMODEL_H

#include "GOTest.h"

/**
 * Tests what the Play screen shows of an organ. It needs no display, because
 * GOPlayModel is separated from the drawing
 */
class GOTestPlayModel : public GOCommonControllerTest {
private:
  static const std::string TEST_NAME;

  /** Loads the non-GUI model of the fixture to the controller */
  void LoadTestOrgan();

  /** Splitting the pitch from the names of the stops */
  void TestSplitStopName();
  /** Recognising the reeds by their names */
  void TestReedNames();
  /** Sorting the stops, couplers, noises and swells by manuals */
  void TestDivisions();
  /** The messages for a player who hears nothing */
  void TestSilentStatus();
  /** The messages for the playing, including through a coupler */
  void TestPlayingStatus();
  /** Switching off the stops but not the noises */
  void TestClearDivision();
  /** Telling the pressed keys from the coupled ones */
  void TestPressedKeys();

public:
  bool setUp() override;
  std::string GetName() override { return TEST_NAME; }
  void run() override;
  bool tearDown() override;
};

#endif /* GOTESTPLAYMODEL_H */
