/*
 * Copyright 2026 GrandOrgue contributors (see AUTHORS)
 * License GPL-2.0 or later
 * (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).
 */

#ifndef GOPLAYWINDOW_H
#define GOPLAYWINDOW_H

#include <wx/frame.h>

#include "gui/document-base/GODocumentView.h"

class GOGuiOrgan;
class GOMidiSystem;
class GOOrganController;
class GOPlayCanvas;
class GOSizeKeeper;

/**
 * The window of the Play screen: one simple view of the whole organ, made by
 * GrandOrgue itself instead of the organ definition file. It exists beside the
 * panels of the organ and shows the same state.
 */
class GOPlayWindow : public wxFrame, public GODocumentView {
private:
  GOGuiOrgan &r_GuiOrgan;
  GOSizeKeeper &r_SizeKeeper;
  /** Owned by the frame as its child window */
  GOPlayCanvas *p_canvas;

  /**
   * Lets the main window handle its shortcuts (e.g. Escape for Panic) when this
   * window has the focus, as it is done for the panels of the organ
   */
  void OnCharHook(wxKeyEvent &event);
  /** Closes the window. If it is the only visible one, exits the program */
  void OnClose(wxCloseEvent &event);

public:
  /**
   * @param guiOrgan the loaded organ, which this window is a view of
   * @param organ the controller of the loaded organ
   * @param midiSystem the source of the MIDI device names
   * @param sizeKeeper the storage of the position and size of the window
   */
  GOPlayWindow(
    GOGuiOrgan &guiOrgan,
    GOOrganController &organ,
    GOMidiSystem &midiSystem,
    GOSizeKeeper &sizeKeeper);

  /** Stores the position and size of the window */
  void SyncState() override;

  /** Closes the window when the organ is being closed */
  void RemoveView() override;
};

#endif /* GOPLAYWINDOW_H */
